package locker

import (
	"bytes"
	"crypto/ed25519"
	"encoding/json"
	"path/filepath"
	"testing"
	"time"

	"medgenet-prototype/mlog"
	"medgenet-prototype/personatoken"
)

func newPersonaTokenServer(t *testing.T) (*Server, *personatoken.Registry) {
	t.Helper()
	log, err := mlog.New(filepath.Join(t.TempDir(), "http.log"))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { log.Close() })
	signer, err := personatoken.LoadOrCreateSigner(filepath.Join(t.TempDir(), "persona_token.key"), 10*time.Minute)
	if err != nil {
		t.Fatal(err)
	}
	registry := personatoken.NewRegistry()
	server := &Server{log: log}
	server.SetPersonaTokens(registry, signer, []string{"lobby.example"})
	return server, registry
}

func TestPersonaTokenIsIssuedForAKnownLkeyAndAudienceOnly(t *testing.T) {
	server, registry := newPersonaTokenServer(t)
	registry.Set("lkey1", personatoken.Identity{PersonaID: 9, PersonaName: "faith"})

	code, body, contentType := server.handleRequest("/persona/pubkey", nil)
	if code != 200 || contentType != "application/json" {
		t.Fatalf("pubkey: code %d, %s", code, contentType)
	}
	var published struct {
		KeyID string `json:"kid"`
		Key   string `json:"key"`
	}
	if err := json.Unmarshal(body, &published); err != nil {
		t.Fatal(err)
	}
	public, err := personatoken.ParsePublicKey(published.Key)
	if err != nil {
		t.Fatal(err)
	}
	if published.KeyID != personatoken.KeyID(public) {
		t.Fatalf("pubkey: kid %q does not name key %q", published.KeyID, published.Key)
	}

	code, body, _ = server.handleRequest("/persona/token?lkey=lkey1&aud=lobby.example", nil)
	if code != 200 {
		t.Fatalf("token: code %d", code)
	}
	claims, err := personatoken.Verify([]ed25519.PublicKey{public}, string(body), "lobby.example", time.Now())
	if err != nil {
		t.Fatalf("verify: %v", err)
	}
	if claims.PersonaID != 9 || claims.PersonaName != "faith" || claims.KeyID != published.KeyID {
		t.Fatalf("claims = %+v", claims)
	}

	for path, want := range map[string]int{
		"/persona/token?lkey=other&aud=lobby.example": 403,
		"/persona/token?aud=lobby.example":            403,
		"/persona/token?lkey=lkey1&aud=other.example": 400,
		"/persona/token?lkey=lkey1":                   400,
	} {
		if code, _, _ := server.handleRequest(path, nil); code != want {
			t.Errorf("%s: code %d, want %d", path, code, want)
		}
	}
}

func TestPersonaTokenPathsAreLeftAloneWhenOff(t *testing.T) {
	server := &Server{}
	wantCode, wantBody, wantType := server.handleRequest("/some/other/path", nil)
	for _, path := range []string{"/persona/token?lkey=x&aud=y", "/persona/pubkey"} {
		code, body, contentType := server.handleRequest(path, nil)
		if code != wantCode || !bytes.Equal(body, wantBody) || contentType != wantType {
			t.Fatalf("%s: %d %q %s, want the answer of any other path: %d %q %s",
				path, code, body, contentType, wantCode, wantBody, wantType)
		}
	}
}

func TestBuildHTTPResponseStatusText(t *testing.T) {
	for code, want := range map[int]string{
		200: "HTTP/1.1 200 OK\r\n",
		400: "HTTP/1.1 400 Bad Request\r\n",
		403: "HTTP/1.1 403 Forbidden\r\n",
		404: "HTTP/1.1 404 Not Found\r\n",
		413: "HTTP/1.1 413 Payload Too Large\r\n",
		500: "HTTP/1.1 500 Internal Server Error\r\n",
	} {
		if got := buildHTTPResponse(code, nil, "text/plain", false); !bytes.HasPrefix(got, []byte(want)) {
			t.Errorf("code %d: status line %q, want %q", code, bytes.SplitN(got, []byte("\r\n"), 2)[0], want)
		}
	}
}
