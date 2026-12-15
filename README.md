# MedgeNet — Mirror's Edge Online Restoration

<img alt="MedgeNetLogoHigh" src="client/MedgeNetLogoHigh.png" />

MedgeNet is a project that restores online features for Mirror's
Edge (2009) on PC. It includes a Go server and a Windows launcher that redirects
the game to a custom server instead of the retired EA services.

This repository contains the release source for:

- `client/` - the Windows launcher and injected client DLL.
- `server/` - the Go server for accounts, leaderboards, and ghosts.

> [!NOTE]
> MedgeNet is not affiliated with or endorsed by Electronic Arts.

[![Ko-fi](https://img.shields.io/badge/support_me_on_ko--fi-F16061?style=for-the-badge&logo=kofi&logoColor=f5f5f5)](https://ko-fi.com/softsoundd)

If you like what I do and would like to support my work, please consider visiting my Ko-fi page.
Donations help cover the costs of running the main MedgeNet server.

## Features

Full 1:1 replication of original online behaviour is implemented:
- Account and persona creation (for each server).
- Time Trial and Speed Run leaderboard support.
- Ghost upload, listing, download, and playback support.

Support for custom maps or additional behaviour is currently out of scope.

## Using MedgeNet

1. Start `MedgeNet Launcher.exe` as Administrator.
2. Select a local or custom server in the launcher. The [release builds](https://github.com/softsoundd/MedgeNet/releases)
in this repo are pre-configured to connect to the "main" MedgeNet server
(associated with the [Medge Discord community](https://discord.gg/3tbaHJg)) which includes
[speedrun.com](https://www.speedrun.com/me) level runs in the in-game leaderboards.
    - Alternatively, start the MedgeNet server if running your own instance.
3. Launch Mirror's Edge.
4. Leave the launcher open while playing so it can patch the game process.

The client log is written beside `MedgeNetClient.dll`.

When the launcher detects the game, it also installs MedgeNet's game UI files into `<path-to-game>\TdGame`.
They remove "EA" wording and unnecessary fields from the online menus, such as the account creation scene.

If you use [Mirror's Edge Tweaks](https://github.com/softsoundd/MirrorsEdgeTweaks), keep its "Skip Online Check" setting disabled, 
otherwise it skips every online login so the game never connects to MedgeNet.

## Build requirements

Client build:

- Windows.
- Visual Studio 2022 with C++ desktop tools.
- Mirror's Edge for PC.

Server build:

- Go 1.25 or newer.
- Administrator/root access if binding HTTP to port `80`.
- Alternatively, Docker or another OCI-compatible runtime for the Linux container image. On
  Windows, use Docker Desktop with Linux containers/WSL 2.

## Project layout

```text
client/
  MedgeNetClient.sln      Visual Studio solution
  MedgeNetClient.ini      Default client/server settings
  dll/                    Injected patch DLL source
  gamefiles/              Game UI files that the launcher embeds and installs
  launcher/               Win32 launcher source

server/
  main.go                 Go server entry point
  server.example.ini      Example server configuration
  config/ fesl/ locker/   Server packages
  mlog/ personatoken/
  storage/
```

## Build the server

From the `server` directory:

```powershell
go run .
```

To build a Windows server binary:

```powershell
.\build_windows.ps1
```

By default the server listens on:

- FESL: `0.0.0.0:18680`
- HTTP/FileLocker: `0.0.0.0:80`

Clients always connect to FESL port 18680, so the server must stay reachable on that port.

Runtime data such as the SQLite database, logs and uploaded ghosts are created in the server's working directory.

## Run the server with Docker

The server can also run as a Linux/OCI container. From the repository root:

```powershell
docker compose up -d --build
```

It builds `server/Dockerfile` and stores runtime data in the `medgenet-data` Docker volume:

- `/data/me_server.db` - SQLite accounts, personas, leaderboards, metadata.
- `/data/me_server.db-shm` and `/data/me_server.db-wal` - SQLite WAL files.
- `/data/ghosts` - uploaded ghost files.
- `/data/session_*.log` - server logs.

By default the container exposes the same public ports as the non-Docker server:

- FESL: host `18680` -> container `18680`
- HTTP/FileLocker: host `80` -> container `8080`

## Persona tokens (optional)

Off by default. When turned on, a separate service that needs to know which persona a player is logged in as
(for example a multiplayer lobby hosted elsewhere) can check a short signed pass instead of sharing this server's
sessions. The game's own requests and everything else behave the same either way.

- After `NuLoginPersona`, a client mod asks `GET /persona/token?lkey=<lkey>&aud=<service>` for a pass. The server
  answers `400` if `aud` is not one of the configured audiences, and `403` if the `lkey` belongs to no active persona
  login.
- A pass is `base64url(JSON).base64url(Ed25519 signature)` holding only `v`, `kid` (key id), `aud`, `pid` (persona
  id), `name` (persona name), `iat` and `exp`. It cannot be used to log in, and is only valid for the service named
  in `aud` until `exp`.
- Services check passes offline (`personatoken.Verify` in Go) against a copy of this server's public key pinned in
  their own config. `GET /persona/pubkey` returns `{"kid": "...", "key": "..."}` as a convenience only, since it is
  served over plain HTTP.
- To rotate the key, start the server with a new key file. Passes name their key with `kid`, so services can pin
  the old and the new key at the same time while clients move over.

| `server.ini` | Environment variable | Default | |
| --- | --- | --- | --- |
| `[persona_token] key_path` | `MEDGENET_PERSONA_TOKEN_KEY` | empty (off) | Ed25519 key file, created on first start |
| `[persona_token] audiences` | `MEDGENET_PERSONA_TOKEN_AUDIENCES` | empty (off) | comma-separated services passes may be issued for |
| `[persona_token] ttl` | `MEDGENET_PERSONA_TOKEN_TTL` | `600` | seconds a pass stays valid |

With Docker, keep the key in the data volume: the image runs as a non-root user and only `/data` is writable. For
example, in `docker-compose.yml`:

```yaml
    environment:
      MEDGENET_PERSONA_TOKEN_KEY: /data/persona_token.key
      MEDGENET_PERSONA_TOKEN_AUDIENCES: lobby.example.org
```

On start the server log shows the key id and public key (`Persona tokens on for ...`), or why the feature stayed
off.

## Build the client

```text
client\MedgeNetClient.sln
```

Build `Release | Win32`. The build creates `client\dist` with:

```text
MedgeNet Launcher.exe
MedgeNetClient.dll
MedgeNetClient.ini
```

Commandline build:

```bat
msbuild client\MedgeNetClient.sln /p:Configuration=Release /p:Platform=Win32
```

## Client config

The launcher and DLL read `MedgeNetClient.ini`:

```ini
[Server]
Host=127.0.0.1
HTTPPort=80
```

Use `127.0.0.1` for a server running on the same PC.
For a public or LAN server, set `Host` to that server's hostname or IP address.
`HTTPPort` must match the server's HTTP/FileLocker port.
The game always connects to FESL port 18680, so the server must accept FESL connections on that port.
