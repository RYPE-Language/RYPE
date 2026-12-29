package main

import (
	"archive/zip"
	"bytes"
	"fmt"
	"hash/crc32"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"unicode/utf8"
)

const (
	maxArchiveBytes = 32 << 20
	maxArchivePaths = 4096
)

// Apply the same portable path rules on every host. Include implicit parent
// directories in the index so src/Lib/a.ryp and src/lib/b.ryp cannot merge.
var (
	archiveComponent = regexp.MustCompile("^[A-Za-z0-9_-][A-Za-z0-9_. -]*$")
	archiveDevice    = regexp.MustCompile("(?i)^(con|prn|aux|nul|com[0-9]|lpt[0-9]) *(\\.|$)")
)

func portablePackageComponent(name string) bool {
	return archiveComponent.MatchString(name) && !archiveDevice.MatchString(name) &&
		!strings.HasSuffix(name, " ") && !strings.HasSuffix(name, ".")
}

type archivePath struct {
	name          string
	dir, explicit bool
}

type archiveIndex struct {
	paths     map[string]archivePath
	total     uint64
	hasSource bool
}

func (idx *archiveIndex) add(name string, size uint64) error {
	path, dir := strings.CutSuffix(name, "/")
	if len(name) > 255 || !fs.ValidPath(path) {
		return fmt.Errorf("invalid package path %q", name)
	}
	if size > maxArchiveBytes-idx.total {
		return fmt.Errorf("unpacked package exceeds %d bytes at %q", maxArchiveBytes, name)
	}
	switch {
	case dir:
		if (path != "src" && !strings.HasPrefix(path, "src/")) || size != 0 {
			return fmt.Errorf("unexpected package directory %q", name)
		}
	case path == "RYPE.toml", path == "LICENSE", path == "README.md":
	case strings.HasPrefix(path, "src/") && strings.EqualFold(filepath.Ext(path), ".ryp"):
		idx.hasSource = true
	default:
		return fmt.Errorf("unexpected package file %q", name)
	}
	if idx.paths == nil {
		idx.paths = make(map[string]archivePath)
	}
	prefix := ""
	for _, component := range strings.Split(path, "/") {
		if !portablePackageComponent(component) {
			return fmt.Errorf("nonportable package path %q", name)
		}
		prefix += component
		key := strings.ToLower(prefix)
		leaf := prefix == path
		isDir := !leaf || dir
		old, exists := idx.paths[key]
		if exists && (old.name != prefix || old.dir != isDir || (old.explicit && leaf)) {
			return fmt.Errorf("duplicate or conflicting package path %q", name)
		}
		idx.paths[key] = archivePath{prefix, isDir, old.explicit || leaf}
		if len(idx.paths) > maxArchivePaths {
			return fmt.Errorf("package exceeds %d paths", maxArchivePaths)
		}
		prefix += "/"
	}
	idx.total += size
	return nil
}

func (idx *archiveIndex) complete() error {
	if !idx.paths["rype.toml"].explicit || !idx.hasSource {
		return fmt.Errorf("package requires RYPE.toml and at least one .ryp file under src")
	}
	return nil
}

// Read one extra byte to catch size mismatches and force ZIP checksum checks.
func readArchiveText(name string, r io.ReadCloser, size uint64) ([]byte, error) {
	defer r.Close()
	// add has already bounded size. Leave room for ReadFrom's final EOF probe.
	buf := bytes.NewBuffer(make([]byte, 0, int(size)+bytes.MinRead))
	if _, err := buf.ReadFrom(io.LimitReader(r, int64(size)+1)); err != nil {
		return nil, fmt.Errorf("read %q: %w", name, err)
	}
	b := buf.Bytes()
	if uint64(len(b)) != size || !utf8.Valid(b) || bytes.IndexByte(b, 0) >= 0 {
		return nil, fmt.Errorf("invalid size or non-UTF-8 text in %q", name)
	}
	return b, nil
}

func buildArchive(dir, exclude string) ([]byte, error) {
	root, err := os.OpenRoot(dir)
	if err != nil {
		return nil, err
	}
	defer root.Close()
	var out bytes.Buffer
	w := zip.NewWriter(&out)
	var idx archiveIndex
	add := func(name string) error {
		local := filepath.FromSlash(name)
		info, err := root.Lstat(local)
		if err != nil {
			return err
		}
		if !info.Mode().IsRegular() {
			return fmt.Errorf("expected regular package file %q", name)
		}
		size := uint64(info.Size())
		if err := idx.add(name, size); err != nil {
			return err
		}
		f, err := root.Open(local)
		if err != nil {
			return err
		}
		b, err := readArchiveText(name, f, size)
		if err != nil {
			return err
		}
		// Fixed DOS date (1980-01-01) and permissions, independent of checkout.
		h := zip.FileHeader{Name: name, Method: zip.Deflate, ModifiedDate: 33}
		h.SetMode(0644)
		entry, err := w.CreateHeader(&h)
		if err != nil {
			return err
		}
		_, err = entry.Write(b)
		return err
	}
	for _, name := range []string{"RYPE.toml", "LICENSE", "README.md"} {
		if err := add(name); err != nil && (name == "RYPE.toml" || !os.IsNotExist(err)) {
			return nil, err
		}
	}
	src, err := root.Lstat("src")
	if err != nil {
		return nil, err
	}
	if !src.IsDir() {
		return nil, fmt.Errorf("expected a regular src directory")
	}
	// WalkDir visits entries in lexical order, without following links.
	err = fs.WalkDir(root.FS(), "src", func(name string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.Type()&fs.ModeSymlink != 0 {
			return fmt.Errorf("links inside src are unsupported: %q", name)
		}
		if d.IsDir() {
			if strings.EqualFold(d.Name(), ".git") || strings.EqualFold(name, "src/"+exclude) {
				return fs.SkipDir
			}
			if _, err := root.Lstat(filepath.Join(name, "RYPE.toml")); err == nil {
				return fs.SkipDir
			} else if !os.IsNotExist(err) {
				return err
			}
		} else if strings.EqualFold(filepath.Ext(name), ".ryp") {
			return add(name)
		}
		return nil
	})
	if err != nil {
		return nil, err
	}
	if err := idx.complete(); err != nil {
		return nil, err
	}
	if err := w.Close(); err != nil {
		return nil, err
	}
	if out.Len() > maxArchiveBytes {
		return nil, fmt.Errorf("compressed package exceeds %d bytes", maxArchiveBytes)
	}
	return out.Bytes(), nil
}

func readArchive(data []byte) (map[string][]byte, error) {
	if len(data) > maxArchiveBytes {
		return nil, fmt.Errorf("compressed package exceeds %d bytes", maxArchiveBytes)
	}
	if !bytes.HasPrefix(data, []byte("PK\x03\x04")) {
		return nil, zip.ErrFormat
	}
	r, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		return nil, err
	}
	if len(r.File) > maxArchivePaths {
		return nil, fmt.Errorf("package exceeds %d entries", maxArchivePaths)
	}
	files := make(map[string][]byte)
	var idx archiveIndex
	remaining := uint64(len(data))
	for _, f := range r.File {
		mode := f.Mode()
		if (f.Method != zip.Store && f.Method != zip.Deflate) || f.Flags&1 != 0 ||
			(!mode.IsRegular() && mode.Type() != fs.ModeDir) ||
			mode.IsDir() != strings.HasSuffix(f.Name, "/") || f.CompressedSize64 > remaining ||
			(mode.IsDir() && f.CRC32 != 0) {
			return nil, fmt.Errorf("unsupported ZIP entry %q", f.Name)
		}
		remaining -= f.CompressedSize64
		if err := idx.add(f.Name, f.UncompressedSize64); err != nil {
			return nil, err
		}
		if mode.IsDir() {
			continue
		}
		entry, err := f.Open()
		if err != nil {
			return nil, err
		}
		b, err := readArchiveText(f.Name, entry, f.UncompressedSize64)
		if err != nil {
			return nil, err
		}
		// archive/zip may skip checksum verification for a zero CRC field.
		if f.CRC32 == 0 && crc32.ChecksumIEEE(b) != 0 {
			return nil, fmt.Errorf("package checksum mismatch in %q", f.Name)
		}
		files[f.Name] = b
	}
	if err := idx.complete(); err != nil {
		return nil, err
	}
	return files, nil
}

// dest is the caller's private, freshly created staging directory. Never
// inherit permissions or overwrite existing files from the archive.
func unpackArchive(files map[string][]byte, dest string) error {
	root, err := os.OpenRoot(dest)
	if err != nil {
		return err
	}
	defer root.Close()
	for name, b := range files {
		local, err := filepath.Localize(name)
		if err != nil {
			return err
		}
		if err := root.MkdirAll(filepath.Dir(local), 0755); err != nil {
			return err
		}
		f, err := root.OpenFile(local, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0644)
		if err != nil {
			return err
		}
		_, err = f.Write(b)
		closeErr := f.Close()
		if err != nil {
			return err
		}
		if closeErr != nil {
			return closeErr
		}
	}
	return nil
}
