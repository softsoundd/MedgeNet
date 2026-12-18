package personatoken

import (
	"crypto/ed25519"
	"crypto/rand"
	"encoding/base64"
	"encoding/json"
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

func publicKeyOf(t *testing.T, signer *Signer) ed25519.PublicKey {
	t.Helper()
	public, err := ParsePublicKey(signer.PublicKey())
	if err != nil {
		t.Fatal(err)
	}
	return public
}

func TestIssueAndVerify(t *testing.T) {
	signer := newTestSigner(t)
	now := time.Unix(1_700_000_000, 0)
	token, err := signer.Issue(Identity{PersonaID: 42, PersonaName: "faith"}, "lobby.example", now)
	if err != nil {
		t.Fatal(err)
	}
	public := publicKeyOf(t, signer)
	claims, err := Verify([]ed25519.PublicKey{public}, token, "lobby.example", now.Add(time.Minute))
	if err != nil {
		t.Fatalf("verify: %v", err)
	}
	if claims.PersonaID != 42 || claims.PersonaName != "faith" || claims.Audience != "lobby.example" {
		t.Fatalf("claims = %+v", claims)
	}
	if claims.KeyID != signer.KeyID() || claims.KeyID != KeyID(public) {
		t.Fatalf("key id = %q, signer %q", claims.KeyID, signer.KeyID())
	}
	if claims.IssuedAt != now.Unix() || claims.ExpiresAt != now.Add(10*time.Minute).Unix() {
		t.Fatalf("iat/exp = %d/%d", claims.IssuedAt, claims.ExpiresAt)
	}
}

func TestPassCarriesOnlyThePersona(t *testing.T) {
	signer := newTestSigner(t)
	token, err := signer.Issue(Identity{PersonaID: 42, PersonaName: "faith"}, "lobby.example", time.Now())
	if err != nil {
		t.Fatal(err)
	}
	payload, err := base64.RawURLEncoding.DecodeString(strings.SplitN(token, ".", 2)[0])
	if err != nil {
		t.Fatal(err)
	}
	var fields map[string]any
	if err := json.Unmarshal(payload, &fields); err != nil {
		t.Fatal(err)
	}
	want := []string{"aud", "exp", "iat", "kid", "name", "pid", "v"}
	if len(fields) != len(want) {
		t.Fatalf("pass fields = %v, want %v", fields, want)
	}
	for _, name := range want {
		if _, ok := fields[name]; !ok {
			t.Fatalf("pass fields = %v, want %v", fields, want)
		}
	}
}

func TestIssueNeedsAnAudience(t *testing.T) {
	if _, err := newTestSigner(t).Issue(Identity{PersonaID: 1, PersonaName: "faith"}, "", time.Now()); err == nil {
		t.Fatal("issued a pass without an audience")
	}
}

func TestVerifyRejectsTamperedExpiredForeignAndMisaddressedTokens(t *testing.T) {
	signer := newTestSigner(t)
	now := time.Unix(1_700_000_000, 0)
	token, _ := signer.Issue(Identity{PersonaID: 1, PersonaName: "faith"}, "lobby.example", now)
	keys := []ed25519.PublicKey{publicKeyOf(t, signer)}

	// another persona's name in the payload, the signature kept
	other, _ := signer.Issue(Identity{PersonaID: 2, PersonaName: "kate"}, "lobby.example", now)
	forged := strings.SplitN(other, ".", 2)[0] + "." + strings.SplitN(token, ".", 2)[1]
	if _, err := Verify(keys, forged, "lobby.example", now); !errors.Is(err, ErrSignature) {
		t.Fatalf("forged: err = %v, want ErrSignature", err)
	}
	if _, err := Verify(keys, token, "lobby.example", now.Add(11*time.Minute)); !errors.Is(err, ErrExpired) {
		t.Fatalf("expired: err = %v, want ErrExpired", err)
	}
	if _, err := Verify(keys, token, "other.example", now); !errors.Is(err, ErrAudience) {
		t.Fatalf("other audience: err = %v, want ErrAudience", err)
	}
	if _, err := Verify(keys, token, "", now); !errors.Is(err, ErrAudience) {
		t.Fatalf("no audience: err = %v, want ErrAudience", err)
	}
	foreign := []ed25519.PublicKey{publicKeyOf(t, newTestSigner(t))}
	if _, err := Verify(foreign, token, "lobby.example", now); !errors.Is(err, ErrUnknownKey) {
		t.Fatalf("other key: err = %v, want ErrUnknownKey", err)
	}
	if _, err := Verify(nil, token, "lobby.example", now); !errors.Is(err, ErrUnknownKey) {
		t.Fatalf("no keys: err = %v, want ErrUnknownKey", err)
	}
	for _, bad := range []string{"", "nodot", "!!.!!", token + "x"} {
		if _, err := Verify(keys, bad, "lobby.example", now); err == nil {
			t.Fatalf("Verify(%q) accepted a malformed token", bad)
		}
	}
}

func TestVerifyPicksThePinnedKeyByKeyID(t *testing.T) {
	old, current := newTestSigner(t), newTestSigner(t)
	keys := []ed25519.PublicKey{publicKeyOf(t, old), publicKeyOf(t, current)}
	now := time.Unix(1_700_000_000, 0)
	for _, signer := range []*Signer{old, current} {
		token, _ := signer.Issue(Identity{PersonaID: 7, PersonaName: "faith"}, "lobby.example", now)
		if _, err := Verify(keys, token, "lobby.example", now); err != nil {
			t.Fatalf("key %s: %v", signer.KeyID(), err)
		}
	}
	if old.KeyID() == current.KeyID() {
		t.Fatal("two keys share a key id")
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
	if first.PublicKey() != second.PublicKey() || first.KeyID() != second.KeyID() {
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
