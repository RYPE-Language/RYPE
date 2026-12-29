package main

import (
	"errors"
	"fmt"
	"path/filepath"
	"regexp"
	"strings"
	"unicode/utf8"
)

var (
	versionPattern   = regexp.MustCompile("^[0-9]+([.][0-9]+)*(-[a-zA-Z0-9]+([.-][a-zA-Z0-9]+)*)?$")
	repoPattern      = regexp.MustCompile("^[a-z0-9]+(-[a-z0-9]+)*/[a-z0-9]+(([._]|__|-+)[a-z0-9]+)*$")
	keyPattern       = regexp.MustCompile("^[A-Za-z0-9_-]+$")
	namespacePattern = regexp.MustCompile("^[A-Za-z_][A-Za-z0-9_]*$")
)

type dependency struct {
	key, source   string
	repo, version string // empty for a local .rypp
}

type manifest struct {
	project, version, namespace, exclude string
	packages                             []dependency
	local                                []dependency // bundled modules and project directories
}

func validVersion(s string) bool {
	return len(s) <= 128 && versionPattern.MatchString(s)
}

// The driver supports one quoted string per setting and # outside quotes.
func stripComment(line string) string {
	var quote byte
	for i := 0; i < len(line); i++ {
		c := line[i]
		if quote == '"' && c == '\\' {
			i++
		} else if quote != 0 && c == quote {
			quote = 0
		} else if quote == 0 {
			if c == '#' {
				return line[:i]
			}
			if c == '"' || c == '\'' {
				quote = c
			}
		}
	}
	return line
}

func parseManifest(data []byte, packaged bool) (manifest, error) {
	var m manifest
	if len(data) > 1<<20 || !utf8.Valid(data) || strings.IndexByte(string(data), 0) != -1 {
		return m, errors.New("expected a UTF-8 RYPE.toml up to 1 MiB")
	}
	section := ""
	fields, tables, keys := map[string]string{}, map[string]bool{}, map[string]bool{}
	trim := func(s string) string { return strings.Trim(s, " \r\t") }
	for i, line := range strings.Split(strings.TrimPrefix(string(data), "\ufeff"), "\n") {
		line = trim(stripComment(line))
		if line == "" {
			continue
		}
		if line[0] == '[' {
			if !strings.HasSuffix(line, "]") {
				return m, fmt.Errorf("unterminated table on line %d", i+1)
			}
			section = trim(line[1 : len(line)-1])
			if strings.EqualFold(section, "dependencies") {
				section = "dependencies"
			}
			if section == "RYPE" || section == "dependencies" {
				if tables[section] {
					return m, fmt.Errorf("duplicate [%s]", section)
				}
				tables[section] = true
			}
			continue
		}
		if section != "RYPE" && section != "dependencies" {
			continue
		}
		name, v, ok := strings.Cut(line, "=")
		name, v = trim(name), trim(v)
		if !ok {
			return m, fmt.Errorf("expected key = value on line %d", i+1)
		}
		if section == "RYPE" {
			switch name {
			case "Project", "Version", "Namespace", "Kind", "Exclude":
			default:
				continue
			}
		}
		if len(v) < 3 || (v[0] != '\'' && v[0] != '"') || v[0] != v[len(v)-1] || strings.IndexByte(v[1:len(v)-1], v[0]) >= 0 {
			return m, fmt.Errorf("expected a nonempty quoted string on line %d", i+1)
		}
		v = v[1 : len(v)-1]
		if section == "RYPE" {
			if fields[name] != "" {
				return m, fmt.Errorf("duplicate %s", name)
			}
			fields[name] = v
			continue
		}
		lower := strings.ToLower(name)
		if !keyPattern.MatchString(name) || keys[lower] {
			return m, fmt.Errorf("invalid or duplicate dependency %q", name)
		}
		keys[lower] = true
		d := dependency{key: name, source: v}
		switch {
		case v == "rype:vr" || v == "rype:gamepad":
			m.local = append(m.local, d)
			continue
		case strings.HasPrefix(v, "ghcr:"):
			d.repo, d.version, ok = strings.Cut(v[5:], "@")
			if !ok || len(d.repo) > 255 || !repoPattern.MatchString(d.repo) || !validVersion(d.version) {
				return m, fmt.Errorf("%s: expected ghcr:owner/package@1.0.0 with a lowercase repository and exact version", name)
			}
		case packaged:
			return m, fmt.Errorf("%s: distributed packages may depend only on bundled modules and versioned ghcr: packages", name)
		case strings.HasPrefix(v, "/") || strings.ContainsAny(v, ":\\*?\"<>|\r\n"):
			return m, fmt.Errorf("%s: expected a relative path using '/'", name)
		case !strings.EqualFold(filepath.Ext(v), ".rypp"):
			m.local = append(m.local, d)
			continue // ordinary local projects are resolved by the driver
		}
		if !portablePackageComponent(name) || len(name) > 128 || len(v) > 4096 {
			return m, fmt.Errorf("%s: invalid package key or path", name)
		}
		m.packages = append(m.packages, d)
	}
	m.project, m.version, m.exclude, m.namespace = fields["Project"], fields["Version"], fields["Exclude"], fields["Namespace"]
	if m.project == "" || m.version == "" {
		return m, errors.New("missing [RYPE] Project or Version")
	}
	if packaged {
		if !portablePackageComponent(m.project) || m.project == "RYPE" || !validVersion(m.version) || len(m.project)+len(m.version) > 249 {
			return m, errors.New("expected a portable library Project and numeric Version such as 1.0.0")
		}
		if kind := fields["Kind"]; kind != "" && kind != "library" {
			return m, errors.New("invalid package Kind")
		}
		if m.exclude != "" && !portablePackageComponent(m.exclude) {
			return m, errors.New("invalid Exclude")
		}
		if m.namespace == "" {
			m.namespace = strings.NewReplacer(" ", "", "-", "", ".", "").Replace(m.project)
			if m.namespace == "" || (m.namespace[0] >= '0' && m.namespace[0] <= '9') {
				m.namespace = "_" + m.namespace
			}
		}
		if !namespacePattern.MatchString(m.namespace) || len(m.namespace) > 128 || !portablePackageComponent(m.namespace) {
			return m, errors.New("invalid package Namespace")
		}
	}
	return m, nil
}
