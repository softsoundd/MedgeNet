package main

import (
	"context"
	"fmt"
	"os"
	"os/signal"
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
	// persona tokens for other servers (a multiplayer lobby): off with an empty key path, or if the key cannot be read
	if cfg.PersonaTokenKey != "" {
		signer, err := personatoken.LoadOrCreateSigner(cfg.PersonaTokenKey, time.Duration(cfg.PersonaTokenTTLSec)*time.Second)
		if err != nil {
			log.Write("INIT", "persona tokens off: "+err.Error())
		} else {
			registry := personatoken.NewRegistry()
			feslServer.SetPersonaRegistry(registry)
			lockerServer.SetPersonaTokens(registry, signer)
			log.Write("INIT", "Persona tokens on, public key "+signer.PublicKey())
		}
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
