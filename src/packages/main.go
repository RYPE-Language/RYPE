// rype-package is launched by the compiler driver for package management.
// Never execute commands, build hooks or credentials supplied by a package.
package main

import (
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
	"time"
)

func readLimited(path string, limit int64) ([]byte, error) {
	info, err := os.Lstat(path)
	if err != nil {
		return nil, err
	}
	if !info.Mode().IsRegular() || info.Size() > limit {
		return nil, fmt.Errorf("expected regular file %q up to %d bytes", path, limit)
	}
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	b, err := io.ReadAll(io.LimitReader(f, limit+1))
	if err == nil && int64(len(b)) > limit {
		err = fmt.Errorf("file too large: %q", path)
	}
	return b, err
}

// Create only real directories below the project, one component at a time.
func directory(dir string, parts ...string) (string, error) {
	for _, part := range parts {
		dir = filepath.Join(dir, part)
		if err := os.Mkdir(dir, 0755); err != nil && !os.IsExist(err) {
			return "", err
		}
		info, err := os.Lstat(dir)
		if err != nil {
			return "", err
		}
		if !info.IsDir() {
			return "", fmt.Errorf("expected a directory, no links: %q", dir)
		}
	}
	return dir, nil
}

func writeAtomic(path string, data []byte) error {
	f, err := os.CreateTemp(filepath.Dir(path), ".rype-*.tmp")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	_, err = f.Write(data)
	closeErr := f.Close()
	if err != nil {
		return err
	}
	if closeErr != nil {
		return closeErr
	}
	return os.Rename(f.Name(), path)
}

func pack(dir string, m manifest) (string, error) {
	b, err := buildArchive(dir, m.exclude)
	if err != nil {
		return "", err
	}
	dest, err := directory(dir, "target", "package")
	if err != nil {
		return "", err
	}
	path := filepath.Join(dest, m.project+"-"+m.version+".rypp")
	return path, writeAtomic(path, b)
}

// Resolve only a value from the saved manifest. Never interpret arbitrary CLI
// text as a URL, or guess a package name from an import.
func use(ctx context.Context, dir string, m manifest, source string, pull registryPull) error {
	for _, d := range m.local {
		if d.source != source {
			continue
		}
		if strings.HasPrefix(source, "rype:") {
			fmt.Printf("%s is bundled with RYPE.\n", d.key)
			return nil
		}
		path := filepath.Join(dir, filepath.FromSlash(source), "RYPE.toml")
		if _, err := readLimited(path, 1<<20); err != nil {
			return fmt.Errorf("%s: %w", d.key, err)
		}
		fmt.Printf("%s uses the local project at %s.\n", d.key, source)
		return nil
	}
	var selected *dependency
	for i, d := range m.packages {
		if d.source == source {
			if selected != nil {
				return fmt.Errorf("%q is declared under both %s and %s", source, selected.key, d.key)
			}
			selected = &m.packages[i]
		}
	}
	if selected == nil {
		return fmt.Errorf("%q is not declared in RYPE.toml. Copy the exact quoted value from [dependencies]", source)
	}
	if err := restorePackages(ctx, dir, m, selected, pull); err != nil {
		return err
	}
	fmt.Printf("%s is ready in target/packages/%s (pinned in RYPE.lock).\n", selected.key, selected.key)
	return nil
}

func run(args []string) error {
	full := len(args) == 2 && (args[0] == "pack" || args[0] == "restore")
	single := len(args) == 3 && args[0] == "use" && args[2] != ""
	if (!full && !single) || !filepath.IsAbs(args[1]) {
		return errors.New("run rype package, rype fetch or rype use from a RYPE project")
	}
	dir := args[1]
	b, err := readLimited(filepath.Join(dir, "RYPE.toml"), 1<<20)
	if err != nil {
		return err
	}
	m, err := parseManifest(b, args[0] == "pack")
	if err != nil {
		return fmt.Errorf("RYPE.toml: %w", err)
	}
	if args[0] == "pack" {
		path, err := pack(dir, m)
		if err == nil {
			fmt.Println(path)
		}
		return err
	}
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Minute)
	defer cancel()
	if single {
		return use(ctx, dir, m, args[2], fetchRegistry)
	}
	return restore(ctx, dir, m, fetchRegistry)
}

func main() {
	if err := run(os.Args[1:]); err != nil {
		fmt.Fprintln(os.Stderr, "rype: package error:", err)
		os.Exit(1)
	}
}
