// Package rype calls Windows x64 RYPE libraries without cgo.
package rype

import (
	"errors"
	"fmt"
	"path/filepath"
	"runtime"
	"strconv"
	"sync"
	"syscall"
	"unicode/utf8"
	"unsafe"
)

// Void distinguishes a return without a value from NILE (nil).
type Void struct{}

// Library owns a loaded DLL. Use Open and defer Close.
type Library struct {
	mu         sync.Mutex
	dll        *syscall.DLL
	call, free *syscall.Proc
}

// Open loads a trusted DLL from the specified path.
func Open(path string) (*Library, error) {
	absolute, err := filepath.Abs(path)
	if err != nil {
		return nil, err
	}
	dll, err := syscall.LoadDLL(absolute)
	if err != nil {
		return nil, err
	}
	call, err := dll.FindProc("rype_call")
	if err != nil {
		dll.Release()
		return nil, err
	}
	free, err := dll.FindProc("rype_free")
	if err != nil {
		dll.Release()
		return nil, err
	}
	return &Library{dll: dll, call: call, free: free}, nil
}

// Close waits for any in-flight call before unloading the library.
func (lib *Library) Close() error {
	lib.mu.Lock()
	defer lib.mu.Unlock()
	if lib.dll == nil {
		return nil
	}
	err := lib.dll.Release()
	lib.dll = nil
	return err
}

func encode(value any) (*byte, error) {
	switch v := value.(type) {
	case nil:
		return nil, nil
	case string:
		if !utf8.ValidString(v) {
			return nil, errors.New("invalid UTF-8")
		}
		return syscall.BytePtrFromString(v) // rejects embedded NUL
	case int, int8, int16, int32, int64:
		return syscall.BytePtrFromString(fmt.Sprint(v))
	default:
		return nil, fmt.Errorf("unsupported RYPE argument %T", value)
	}
}

// Call returns int64, string, nil for NILE, or Void{}.
func (lib *Library) Call(name string, args ...any) (any, error) {
	lib.mu.Lock()
	defer lib.mu.Unlock()
	if lib.dll == nil {
		return nil, errors.New("RYPE library is closed")
	}
	if len(args) > 1<<31-1 {
		return nil, errors.New("too many RYPE arguments")
	}
	symbol, err := encode(name)
	if err != nil {
		return nil, err
	}
	// Pin the Go byte buffers referenced by the native argument vector.
	var pins runtime.Pinner
	defer pins.Unpin()
	argv := make([]*byte, len(args))
	for i, arg := range args {
		argv[i], err = encode(arg)
		if err != nil {
			return nil, fmt.Errorf("argument %d: %w", i, err)
		}
		if argv[i] != nil {
			pins.Pin(argv[i])
		}
	}
	var out *byte
	raw, _, _ := lib.call.Call(uintptr(unsafe.Pointer(symbol)), uintptr(len(argv)),
		uintptr(unsafe.Pointer(unsafe.SliceData(argv))), uintptr(unsafe.Pointer(&out)))
	status := int32(raw)
	var text string
	if out != nil {
		defer lib.free.Call(uintptr(unsafe.Pointer(out)))
		n := 0
		for *(*byte)(unsafe.Add(unsafe.Pointer(out), n)) != 0 {
			n++
		}
		text = string(unsafe.Slice(out, n)) // copy before rype_free
	}
	switch status {
	case 0:
		return nil, nil
	case 1:
		return strconv.ParseInt(text, 10, 64)
	case 2:
		return text, nil
	case 3:
		return Void{}, nil
	default:
		return nil, fmt.Errorf("RYPE %d in %s: %s", status, name, text)
	}
}
