package main

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"strings"
	"time"
)

const (
	ociManifestType = "application/vnd.oci.image.manifest.v1+json"
	ryppLayerType   = "application/vnd.rype.package.v1+zip"
)

// fetchRegistry pulls a single ORAS file from a public GitHub package. The
// caller validates the repository and exact version and checks any lock pin.
func fetchRegistry(ctx context.Context, repo, version string, maxBytes int64) ([]byte, error) {
	return pullGHCR(ctx, repo, version, maxBytes, nil)
}

func pullGHCR(ctx context.Context, repo, version string, maxBytes int64, transport http.RoundTripper) ([]byte, error) {
	ctx, cancel := context.WithTimeout(ctx, 2*time.Minute)
	defer cancel()

	// Request only an anonymous pull token. Never consult Docker or GitHub credentials.
	scope := url.QueryEscape("repository:" + repo + ":pull")
	auth, err := registryGet(ctx, transport, "token", "token?service=ghcr.io&scope="+scope, "", 16<<10)
	if err != nil {
		return nil, err
	}
	var credentials struct {
		Token       string
		AccessToken string `json:"access_token"`
	}
	if json.Unmarshal(auth, &credentials) != nil {
		return nil, errors.New("invalid GHCR token response")
	}
	token := credentials.Token
	if token == "" {
		token = credentials.AccessToken
	}
	if token == "" || strings.ContainsAny(token, " \t\r\n") {
		return nil, errors.New("missing or invalid GHCR pull token")
	}

	base := "v2/" + repo + "/"
	data, err := registryGet(ctx, transport, "manifest", base+"manifests/"+version, token, 128<<10)
	if err != nil {
		return nil, err
	}
	var manifest struct {
		SchemaVersion int
		MediaType     string
		Layers        []struct {
			MediaType   string
			Digest      string
			Size        int64
			Annotations map[string]string
		}
	}
	if json.Unmarshal(data, &manifest) != nil || manifest.SchemaVersion != 2 ||
		(manifest.MediaType != "" && manifest.MediaType != ociManifestType) || len(manifest.Layers) != 1 {
		return nil, errors.New("expected an OCI manifest containing one .rypp file")
	}
	layer := manifest.Layers[0]
	// The title is metadata only. Never use it as a path or follow layer URLs.
	title := layer.Annotations["org.opencontainers.image.title"]
	if (title == "" && layer.MediaType != ryppLayerType) || (title != "" && !strings.HasSuffix(title, ".rypp")) {
		return nil, errors.New("GHCR artifact must contain a .rypp file")
	}
	if layer.Size <= 0 || layer.Size > maxBytes {
		return nil, fmt.Errorf("invalid GHCR package size (expected 1 to %d bytes)", maxBytes)
	}
	digest, ok := strings.CutPrefix(layer.Digest, "sha256:")
	if _, err := hex.DecodeString(digest); !ok || len(digest) != sha256.Size*2 || err != nil || digest != strings.ToLower(digest) {
		return nil, errors.New("expected a SHA-256 package digest")
	}
	body, err := registryGet(ctx, transport, "blob", base+"blobs/"+layer.Digest, token, layer.Size)
	if err != nil {
		return nil, err
	}
	if int64(len(body)) != layer.Size || fmt.Sprintf("%x", sha256.Sum256(body)) != digest {
		return nil, errors.New("GHCR package size or SHA-256 does not match its manifest")
	}
	return body, nil
}

func registryGet(ctx context.Context, transport http.RoundTripper, kind, path, token string, limit int64) ([]byte, error) {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, "https://ghcr.io/"+path, nil)
	if err != nil {
		return nil, errors.New("invalid GHCR request")
	}
	if token != "" {
		req.Header.Set("Authorization", "Bearer "+token)
	}
	if kind == "manifest" {
		req.Header.Set("Accept", ociManifestType)
	}
	req.Header.Set("Accept-Encoding", "identity")

	client := http.Client{Transport: transport, CheckRedirect: func(next *http.Request, via []*http.Request) error {
		// GHCR can return a signed CDN URL for a blob. Only that hop is allowed.
		if kind != "blob" || len(via) != 1 || next.URL.Scheme != "https" ||
			next.URL.Host != "pkg-containers.githubusercontent.com" || next.URL.User != nil {
			return http.ErrUseLastResponse
		}
		next.Header.Del("Authorization")
		next.Header.Del("Referer")
		return nil
	}}
	resp, err := client.Do(req)
	if err != nil {
		if ctx.Err() != nil {
			return nil, ctx.Err()
		}
		// HTTP errors can contain signed URLs.
		return nil, fmt.Errorf("could not download GHCR %s over HTTPS", kind)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("GHCR %s returned HTTP %d (check the package name, version and public visibility)", kind, resp.StatusCode)
	}
	if resp.ContentLength > limit {
		return nil, fmt.Errorf("GHCR %s exceeds %d bytes", kind, limit)
	}
	data, err := io.ReadAll(io.LimitReader(resp.Body, limit+1))
	if err != nil {
		return nil, fmt.Errorf("could not read GHCR %s", kind)
	}
	if int64(len(data)) > limit {
		return nil, fmt.Errorf("GHCR %s exceeds %d bytes", kind, limit)
	}
	return data, nil
}
