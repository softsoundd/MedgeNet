// Package personatoken lets other services (a multiplayer lobby, a relay) know who a player is without sharing this
// server's sessions. It is off unless the server config turns it on ([persona_token] key_path and audiences).
//
// After NuLoginPersona the game's client can ask the HTTP server for a short signed pass naming its persona
// (GET /persona/token?lkey=<the session's lkey>&aud=<the service it is for>), hand it to that service, and the
// service checks it on its own, offline, with a copy of this server's public key kept in its own config.
//
// The lkey never leaves this server's clients: other services only see the pass, which cannot be used to log in
// here, is only good for the one service it names (its audience) and expires after a few minutes.
//
// Pass format: base64url(JSON claims) "." base64url(Ed25519 signature of the JSON bytes), no padding. The claims
// name the signing key (kid, see KeyID), so a key can be rotated: a service can pin the old and the new key at once.
package personatoken

import (
	"crypto/ed25519"
	"crypto/rand"
	"crypto/sha256"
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
	PersonaID   int64
	PersonaName string
}

// Claims is what a pass says.
type Claims struct {
	Version     int    `json:"v"`
	KeyID       string `json:"kid"`
	Audience    string `json:"aud"`
	PersonaID   int64  `json:"pid"`
	PersonaName string `json:"name"`
	IssuedAt    int64  `json:"iat"`
	ExpiresAt   int64  `json:"exp"`
}

const claimsVersion = 1

var (
	ErrMalformed  = errors.New("malformed persona token")
	ErrUnknownKey = errors.New("persona token signed with a key that is not pinned")
	ErrSignature  = errors.New("persona token signature does not match")
	ErrVersion    = errors.New("unsupported persona token version")
	ErrAudience   = errors.New("persona token is for another audience")
	ErrExpired    = errors.New("persona token expired")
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

// KeyID names a public key in passes: base64url of the first 9 bytes of its SHA-256 (12 characters). It follows
// from the key itself, so a service that pins a key knows its id without any other setting.
func KeyID(publicKey ed25519.PublicKey) string {
	sum := sha256.Sum256(publicKey)
	return base64.RawURLEncoding.EncodeToString(sum[:9])
}

// Signer issues passes with this server's private key.
type Signer struct {
	key ed25519.PrivateKey
	kid string
	ttl time.Duration
}

// LoadOrCreateSigner reads the private key's seed (base64, 32 bytes) from path, or creates a new key there (0600)
// when the file does not exist yet. Keep the file: a new key has a new key id and public key, which every service
// has to pin before it accepts its passes.
func LoadOrCreateSigner(path string, ttl time.Duration) (*Signer, error) {
	data, err := os.ReadFile(path)
	if err == nil {
		seed, err := base64.StdEncoding.DecodeString(strings.TrimSpace(string(data)))
		if err != nil || len(seed) != ed25519.SeedSize {
			return nil, errors.New("persona token key file is not a base64 Ed25519 seed: " + path)
		}
		return NewSigner(ed25519.NewKeyFromSeed(seed), ttl), nil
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
	return NewSigner(key, ttl), nil
}

// NewSigner wraps a private key (tests, or a key kept elsewhere).
func NewSigner(key ed25519.PrivateKey, ttl time.Duration) *Signer {
	return &Signer{key: key, kid: KeyID(key.Public().(ed25519.PublicKey)), ttl: ttl}
}

// PublicKey is the key services verify passes with, base64url without padding.
func (s *Signer) PublicKey() string {
	return base64.RawURLEncoding.EncodeToString(s.key.Public().(ed25519.PublicKey))
}

// KeyID is the id of the signer's key, as passes name it.
func (s *Signer) KeyID() string {
	return s.kid
}

// Issue signs a pass for id, for the service audience, valid from now for the signer's lifetime.
func (s *Signer) Issue(id Identity, audience string, now time.Time) (string, error) {
	if audience == "" {
		return "", errors.New("persona token needs an audience")
	}
	payload, err := json.Marshal(Claims{
		Version:     claimsVersion,
		KeyID:       s.kid,
		Audience:    audience,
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

// Verify checks a pass for the service audience against the keys it pins: the key the pass names must be one of
// them and its signature must match, then the version, the audience and the expiry (against now) are checked. It
// returns what the pass says. For the services that receive passes (they only need this function and the keys).
func Verify(keys []ed25519.PublicKey, token string, audience string, now time.Time) (Claims, error) {
	var claims Claims
	encodedPayload, encodedSignature, ok := strings.Cut(strings.TrimSpace(token), ".")
	if !ok {
		return Claims{}, ErrMalformed
	}
	payload, err := base64.RawURLEncoding.DecodeString(encodedPayload)
	if err != nil {
		return Claims{}, ErrMalformed
	}
	signature, err := base64.RawURLEncoding.DecodeString(encodedSignature)
	if err != nil || len(signature) != ed25519.SignatureSize {
		return Claims{}, ErrMalformed
	}
	// the claims are read before the signature is checked only to find the key they name
	if err := json.Unmarshal(payload, &claims); err != nil {
		return Claims{}, ErrMalformed
	}
	var key ed25519.PublicKey
	for _, candidate := range keys {
		if len(candidate) == ed25519.PublicKeySize && KeyID(candidate) == claims.KeyID {
			key = candidate
			break
		}
	}
	if key == nil {
		return Claims{}, ErrUnknownKey
	}
	if !ed25519.Verify(key, payload, signature) {
		return Claims{}, ErrSignature
	}
	if claims.Version != claimsVersion {
		return claims, ErrVersion
	}
	if claims.Audience == "" || claims.Audience != audience {
		return claims, ErrAudience
	}
	if now.Unix() >= claims.ExpiresAt {
		return claims, ErrExpired
	}
	return claims, nil
}
