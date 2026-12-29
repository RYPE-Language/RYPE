package main

import (
	"bytes"
	"context"
	"crypto/sha256"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func testPackage(t *testing.T, name, version, deps string) []byte {
	t.Helper()
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, "src"), 0755); err != nil {
		t.Fatal(err)
	}
	manifest := "[RYPE]\nProject = \"" + name + "\"\nVersion = \"" + version + "\"\n[dependencies]\n" + deps
	for path, content := range map[string]string{"RYPE.toml": manifest, "src/Externals.ryp": "publ func Add(var int a, b { return a + b; })\n"} {
		if err := os.WriteFile(filepath.Join(dir, path), []byte(content), 0644); err != nil {
			t.Fatal(err)
		}
	}
	b, err := buildArchive(dir, "")
	if err != nil {
		t.Fatal(err)
	}
	return b
}

func consumer(t *testing.T, deps string) manifest {
	t.Helper()
	m, err := parseManifest([]byte("\ufeff[RYPE]\nProject = 'App'\nVersion='1'\n[dependencies]\n"+deps), false)
	if err != nil {
		t.Fatal(err)
	}
	return m
}

func TestRestoreGraph(t *testing.T) {
	dir := t.TempDir()
	root := filepath.Join(dir, "target", "packages")
	m := consumer(t, "Top='ghcr:org/top@1.0.0'\nShared='ghcr:org/shared@2' # also used by Top\n")
	a := testPackage(t, "Top", "1.0.0", "Shared='ghcr:org/shared@2'")
	b := testPackage(t, "Shared", "2", "Gamepad='rype:gamepad'")
	downloads := 0
	fetch := func(_ context.Context, repo, version string, _ int64) ([]byte, error) {
		downloads++
		switch repo + "@" + version {
		case "org/top@1.0.0":
			return a, nil
		case "org/shared@2":
			return b, nil
		}
		t.Fatalf("unexpected fetch %s@%s", repo, version)
		return nil, nil
	}
	if err := restore(t.Context(), dir, m, fetch); err != nil {
		t.Fatal(err)
	}
	lock, raw, err := loadLock(filepath.Join(dir, "RYPE.lock"))
	if err != nil || len(lock.Packages) != 2 || downloads != 2 {
		t.Fatalf("bad graph: %v (%d downloads) %v", lock, downloads, err)
	}
	if lock.Packages["Top"].SHA256 != fmt.Sprintf("%x", sha256.Sum256(a)) {
		t.Fatal("missing archive pin")
	}
	// No network, even if the extracted copy needs restoring.
	src := filepath.Join(root, "Top", "src", "Externals.ryp")
	if err := os.WriteFile(src, []byte("unexpected"), 0644); err != nil {
		t.Fatal(err)
	}
	if err := restore(t.Context(), dir, m, nil); err != nil {
		t.Fatal(err)
	}
	if !matches(filepath.Join(dir, "RYPE.lock"), raw) || matches(src, []byte("unexpected")) {
		t.Fatal("offline repair failed")
	}
	// A tag pointing to different bytes after cache eviction must fail closed.
	cache := filepath.Join(root, ".cache", lock.Packages["Top"].SHA256+".rypp")
	if err := os.Remove(cache); err != nil {
		t.Fatal(err)
	}
	a = testPackage(t, "Top", "1.0.0", "")
	if err := restore(t.Context(), dir, m, fetch); err == nil || !strings.Contains(err.Error(), "SHA-256") {
		t.Fatalf("changed tag: %v", err)
	}
	if !matches(filepath.Join(dir, "RYPE.lock"), raw) {
		t.Fatal("changed lock after failed restore")
	}
}

func TestLocalArchiveOffline(t *testing.T) {
	dir := t.TempDir()
	original := testPackage(t, "Tools", "1.2.3", "")
	local := filepath.Join(dir, "Library #1.rypp")
	if err := os.WriteFile(local, original, 0644); err != nil {
		t.Fatal(err)
	}
	m := consumer(t, "Tools = 'Library #1.rypp'\nOther = '../local'\nGamepad = 'rype:gamepad'")
	if err := restore(t.Context(), dir, m, nil); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(local, []byte("other"), 0644); err != nil {
		t.Fatal(err)
	}
	if err := restore(t.Context(), dir, m, nil); err == nil || !strings.Contains(err.Error(), "SHA-256") {
		t.Fatalf("overwritten local package: %v", err)
	}
	if err := os.Remove(local); err != nil {
		t.Fatal(err)
	}
	if err := restore(t.Context(), dir, m, nil); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, "RYPE.lock"), []byte("{}"), 0644); err != nil {
		t.Fatal(err)
	}
	if err := restore(t.Context(), dir, m, nil); err == nil || !strings.Contains(err.Error(), "RYPE.lock") {
		t.Fatalf("malformed lock: %v", err)
	}
}

func TestRejectBadGraph(t *testing.T) {
	for _, tc := range []struct{ name, project, version, inner, extra, expected string }{
		{"identity", "Wrong", "1", "", "", "namespace"},
		{"version", "Top", "2", "", "", "expected version"},
		{"local-path", "Top", "1", "Other='../host'", "", "distributed packages"},
		{"local-zip", "Top", "1", "Other='../host.rypp'", "", "distributed packages"},
		{"cycle", "Top", "1", "Top='ghcr:org/top@1'", "", "circular"},
		{"conflict", "Top", "1", "Sub='ghcr:org/sub@1'", "Sub='ghcr:org/sub@2'", "conflicting"},
	} {
		t.Run(tc.name, func(t *testing.T) {
			dir := t.TempDir()
			top := testPackage(t, tc.project, tc.version, tc.inner)
			sub := testPackage(t, "Sub", "1", "")
			m := consumer(t, "Top='ghcr:org/top@1'\n"+tc.extra)
			err := restore(t.Context(), dir, m, func(_ context.Context, repo, version string, _ int64) ([]byte, error) {
				if repo == "org/sub" {
					return sub, nil
				}
				return top, nil
			})
			if err == nil || !strings.Contains(err.Error(), tc.expected) {
				t.Fatal(err)
			}
			for _, name := range []string{"RYPE.lock", "target/packages/Top", "target/packages/Sub"} {
				if _, err := os.Stat(filepath.Join(dir, name)); !os.IsNotExist(err) {
					t.Fatal("published incomplete graph")
				}
			}
		})
	}
}

func TestRejectUntrustedCoordinates(t *testing.T) {
	for _, spec := range []string{"ghcr:org/thing", "ghcr:org/thing@latest", "ghcr:ORG/thing@1", "ghcr:org/../thing@1", "ghcr:host:443/thing@1", "ghcr:a/b@1?test", "https://example.org/tool.rypp", "/tmp/thing.rypp", "C:\\tool.rypp"} {
		if _, err := parseManifest([]byte("[RYPE]\nProject='App'\nVersion='1'\n[dependencies]\nTop='"+spec+"'"), false); err == nil {
			t.Errorf("accepted %s", spec)
		}
	}
	if _, err := parseManifest(bytes.Repeat([]byte("a"), (1<<20)+1), false); err == nil {
		t.Fatal("accepted oversized manifest")
	}
}

func TestUseOneTree(t *testing.T) {
	dir := t.TempDir()
	const top = "ghcr:org/top@1"
	m := consumer(t, "Top='"+top+"'\nOther='ghcr:org/other@2'\nLater='missing.rypp'\n")
	available := map[string][]byte{
		"org/top":   testPackage(t, "Top", "1", "Sub='ghcr:org/sub@3'"),
		"org/sub":   testPackage(t, "Sub", "3", ""),
		"org/other": testPackage(t, "Other", "2", ""),
	}
	pull := func(_ context.Context, repo, version string, _ int64) ([]byte, error) {
		b, ok := available[repo]
		if !ok {
			t.Fatalf("unexpected download %s@%s", repo, version)
		}
		delete(available, repo)
		return b, nil
	}
	for _, unknown := range []string{"Top", "ghcr:org/top@2", top + " ", "ghcr:wrong/top@1"} {
		if err := use(t.Context(), dir, m, unknown, nil); err == nil || !strings.Contains(err.Error(), "not declared") {
			t.Fatalf("accepted undeclared value %q: %v", unknown, err)
		}
	}
	if entries, err := os.ReadDir(dir); err != nil || len(entries) != 0 {
		t.Fatalf("unmatched source wrote files: %v, %v", entries, err)
	}
	if err := use(t.Context(), dir, m, top, pull); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(dir, "RYPE.lock")
	first, _, err := loadLock(path)
	if err != nil || len(first.Packages) != 2 || first.Packages["Sub"].Version != "3" || len(available) != 1 {
		t.Fatalf("bad first restore: %v, %v", first, err)
	}
	if err := use(t.Context(), dir, m, "ghcr:org/other@2", pull); err != nil {
		t.Fatal(err)
	}
	second, raw, err := loadLock(path)
	if err != nil || len(second.Packages) != 3 || second.Packages["Top"] != first.Packages["Top"] || second.Packages["Sub"] != first.Packages["Sub"] {
		t.Fatalf("lost pins: %v, %v", second, err)
	}
	if err := use(t.Context(), dir, m, top, nil); err != nil {
		t.Fatal(err)
	}
	if err := use(t.Context(), dir, m, "missing.rypp", nil); err == nil {
		t.Fatal("accepted missing archive")
	}
	if !matches(path, raw) {
		t.Fatal("repeated or failed use changed lock")
	}
	conflict := consumer(t, "Top='"+top+"'\nSub='ghcr:org/sub@4'")
	if err := use(t.Context(), dir, conflict, top, nil); err == nil || !strings.Contains(err.Error(), "conflicting") {
		t.Fatal("accepted conflicting direct dependency")
	}
	if !matches(path, raw) {
		t.Fatal("failed restore changed lock")
	}
}
