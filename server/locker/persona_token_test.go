package locker

import (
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
	server.SetPersonaTokens(registry, signer)
	return server, registry
}

func TestPersonaTokenIsIssuedForAKnownLkeyOnly(t *testing.T) {
	server, registry := newPersonaTokenServer(t)
	registry.Set("lkey1", personatoken.Identity{AccountID: 3, PersonaID: 9, PersonaName: "faith"})

	code, body, _ := server.handleRequest("/persona/pubkey", nil)
	if code != 200 {
		t.Fatalf("pubkey: code %d", code)
	}
	public, err := personatoken.ParsePublicKey(string(body))
	if err != nil {
		t.Fatal(err)
	}

	code, body, _ = server.handleRequest("/persona/token?lkey=lkey1", nil)
	if code != 200 {
		t.Fatalf("token: code %d", code)
	}
	claims, err := personatoken.Verify(public, string(body), time.Now())
	if err != nil {
		t.Fatalf("verify: %v", err)
	}
	if claims.PersonaID != 9 || claims.AccountID != 3 || claims.PersonaName != "faith" {
		t.Fatalf("claims = %+v", claims)
	}

	if code, _, _ := server.handleRequest("/persona/token?lkey=other", nil); code != 403 {
		t.Fatalf("unknown lkey: code %d, want 403", code)
	}
	if code, _, _ := server.handleRequest("/persona/token", nil); code != 403 {
		t.Fatalf("no lkey: code %d, want 403", code)
	}
}

func TestPersonaTokenPathsAreOffWithoutASigner(t *testing.T) {
	server := &Server{}
	for _, path := range []string{"/persona/token?lkey=x", "/persona/pubkey"} {
		if code, _, _ := server.handleRequest(path, nil); code != 404 {
			t.Fatalf("%s: code %d, want 404", path, code)
		}
	}
}
