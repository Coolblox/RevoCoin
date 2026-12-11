# Deploying the RevoCoin explorer

The explorer is served by the JavaScript node (`src/server.js`). By default it
binds to `127.0.0.1` and allows mining and transaction submission. A public
deployment should run in **read-only** mode behind TLS.

## Read-only mode

```powershell
node src/cli.js start --host 0.0.0.0 --port 8080 --read-only --data data/public.json
```

`--read-only` returns `403` for `POST /mine`, `POST /transactions`, and
`POST /blocks`. All HTML pages and JSON reads continue to work. `/health`
returns a small readiness document for load balancers.

Equivalent environment variables (used by the Docker image):

```text
HOST=0.0.0.0
PORT=8080
REVOCOIN_READ_ONLY=1
REVOCOIN_DATA=/data/revocoin-node.json
```

## What data will the explorer show?

The node starts at genesis if the data file does not exist. For a public demo,
create a small chain file first:

```powershell
node src/cli.js demo --out data/public-demo.json
```

That file contains 102 blocks and one confirmed payment. The demo wallets are
generated in memory and thrown away, so the mined coins are unspendable. This is
a labeled demo chain, not a premine or a token distribution.

To show a real chain you already mined, stop the writable node or copy its data
file, then point the read-only node at the copy:

```powershell
Copy-Item data/revocoin-node.json data/public.json
node src/cli.js start --host 0.0.0.0 --port 8080 --read-only --data data/public.json
```

## Docker

```powershell
docker build -t revocoin-explorer .
docker run --rm -p 8080:8080 -v revocoin-data:/data revocoin-explorer
```

Then open `http://127.0.0.1:8080/`.

The image defaults to read-only mode, binds `0.0.0.0`, and stores chain data in
the `/data` volume. A volume without a chain file starts at genesis.

## Render

The repository includes `render.yaml`:

1. Push the repository to GitHub.
2. In Render, choose **New → Blueprint** and select the repository.
3. Render builds the `Dockerfile` and sets `REVOCOIN_READ_ONLY=1`.
4. Open the generated `https://<name>.onrender.com` URL.

Render's free plan has no persistent disk, so the chain resets on deploy or
restart. That is acceptable for a demo explorer but not for a persistent public
node. Add a paid disk and set `REVOCOIN_DATA` to a path on that disk when you
need persistence.

## Any Docker host or VPS

The container is self-contained. Put a TLS reverse proxy in front of it. A
minimal Caddy configuration:

```text
explorer.example.com {
    reverse_proxy 127.0.0.1:8080
}
```

Caddy obtains and renews the certificate automatically. Do not expose the Node
process directly to the internet without TLS and rate limiting.

## Cloudflare Tunnel from your own machine

If the chain lives on your PC and you want a temporary public URL without
opening a port:

```powershell
# Read-only copy, separate from the writable node.
Copy-Item data/revocoin-node.json data/public.json
node src/cli.js start --port 28446 --read-only --data data/public.json

# In another terminal, with cloudflared installed:
cloudflared tunnel --url http://127.0.0.1:28446
```

Cloudflare prints a `https://<random>.trycloudflare.com` URL. The URL changes
each run and the PC must stay awake. Use a named tunnel and your own domain for
a stable address.

Do **not** tunnel the writable node: its `POST /mine`, `/transactions`, and
`/blocks` endpoints are unauthenticated.

## Security checklist

- [ ] `REVOCOIN_READ_ONLY=1` is set.
- [ ] TLS terminates at a reverse proxy.
- [ ] The writable node is not publicly reachable.
- [ ] Wallet files and private keys are never copied into the image or repo.
- [ ] The data file is a copy or a demo file, not your only wallet backup.
- [ ] The deployment states that RVC has no monetary value.
- [ ] `/health` is used for readiness checks.
