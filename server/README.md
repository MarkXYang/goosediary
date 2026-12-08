# goosediary Private Cloud Sync Server

Self-hosted sync server for `goosediary` supporting **PostgreSQL** (recommended for production/private cloud) or **SQLite** (local dev), plus **local disk** or **S3-compatible object storage** (Google Cloud Storage, MinIO, AWS S3) for pictures & videos.

## Quick Start — Private Cloud with Docker + PostgreSQL

```bash
cd server
cp .env.example .env
# Edit .env and set strong POSTGRES_PASSWORD and GOOSEDIARY_TOKEN
docker compose up -d --build
```

Verify it is running:
```bash
curl http://localhost:8080/health
```

## Enable Automatic HTTPS (Caddy + Let's Encrypt)

To sync securely from your Android phone over cellular or public Wi-Fi:
1. Point a domain (e.g., `diary.yourdomain.com`) to your server's public IP (ports `80` and `443` open).
2. Set `DOMAIN=diary.yourdomain.com` in `server/.env`.
3. Start with the `https` profile:
   ```bash
   docker compose --profile https up -d --build
   ```
4. Verify HTTPS:
   ```bash
   curl https://diary.yourdomain.com/health
   ```
5. Point Desktop CLI, GTK4 GUI, and Android to `https://diary.yourdomain.com` (combine with **E2EE Passphrase** for zero-knowledge storage!).

## Using Google Cloud Storage (GCS) for Pictures & Videos

Enable S3 Interoperability in Google Cloud Storage to generate HMAC keys, then set:
```bash
export MEDIA_BACKEND=s3
export S3_ENDPOINT=https://storage.googleapis.com
export S3_BUCKET=your-goosediary-bucket
export S3_ACCESS_KEY=your-gcs-hmac-access-key
export S3_SECRET_KEY=your-gcs-hmac-secret-key
export S3_REGION=auto
docker compose up -d --build
```

## Quick Start — Local Dev (No Docker Needed)

```bash
GOOSEDIARY_TOKEN="dev-secret" python3 server/sync_server.py
```

## Configure `goosediary` CLI to Sync

```bash
goosediary sync config --url http://your-server:8080 --token "pick-a-sync-bearer-token"
goosediary sync status
goosediary sync
```
