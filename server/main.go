package main

import (
	"context"
	"fmt"
	"os"
	"os/signal"
	"strings"
	"syscall"
	"time"

	"medgenet-prototype/config"
	"medgenet-prototype/fesl"
	"medgenet-prototype/locker"
	"medgenet-prototype/mlog"
	"medgenet-prototype/personatoken"
	"medgenet-prototype/storage"
)

func main() {
	cfg := config.Load()
	log, err := mlog.New(cfg.LogPath)
	if err != nil {
		fmt.Fprintf(os.Stderr, "failed to initialize log: %v\n", err)
		os.Exit(1)
	}
	defer log.Close()

	store, err := storage.Open(cfg.DBPath)
	if err != nil {
		log.Write("INIT", "failed to open database: "+err.Error())
		os.Exit(1)
	}
	defer store.Close()

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()

	log.Write("INIT", fmt.Sprintf("MedgeNet Go server starting on %s (FESL %d, HTTP %d)", cfg.BindHost, cfg.FESLPort, cfg.HTTPPort))
	log.Write("INIT", fmt.Sprintf("DB=%s GhostDir=%s LockerURL=%s", cfg.DBPath, cfg.GhostDir, cfg.LockerURL))

	feslServer := fesl.NewServer(cfg, log, store)
	lockerServer := locker.NewServer(cfg, log, store)
	// Persona tokens for other services (e.g. a multiplayer lobby): off unless [persona_token] key_path is set.
	if cfg.PersonaTokenKey != "" {
		startPersonaTokens(cfg, log, feslServer, lockerServer)
	}

	errs := make(chan error, 2)
	go func() { errs <- feslServer.Listen(ctx) }()
	go func() { errs <- lockerServer.Listen(ctx) }()

	err = <-errs
	signalled := ctx.Err() != nil
	stop()
	<-errs
	if err != nil && !signalled {
		log.Write("INIT", "server error: "+err.Error())
		os.Exit(1)
	}
	log.Write("INIT", "Server stopped")
}

// startPersonaTokens turns the persona tokens on, unless the rest of their settings is missing or the key cannot be
// read or created (the server then runs without them and says why).
func startPersonaTokens(cfg config.Config, log *mlog.Logger, feslServer *fesl.Server, lockerServer *locker.Server) {
	if len(cfg.PersonaTokenAudiences) == 0 {
		log.Write("INIT", "Persona tokens off: [persona_token] audiences is empty")
		return
	}
	if cfg.PersonaTokenTTLSec <= 0 {
		log.Write("INIT", "Persona tokens off: [persona_token] ttl must be positive")
		return
	}
	signer, err := personatoken.LoadOrCreateSigner(cfg.PersonaTokenKey, time.Duration(cfg.PersonaTokenTTLSec)*time.Second)
	if err != nil {
		log.Write("INIT", "Persona tokens off: "+err.Error())
		return
	}
	registry := personatoken.NewRegistry()
	feslServer.SetPersonaRegistry(registry)
	lockerServer.SetPersonaTokens(registry, signer, cfg.PersonaTokenAudiences)
	log.Write("INIT", fmt.Sprintf("Persona tokens on for %s: key id %s, public key %s",
		strings.Join(cfg.PersonaTokenAudiences, ", "), signer.KeyID(), signer.PublicKey()))
}
