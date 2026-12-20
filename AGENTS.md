# AGENTS.md

Notes for agents working in this repository.

## Goal

Tiny C99 HTTP server for a floppy web app. The server serves files from `data/` and stores blobs under `db/`. Application logic belongs in the browser, not in the server.

## Do not add

- No external libraries: no Lua, no TLS/OpenSSL, no SQLite
- Keep TMR in the server, do not move it to JavaScript
- No automatic floppy writes; save only on user action

## Code

- C99, sources under `src/`
- POSIX and Winsock, no further dependencies
- Database names: 1–7 characters from `a-z`, `0-9`, `_`, `-`
- Config is `server.conf` with `key=value`, no INI sections
- Tokens: `db.<name>.read|write|delete=plain:...` or `sha256:...`
- Do not commit `server.conf` or `db/*.dat`

## Build and run

```bash
make
./build/release/floppy_server
make debug
```

- Release: `build/release/`
- Debug: `build/debug/`
- Default: `127.0.0.1:8080`
- Demo: `data/demo/`, login `admin` / `admin`

## Changes

- Keep the README current when build, API, or config changes
- License is MIT; do not remove `LICENSE`
- Keep the binary small; do not weaken the release flags without a reason
- After server changes, run `make` and check the affected HTTP paths
