package main

import (
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

type pin struct {
	Source  string
	Project string
	Version string
	SHA256  string
}

type lockfile struct {
	Format   int
	Packages map[string]pin
}

func loadLock(path string) (lockfile, []byte, error) {
	var lock lockfile
	b, err := readLimited(path, 1<<20)
	if errors.Is(err, fs.ErrNotExist) {
		return lock, nil, nil
	}
	if err != nil {
		return lock, nil, err
	}
	if json.Unmarshal(b, &lock) != nil || lock.Format != 1 || lock.Packages == nil {
		return lock, nil, errors.New("invalid RYPE.lock or unsupported format")
	}
	for key, p := range lock.Packages {
		digest, err := hex.DecodeString(p.SHA256)
		if err != nil || len(digest) != sha256.Size || !validVersion(p.Version) || p.Project == "" || p.Source == "" {
			return lock, nil, fmt.Errorf("invalid RYPE.lock entry for %q", key)
		}
	}
	return lock, b, nil
}

type registryPull func(context.Context, string, string, int64) ([]byte, error)

type resolver struct {
	dir, cache, stage string
	pull              registryPull
	previous, next    lockfile
	declared          map[string]dependency
	seen              map[string]string
	pending           []string
	total             int
}

// For a pinned registry version the verified archive remains usable offline.
// Recheck a local archive when present so changed bytes cannot be silently used.
func (r *resolver) contents(ctx context.Context, d dependency) ([]byte, string, error) {
	locked := r.previous.Packages[d.key]
	pinned := locked.Source == d.source
	var data []byte
	var err error
	if d.repo == "" {
		data, err = readLimited(filepath.Join(r.dir, filepath.FromSlash(d.source)), maxArchiveBytes)
		if err != nil && (!pinned || !errors.Is(err, fs.ErrNotExist)) {
			return nil, "", err
		}
	}
	cached := false
	if data == nil && pinned {
		data, err = readLimited(filepath.Join(r.cache, locked.SHA256+".rypp"), maxArchiveBytes)
		if err != nil && (!errors.Is(err, fs.ErrNotExist) || d.repo == "") {
			return nil, "", err
		}
		cached = err == nil
	}
	if data == nil {
		data, err = r.pull(ctx, d.repo, d.version, maxArchiveBytes)
		if err != nil {
			return nil, "", err
		}
	}
	sum := fmt.Sprintf("%x", sha256.Sum256(data))
	if pinned && sum != locked.SHA256 {
		return nil, "", fmt.Errorf("SHA-256 mismatch for %s against RYPE.lock. Check the archive or select a new version", d.source)
	}
	if !cached && (!pinned || !matches(filepath.Join(r.cache, sum+".rypp"), data)) {
		if err := writeAtomic(filepath.Join(r.cache, sum+".rypp"), data); err != nil {
			return nil, "", err
		}
	}
	return data, sum, nil
}

func matches(path string, want []byte) bool {
	b, err := readLimited(path, int64(len(want)))
	return err == nil && bytes.Equal(b, want)
}

// A valid archive alone does not guarantee the extracted tree is intact.
// Check for both changed sources and extra files before the compiler reads it.
func intact(dir string, files map[string][]byte) bool {
	found := 0
	err := filepath.WalkDir(dir, func(path string, e fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if e.IsDir() {
			return nil
		}
		rel, err := filepath.Rel(dir, path)
		if err != nil {
			return err
		}
		want, ok := files[filepath.ToSlash(rel)]
		if !ok || !matches(path, want) {
			return errors.New("cached package changed")
		}
		found++
		return nil
	})
	return err == nil && found == len(files)
}

func (r *resolver) resolve(ctx context.Context, d dependency) error {
	if err := ctx.Err(); err != nil {
		return err
	}
	lower := strings.ToLower(d.key)
	if root, ok := r.declared[lower]; ok && (root.key != d.key || root.source != d.source) {
		return fmt.Errorf("conflicting sources for %s and the declared dependency %s", d.source, root.source)
	}
	if first, ok := r.seen[lower]; ok {
		if first != d.key {
			return fmt.Errorf("package name conflicts with %s", first)
		}
		existing, ready := r.next.Packages[d.key]
		if !ready {
			return errors.New("circular package dependency")
		}
		if existing.Source != d.source {
			return fmt.Errorf("conflicting sources %s and %s", existing.Source, d.source)
		}
		return nil
	}
	if len(r.seen) >= 128 {
		return errors.New("too many package dependencies (maximum 128)")
	}
	r.seen[lower] = d.key
	b, digest, err := r.contents(ctx, d)
	if err != nil {
		return err
	}
	files, err := readArchive(b)
	if err != nil {
		return err
	}
	for _, data := range files {
		r.total += len(data)
	}
	if r.total > 128<<20 {
		return errors.New("expanded package dependencies exceed 128 MiB")
	}
	m, err := parseManifest(files["RYPE.toml"], true)
	if err != nil {
		return fmt.Errorf("RYPE.toml: %w", err)
	}
	if m.namespace != d.key {
		return fmt.Errorf("expected dependency key %q to match the package namespace", m.namespace)
	}
	if d.version != "" && d.version != m.version {
		return fmt.Errorf("expected version %s, found %s in RYPE.toml", d.version, m.version)
	}
	files[".rype-source"] = []byte(d.source)
	dest := filepath.Join(filepath.Dir(r.stage), d.key)
	if !intact(dest, files) {
		if info, err := os.Lstat(dest); err == nil {
			marker, err := readLimited(filepath.Join(dest, ".rype-source"), 4096)
			if !info.IsDir() || err != nil || len(marker) == 0 {
				return fmt.Errorf("refusing to replace unmanaged directory %q", dest)
			}
		} else if !os.IsNotExist(err) {
			return err
		}
		tmp, err := directory(r.stage, d.key)
		if err != nil {
			return err
		}
		if err := unpackArchive(files, tmp); err != nil {
			return err
		}
		r.pending = append(r.pending, d.key)
	}
	for _, child := range m.packages {
		if err := r.resolve(ctx, child); err != nil {
			return fmt.Errorf("%s: %w", child.key, err)
		}
	}
	r.next.Packages[d.key] = pin{d.source, m.project, m.version, digest}
	return nil
}

func restore(ctx context.Context, dir string, m manifest, pull registryPull) error {
	return restorePackages(ctx, dir, m, nil, pull)
}

// A targeted restore visits one dependency tree. Full restores also prune old
// pins. Stage the requested graph before changing any active sources or lock.
func restorePackages(ctx context.Context, dir string, m manifest, selected *dependency, pull registryPull) error {
	path := filepath.Join(dir, "RYPE.lock")
	previous, raw, err := loadLock(path)
	if err != nil {
		return err
	}
	root, err := directory(dir, "target", "packages")
	if err != nil {
		return err
	}
	cache, err := directory(root, ".cache")
	if err != nil {
		return err
	}
	stage, err := os.MkdirTemp(root, ".stage-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(stage)
	r := resolver{dir: dir, cache: cache, stage: stage, pull: pull, previous: previous,
		next: lockfile{1, make(map[string]pin)}, seen: make(map[string]string),
		declared: make(map[string]dependency)}
	for _, d := range m.packages {
		r.declared[strings.ToLower(d.key)] = d
	}
	roots := m.packages
	if selected != nil {
		roots = []dependency{*selected}
	}
	for _, d := range roots {
		if err := r.resolve(ctx, d); err != nil {
			return fmt.Errorf("%s: %w", d.key, err)
		}
	}
	if selected != nil {
		// Merge only after resolution, so unrelated pins cannot mask cycles
		// or count as packages already verified on this invocation.
		for key, p := range previous.Packages {
			if _, touched := r.seen[strings.ToLower(key)]; !touched {
				r.next.Packages[key] = p
			}
		}
	}
	next, err := json.MarshalIndent(r.next, "", "  ")
	if err != nil {
		return err
	}
	next = append(next, '\n')
	if len(next) > 1<<20 {
		return errors.New("RYPE.lock would exceed 1 MiB. Run rype fetch to refresh all dependencies")
	}
	for _, key := range r.pending {
		dest, old := filepath.Join(root, key), filepath.Join(stage, ".old-"+key)
		err := os.Rename(dest, old)
		if err != nil && !os.IsNotExist(err) {
			return err
		}
		if err := os.Rename(filepath.Join(stage, key), dest); err != nil {
			os.Rename(old, dest)
			return err
		}
	}
	if bytes.Equal(raw, next) {
		return nil
	}
	return writeAtomic(path, next)
}
