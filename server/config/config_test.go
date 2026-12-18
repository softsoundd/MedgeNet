package config

import (
	"os"
	"path/filepath"
	"reflect"
	"testing"
)

func loadWithINI(t *testing.T, ini string) Config {
	t.Helper()
	path := filepath.Join(t.TempDir(), "server.ini")
	if err := os.WriteFile(path, []byte(ini), 0o600); err != nil {
		t.Fatal(err)
	}
	t.Setenv("MEDGENET_CONFIG", path)
	t.Setenv("MEDGENET_PERSONA_TOKEN_KEY", "")
	t.Setenv("MEDGENET_PERSONA_TOKEN_TTL", "")
	t.Setenv("MEDGENET_PERSONA_TOKEN_AUDIENCES", "")
	return Load()
}

func TestPersonaTokensAreOffByDefault(t *testing.T) {
	for name, ini := range map[string]string{
		"no section":    "[network]\nfesl_port = 18680\n",
		"empty setting": "[persona_token]\nkey_path =\naudiences =\nttl = 600\n",
	} {
		cfg := loadWithINI(t, ini)
		if cfg.PersonaTokenKey != "" || len(cfg.PersonaTokenAudiences) != 0 {
			t.Errorf("%s: key %q audiences %v, want both empty", name, cfg.PersonaTokenKey, cfg.PersonaTokenAudiences)
		}
	}
}

func TestPersonaTokenSettings(t *testing.T) {
	cfg := loadWithINI(t, "[persona_token]\nkey_path = keys/persona_token.key\naudiences = lobby.example, ,relay.example\nttl = 300\n")
	if cfg.PersonaTokenKey != filepath.Clean("keys/persona_token.key") || cfg.PersonaTokenTTLSec != 300 {
		t.Fatalf("key %q ttl %d", cfg.PersonaTokenKey, cfg.PersonaTokenTTLSec)
	}
	if want := []string{"lobby.example", "relay.example"}; !reflect.DeepEqual(cfg.PersonaTokenAudiences, want) {
		t.Fatalf("audiences %v, want %v", cfg.PersonaTokenAudiences, want)
	}

	t.Setenv("MEDGENET_PERSONA_TOKEN_KEY", "/data/persona_token.key")
	t.Setenv("MEDGENET_PERSONA_TOKEN_AUDIENCES", "other.example")
	cfg = Load()
	if cfg.PersonaTokenKey != filepath.Clean("/data/persona_token.key") {
		t.Fatalf("env key %q", cfg.PersonaTokenKey)
	}
	if want := []string{"other.example"}; !reflect.DeepEqual(cfg.PersonaTokenAudiences, want) {
		t.Fatalf("env audiences %v, want %v", cfg.PersonaTokenAudiences, want)
	}
}
