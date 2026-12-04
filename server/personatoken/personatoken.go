// Package personatoken lets other servers (a multiplayer lobby, a relay) know who a player is without sharing this
// server's sessions: after NuLoginPersona the game can ask the HTTP server for a short signed pass naming its
// persona (GET /persona/token?lkey=<the session's lkey>), hand it to the other server, and that server checks the
// Ed25519 signature with this server's public key (GET /persona/pubkey) on its own, offline.
//
// The lkey never leaves this server's clients: the other servers only ever see the pass, which cannot be used to log
// in here and expires after a few minutes (the client asks for a new one whenever it needs it).
//
// Pass format: base64url(JSON payload) "." base64url(Ed25519 signature of the payload's bytes), no padding.
package personatoken

import (
	"crypto/ed25519"
	"crypto/rand"
	"encoding/base64"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

// Identity is the logged-in persona a session's lkey stands for.
type Identity struct {
	AccountID   int64
	PersonaID   int64
	PersonaName string
}

// Claims is what a pass says.
type Claims struct {
	Version     int    `json:"v"`
	AccountID   int64  `json:"aid"`
	PersonaID   int64  `json:"pid"`
	PersonaName string `json:"name"`
	IssuedAt    int64  `json:"iat"`
	ExpiresAt   int64  `json:"exp"`
}

const claimsVersion = 1

var (
	ErrMalformed = errors.New("malformed persona token")
	ErrSignature = errors.New("persona token signature does not match")
	ErrExpired   = errors.New("persona token expired")
	ErrVersion   = errors.New("unsupported persona token version")
)

// Registry maps the lkey of every session logged into a persona to that persona. Safe for concurrent use.
type Registry struct {
	mu       sync.Mutex
	sessions map[string]Identity
}

func NewRegistry() *Registry {
	return &Registry{sessions: map[string]Identity{}}
}

// Set records lkey as a session of id (an empty lkey is ignored).
func (r *Registry) Set(lkey string, id Identity) {
	if r == nil || lkey == "" {
		return
	}
	r.mu.Lock()
	r.sessions[lkey] = id
	r.mu.Unlock()
}

// Remove forgets lkey (a new login of the session, or its connection closed).
func (r *Registry) Remove(lkey string) {
	if r == nil || lkey == "" {
		return
	}
	r.mu.Lock()
	delete(r.sessions, lkey)
	r.mu.Unlock()
}

// Lookup returns the persona of an active session's lkey.
func (r *Registry) Lookup(lkey string) (Identity, bool) {
	if r == nil || lkey == "" {
		return Identity{}, false
	}
	r.mu.Lock()
	id, ok := r.sessions[lkey]
	r.mu.Unlock()
	return id, ok
}

// Signer issues passes with this server's private key.
type Signer struct {
	key ed25519.PrivateKey
	ttl time.Duration
}

// LoadOrCreateSigner reads the private key's seed (base64, 32 bytes) from path, or creates a new key there (0600)
// when the file does not exist yet. Keep the file: a new key invalidates every lobby server's copy of the public one.
func LoadOrCreateSigner(path string, ttl time.Duration) (*Signer, error) {
	data, err := os.ReadFile(path)
	if err == nil {
		seed, err := base64.StdEncoding.DecodeString(strings.TrimSpace(string(data)))
		if err != nil || len(seed) != ed25519.SeedSize {
			return nil, errors.New("persona token key file is not a base64 Ed25519 seed: " + path)
		}
		return &Signer{key: ed25519.NewKeyFromSeed(seed), ttl: ttl}, nil
	}
	if !errors.Is(err, os.ErrNotExist) {
		return nil, err
	}
	_, key, err := ed25519.GenerateKey(rand.Reader)
	if err != nil {
		return nil, err
	}
	if dir := filepath.Dir(path); dir != "" {
		_ = os.MkdirAll(dir, 0o700)
	}
	encoded := base64.StdEncoding.EncodeToString(key.Seed()) + "\n"
	if err := os.WriteFile(path, []byte(encoded), 0o600); err != nil {
		return nil, err
	}
	return &Signer{key: key, ttl: ttl}, nil
}

// NewSigner wraps a private key (tests, or a key kept elsewhere).
func NewSigner(key ed25519.PrivateKey, ttl time.Duration) *Signer {
	return &Signer{key: key, ttl: ttl}
}

// PublicKey is the key lobby servers verify passes with, base64url without padding.
func (s *Signer) PublicKey() string {
	return base64.RawURLEncoding.EncodeToString(s.key.Public().(ed25519.PublicKey))
}

// Issue signs a pass for id, valid from now for the signer's lifetime.
func (s *Signer) Issue(id Identity, now time.Time) (string, error) {
	payload, err := json.Marshal(Claims{
		Version:     claimsVersion,
		AccountID:   id.AccountID,
		PersonaID:   id.PersonaID,
		PersonaName: id.PersonaName,
		IssuedAt:    now.Unix(),
		ExpiresAt:   now.Add(s.ttl).Unix(),
	})
	if err != nil {
		return "", err
	}
	signature := ed25519.Sign(s.key, payload)
	return base64.RawURLEncoding.EncodeToString(payload) + "." + base64.RawURLEncoding.EncodeToString(signature), nil
}

// ParsePublicKey reads a key as PublicKey writes it.
func ParsePublicKey(text string) (ed25519.PublicKey, error) {
	raw, err := base64.RawURLEncoding.DecodeString(strings.TrimSpace(text))
	if err != nil || len(raw) != ed25519.PublicKeySize {
		return nil, errors.New("not a base64url Ed25519 public key")
	}
	return ed25519.PublicKey(raw), nil
}

// Verify checks a pass's signature with publicKey and its expiry against now, and returns what it says. For the
// servers that receive passes (they only need this function and the public key).
func Verify(publicKey ed25519.PublicKey, token string, now time.Time) (Claims, error) {
	var claims Claims
	encodedPayload, encodedSignature, ok := strings.Cut(strings.TrimSpace(token), ".")
	if !ok {
		return claims, ErrMalformed
	}
	payload, err := base64.RawURLEncoding.DecodeString(encodedPayload)
	if err != nil {
		return claims, ErrMalformed
	}
	signature, err := base64.RawURLEncoding.DecodeString(encodedSignature)
	if err != nil || len(signature) != ed25519.SignatureSize {
		return claims, ErrMalformed
	}
	if !ed25519.Verify(publicKey, payload, signature) {
		return claims, ErrSignature
	}
	if err := json.Unmarshal(payload, &claims); err != nil {
		return claims, ErrMalformed
	}
	if claims.Version != claimsVersion {
		return claims, ErrVersion
	}
	if now.Unix() >= claims.ExpiresAt {
		return claims, ErrExpired
	}
	return claims, nil
}
