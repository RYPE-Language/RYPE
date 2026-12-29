package main

import (
	"context"
	"crypto/sha256"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
)

type testGHCR func(*http.Request, *httptest.ResponseRecorder) error

func (handler testGHCR) RoundTrip(req *http.Request) (*http.Response, error) {
	recorder := httptest.NewRecorder()
	if err := handler(req, recorder); err != nil {
		return nil, err
	}
	return recorder.Result(), nil
}

const (
	testGHCRBlob  = "package"
	testGHCRToken = `{"token":"pull-only"}`
	testGHCRCDN   = "https://pkg-containers.githubusercontent.com/file?sig=private"
)

var testGHCRDigest = fmt.Sprintf("sha256:%x", sha256.Sum256([]byte(testGHCRBlob)))

func ghcrManifest(layers string) string {
	return fmt.Sprintf(`{"schemaVersion":2,"mediaType":%q,"layers":[%s]}`, ociManifestType, layers)
}

// Exercise the complete public restore path, including the real ZIP reader,
// without requiring a published test artifact or network access.
func TestRegistryArchiveRestore(t *testing.T) {
	dir := t.TempDir()
	m := consumer(t, "MyProject2 = 'ghcr:example/myproject2@1.0.0'\nOther = 'ghcr:example/other@2.0'")
	archive := testPackage(t, "MyProject2", "1.0.0", "")
	digest := fmt.Sprintf("sha256:%x", sha256.Sum256(archive))
	layer := fmt.Sprintf(`{"mediaType":%q,"digest":%q,"size":%d,"annotations":{"org.opencontainers.image.title":"MyProject2-1.0.0.rypp"}}`, ryppLayerType, digest, len(archive))
	mock := testGHCR(func(r *http.Request, w *httptest.ResponseRecorder) error {
		switch r.URL.Path {
		case "/token":
			w.WriteString(testGHCRToken)
		case "/v2/example/myproject2/manifests/1.0.0":
			w.WriteString(ghcrManifest(layer))
		case "/v2/example/myproject2/blobs/" + digest:
			w.Write(archive)
		default:
			t.Fatalf("unexpected URL %s", r.URL)
		}
		return nil
	})
	err := use(t.Context(), dir, m, "ghcr:example/myproject2@1.0.0", func(ctx context.Context, repo, version string, limit int64) ([]byte, error) {
		return pullGHCR(ctx, repo, version, limit, mock)
	})
	if err != nil {
		t.Fatal(err)
	}
	lock, _, err := loadLock(filepath.Join(dir, "RYPE.lock"))
	if err != nil || len(lock.Packages) != 1 || "sha256:"+lock.Packages["MyProject2"].SHA256 != digest {
		t.Fatalf("expected pin %s, got %v (%v)", digest, lock, err)
	}
	pkg := filepath.Join(dir, "target", "packages", "MyProject2")
	if !matches(filepath.Join(pkg, ".rype-source"), []byte(m.packages[0].source)) ||
		!matches(filepath.Join(pkg, "src", "Externals.ryp"), []byte("publ func Add(var int a, b { return a + b; })\n")) {
		t.Fatal("unexpected restored package")
	}
}

func TestPullGHCR(t *testing.T) {
	for _, tc := range []struct {
		name, auth, metadata string
		redirect             bool
	}{
		{"custom media", testGHCRToken, `"mediaType":"application/vnd.rype.package.v1+zip"`, false},
		{"ORAS title and signed URL", `{"access_token":"pull-only"}`, `"mediaType":"application/octet-stream","annotations":{"org.opencontainers.image.title":"MyProject2.rypp"}`, true},
	} {
		t.Run(tc.name, func(t *testing.T) {
			mock := testGHCR(func(r *http.Request, w *httptest.ResponseRecorder) error {
				if r.Method != "GET" || r.URL.Scheme != "https" || r.Header.Get("Cookie") != "" {
					t.Fatal("unexpected registry request")
				}
				auth := r.Header.Get("Authorization")
				if r.URL.String() == testGHCRCDN {
					if !tc.redirect || auth != "" || r.Header.Get("Referer") != "" {
						t.Fatal("unexpected or authenticated CDN request")
					}
					w.WriteString(testGHCRBlob)
					return nil
				}
				if r.URL.Host != "ghcr.io" || (r.URL.Path != "/token" && auth != "Bearer pull-only") {
					t.Fatal("unexpected host or credentials")
				}
				switch r.URL.Path {
				case "/token":
					query := r.URL.Query()
					if auth != "" || query.Get("service") != "ghcr.io" || query.Get("scope") != "repository:example/myproject2:pull" {
						t.Fatal("expected an anonymous, repository-scoped token request")
					}
					w.WriteString(tc.auth)
				case "/v2/example/myproject2/manifests/1.0.0-rc.1":
					if r.Header.Get("Accept") != ociManifestType {
						t.Fatal("expected an OCI manifest request")
					}
					w.WriteString(ghcrManifest(fmt.Sprintf(`{%s,"digest":%q,"size":7,"urls":["https://example.invalid"]}`, tc.metadata, testGHCRDigest)))
				case "/v2/example/myproject2/blobs/" + testGHCRDigest:
					if tc.redirect {
						http.Redirect(w, r, testGHCRCDN, http.StatusTemporaryRedirect)
					} else {
						w.WriteString(testGHCRBlob)
					}
				default:
					t.Fatalf("unknown endpoint %s", r.URL.Path)
				}
				return nil
			})
			data, err := pullGHCR(t.Context(), "example/myproject2", "1.0.0-rc.1", 7, mock)
			if err != nil || string(data) != testGHCRBlob {
				t.Fatalf("unexpected pull result %q, %v", data, err)
			}
		})
	}
}

func TestPullGHCRRejectsInvalidData(t *testing.T) {
	layer := fmt.Sprintf(`{"mediaType":%q,"digest":%q,"size":7}`, ryppLayerType, testGHCRDigest)
	manifest := ghcrManifest(layer)
	for _, tc := range []struct {
		name      string
		responses []string
	}{
		{"token malformed", []string{"{"}},
		{"token missing", []string{"{}"}},
		{"token invalid", []string{`{"token":"bad\r\nvalue"}`}},
		{"token oversized", []string{testGHCRToken + strings.Repeat(" ", 16<<10)}},
		{"manifest oversized", []string{testGHCRToken, manifest + strings.Repeat(" ", 128<<10)}},
		{"manifest malformed", []string{testGHCRToken, "{"}},
		{"schema", []string{testGHCRToken, strings.Replace(manifest, "2", "1", 1)}},
		{"index", []string{testGHCRToken, strings.ReplaceAll(manifest, ociManifestType, "application/vnd.oci.image.index.v1+json")}},
		{"empty", []string{testGHCRToken, ghcrManifest("")}},
		{"multiple", []string{testGHCRToken, ghcrManifest(layer + "," + layer)}},
		{"unrelated file", []string{testGHCRToken, strings.ReplaceAll(manifest, ryppLayerType, "application/octet-stream")}},
		{"digest format", []string{testGHCRToken, strings.ReplaceAll(manifest, testGHCRDigest, "sha256:../../other")}},
		{"digest algorithm", []string{testGHCRToken, strings.ReplaceAll(manifest, "sha256", "sha512")}},
		{"size zero", []string{testGHCRToken, strings.ReplaceAll(manifest, `"size":7`, `"size":0`)}},
		{"size too large", []string{testGHCRToken, strings.ReplaceAll(manifest, `"size":7`, `"size":8`)}},
		{"short", []string{testGHCRToken, manifest, "pack"}},
		{"long", []string{testGHCRToken, manifest, "packages"}},
		{"wrong digest", []string{testGHCRToken, manifest, "corrupt"}},
	} {
		t.Run(tc.name, func(t *testing.T) {
			n := 0
			mock := testGHCR(func(r *http.Request, w *httptest.ResponseRecorder) error {
				if n >= len(tc.responses) {
					t.Fatal("request after invalid data")
				}
				w.WriteString(tc.responses[n])
				n++
				return nil
			})
			data, err := pullGHCR(t.Context(), "owner/repo", "1.0.0", 7, mock)
			if err == nil || data != nil || n != len(tc.responses) {
				t.Fatalf("expected rejection on request %d, got %v after %d", len(tc.responses), err, n)
			}
		})
	}
}

func TestRegistryErrors(t *testing.T) {
	for _, tc := range []struct{ kind, location string }{
		{"token", testGHCRCDN},
		{"manifest", testGHCRCDN},
		{"blob", "http://pkg-containers.githubusercontent.com/"},
		{"blob", "https://pkg-containers.githubusercontent.com.example.invalid/"},
		{"blob", "https://foo@pkg-containers.githubusercontent.com/"},
		{"blob", "https://pkg-containers.githubusercontent.com:1234/"},
		{"blob", testGHCRCDN},
		{"blob", ""},
	} {
		t.Run(tc.kind+" "+tc.location, func(t *testing.T) {
			mock := testGHCR(func(r *http.Request, w *httptest.ResponseRecorder) error {
				if r.URL.Host != "ghcr.io" {
					if tc.kind != "blob" || tc.location != testGHCRCDN {
						t.Fatal("followed an unexpected redirect")
					}
					return fmt.Errorf("network error fetching %s", r.URL)
				}
				if tc.location == "" {
					http.Error(w, "private error message", http.StatusForbidden)
				} else {
					http.Redirect(w, r, tc.location, http.StatusFound)
				}
				return nil
			})
			_, err := registryGet(t.Context(), mock, tc.kind, "test", "pull-only", 7)
			if err == nil || strings.Contains(err.Error(), "private") || strings.Contains(err.Error(), "pull-only") {
				t.Fatalf("expected sanitized registry error, got %v", err)
			}
		})
	}
	ctx, cancel := context.WithCancel(t.Context())
	cancel()
	mock := testGHCR(func(r *http.Request, w *httptest.ResponseRecorder) error { return r.Context().Err() })
	if _, err := pullGHCR(ctx, "owner/repo", "1.0.0", 7, mock); !errors.Is(err, context.Canceled) {
		t.Fatal("expected cancellation")
	}
}
