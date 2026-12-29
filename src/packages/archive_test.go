package main

import (
	"archive/zip"
	"bytes"
	"encoding/binary"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

func TestPackageRoundTrip(t *testing.T) {
	dir := t.TempDir()
	want := map[string][]byte{
		"RYPE.toml":            []byte("[RYPE]\nProject = \"Sample\"\nVersion = \"1.0.0\"\n"),
		"src/Externals.ryp":    []byte("// α\n"),
		"src/lib/internal.ryp": []byte("// private\n"),
		"LICENSE":              []byte("License\n"),
		"README.md":            []byte("# Sample\n"),
	}
	write := func(name string, data []byte) {
		t.Helper()
		p := filepath.Join(dir, name)
		if err := os.MkdirAll(filepath.Dir(p), 0755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, data, 0644); err != nil {
			t.Fatal(err)
		}
	}
	for name, b := range want {
		write(name, b)
	}
	build := func() []byte {
		t.Helper()
		data, err := buildArchive(dir, "Examples")
		if err != nil {
			t.Fatal(err)
		}
		return data
	}
	data := build()
	for _, name := range []string{"target/build.exe", "src/lib/test.c", "src/Examples/test.ryp",
		"src/Nested/RYPE.toml", "src/Nested/src/test.ryp", "src/.git/test.ryp"} {
		write(name, []byte("ignored"))
	}
	if err := os.Chtimes(filepath.Join(dir, "RYPE.toml"), time.Now(), time.Unix(1000000000, 0)); err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(build(), data) {
		t.Fatal("archive changed after updating timestamps and adding ignored files")
	}
	files, err := readArchive(data)
	if err != nil || !reflect.DeepEqual(want, files) {
		t.Fatalf("readArchive returned %v, %v", files, err)
	}
	dest := t.TempDir()
	if err := unpackArchive(files, dest); err != nil {
		t.Fatal(err)
	}
	for name, expected := range want {
		got, err := os.ReadFile(filepath.Join(dest, name))
		if err != nil || !bytes.Equal(got, expected) {
			t.Fatalf("failed to recover %s: %v", name, err)
		}
	}
	if err := unpackArchive(files, dest); err == nil {
		t.Error("unpacking over existing files succeeded")
	}
}

func TestPackageSourceSelection(t *testing.T) {
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, "RYPE.toml"), []byte("[RYPE]"), 0644); err != nil {
		t.Fatal(err)
	}
	src := filepath.Join(dir, "src")
	if err := os.Mkdir(src, 0755); err != nil {
		t.Fatal(err)
	}
	if _, err := buildArchive(dir, ""); err == nil {
		t.Fatal("packaged empty src directory")
	}
	file := filepath.Join(src, "Externals.ryp")
	if err := os.WriteFile(file, []byte("// source"), 0644); err != nil {
		t.Fatal(err)
	}
	if _, err := buildArchive(dir, ""); err != nil {
		t.Fatal(err)
	}
	t.Run("symlink", func(t *testing.T) {
		if err := os.Symlink(file, filepath.Join(src, "Link.ryp")); err != nil {
			t.Skipf("symlinks unavailable: %v", err)
		}
		if _, err := buildArchive(dir, ""); err == nil {
			t.Fatal("packaged a source link")
		}
	})
}

func TestArchiveLimits(t *testing.T) {
	var idx archiveIndex
	if err := idx.add("RYPE.toml", 1); err != nil {
		t.Fatal(err)
	}
	if err := idx.add("src/Big.ryp", maxArchiveBytes); err == nil {
		t.Error("accepted excessive combined size")
	}
	for i := 0; i < maxArchivePaths-2; i++ {
		if err := idx.add(fmt.Sprintf("src/File%d.ryp", i), 1); err != nil {
			t.Fatal(err)
		}
	}
	if err := idx.add("src/Extra.ryp", 1); err == nil {
		t.Error("accepted excessive file count")
	}
}

type testZipEntry struct {
	name, content string
	mode          fs.FileMode
}

func testArchive(t *testing.T, entries ...testZipEntry) []byte {
	t.Helper()
	var out bytes.Buffer
	w := zip.NewWriter(&out)
	for _, e := range entries {
		h := &zip.FileHeader{Name: e.name, Method: zip.Store}
		h.SetMode(e.mode)
		f, err := w.CreateHeader(h)
		if err != nil {
			t.Fatal(err)
		}
		if _, err = io.WriteString(f, e.content); err != nil {
			t.Fatal(err)
		}
	}
	if err := w.Close(); err != nil {
		t.Fatal(err)
	}
	return out.Bytes()
}

func TestRejectInvalidPackages(t *testing.T) {
	manifest := testZipEntry{"RYPE.toml", "[RYPE]", 0644}
	source := testZipEntry{"src/Lib/File.ryp", "source contents", 0644}
	valid := testArchive(t, manifest, source, testZipEntry{"src/", "", fs.ModeDir | 0755})
	if _, err := readArchive(valid); err != nil {
		t.Fatal(err)
	}
	reject := func(data []byte) {
		t.Helper()
		if _, err := readArchive(data); err == nil {
			t.Error("accepted invalid archive")
		}
	}
	reject(testArchive(t, manifest))
	reject(testArchive(t, source))
	reject(append([]byte("MZ"), valid...))
	corrupt := bytes.Replace(valid, []byte("source"), []byte("broken"), 1)
	reject(corrupt)
	oversized := bytes.Clone(valid)
	central := bytes.Index(oversized, []byte("PK\x01\x02"))
	binary.LittleEndian.PutUint32(oversized[central+24:], maxArchiveBytes+1)
	reject(oversized)
	for _, e := range []testZipEntry{
		{source.name, "", 0644},
		{"src/lib/Another.ryp", "", 0644},
		{"src/Lib/FILE.ryp", "", 0644},
		{"src/Lib/File.ryp/nested.ryp", "", 0644},
		{"src/../outside.ryp", "", 0644},
		{"src//outside.ryp", "", 0644},
		{"src/..\\outside.ryp", "", 0644},
		{"/src/outside.ryp", "", 0644},
		{"src/C:/outside.ryp", "", 0644},
		{"src/aux.ryp", "", 0644},
		{"src/COM1 .txt/test.ryp", "", 0644},
		{"src/Bad./test.ryp", "", 0644},
		{"src/dir/RYPE.toml", "", 0644},
		{"src/binary.exe", "", 0644},
		{"src/Binary.ryp", "MZ\x00", 0644},
		{"src/Invalid.ryp", "\xff", 0644},
		{"src/Link.ryp", "../README.md", fs.ModeSymlink | 0777},
		{"src/Link.ryp", "", fs.ModeNamedPipe},
		{"src/" + strings.Repeat("A", 256) + ".ryp", "", 0644},
	} {
		t.Run(e.name, func(t *testing.T) {
			if _, err := readArchive(testArchive(t, manifest, source, e)); err == nil {
				t.Errorf("accepted unexpected entry %q", e.name)
			}
		})
	}
}
