package personatoken

import (
	"crypto/ed25519"
	"crypto/rand"
	"errors"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func newTestSigner(t *testing.T) *Signer {
	t.Helper()
	_, key, err := ed25519.GenerateKey(rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	return NewSigner(key, 10*time.Minute)
}

func TestIssueAndVerify(t *testing.T) {
	signer := newTestSigner(t)
	now := time.Unix(1_700_000_000, 0)
	token, err := signer.Issue(Identity{AccountID: 7, PersonaID: 42, PersonaName: "faith"}, now)
	if err != nil {
		t.Fatal(err)
	}
	public, err := ParsePublicKey(signer.PublicKey())
	if err != nil {
		t.Fatal(err)
	}
	claims, err := Verify(public, token, now.Add(time.Minute))
	if err != nil {
		t.Fatalf("verify: %v", err)
	}
	if claims.AccountID != 7 || claims.PersonaID != 42 || claims.PersonaName != "faith" {
		t.Fatalf("claims = %+v", claims)
	}
	if claims.ExpiresAt != now.Add(10*time.Minute).Unix() {
		t.Fatalf("expiry = %d", claims.ExpiresAt)
	}
}

func TestVerifyRejectsTamperedExpiredAndForeignTokens(t *testing.T) {
	signer := newTestSigner(t)
	now := time.Unix(1_700_000_000, 0)
	token, _ := signer.Issue(Identity{AccountID: 1, PersonaID: 1, PersonaName: "faith"}, now)
	public, _ := ParsePublicKey(signer.PublicKey())

	// another persona's name in the payload, the signature kept
	other, _ := signer.Issue(Identity{AccountID: 2, PersonaID: 2, PersonaName: "kate"}, now)
	forged := strings.SplitN(other, ".", 2)[0] + "." + strings.SplitN(token, ".", 2)[1]
	if _, err := Verify(public, forged, now); !errors.Is(err, ErrSignature) {
		t.Fatalf("forged: err = %v, want ErrSignature", err)
	}
	if _, err := Verify(public, token, now.Add(11*time.Minute)); !errors.Is(err, ErrExpired) {
		t.Fatalf("expired: err = %v, want ErrExpired", err)
	}
	foreign, _ := ParsePublicKey(newTestSigner(t).PublicKey())
	if _, err := Verify(foreign, token, now); !errors.Is(err, ErrSignature) {
		t.Fatalf("other key: err = %v, want ErrSignature", err)
	}
	for _, bad := range []string{"", "nodot", "!!.!!", token + "x"} {
		if _, err := Verify(public, bad, now); err == nil {
			t.Fatalf("Verify(%q) accepted a malformed token", bad)
		}
	}
}

func TestLoadOrCreateSignerKeepsItsKey(t *testing.T) {
	path := filepath.Join(t.TempDir(), "keys", "persona_token.key")
	first, err := LoadOrCreateSigner(path, time.Minute)
	if err != nil {
		t.Fatal(err)
	}
	second, err := LoadOrCreateSigner(path, time.Minute)
	if err != nil {
		t.Fatal(err)
	}
	if first.PublicKey() != second.PublicKey() {
		t.Fatal("a second load created another key")
	}
}

func TestRegistry(t *testing.T) {
	registry := NewRegistry()
	registry.Set("abc", Identity{PersonaID: 5, PersonaName: "faith"})
	if id, ok := registry.Lookup("abc"); !ok || id.PersonaID != 5 {
		t.Fatalf("lookup = %+v %v", id, ok)
	}
	registry.Remove("abc")
	if _, ok := registry.Lookup("abc"); ok {
		t.Fatal("removed lkey still found")
	}
	if _, ok := registry.Lookup(""); ok {
		t.Fatal("empty lkey found")
	}
	var none *Registry
	none.Set("x", Identity{})
	if _, ok := none.Lookup("x"); ok {
		t.Fatal("nil registry found a session")
	}
}
