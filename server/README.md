# goosediary Private Cloud Sync Server

Self-hosted sync server for `goosediary` supporting **PostgreSQL** (recommended for production/private cloud) or **SQLite** (local dev), plus **local disk** or **S3-compatible object storage** (Google Cloud Storage, MinIO, AWS S3) for pictures & videos.

## Quick Start — Private Cloud with Docker + PostgreSQL

```bash
cd server
export POSTGRES_PASSWORD="pick-a-strong-password"
export GOOSEDIARY_TOKEN="pick-a-sync-bearer-token"
docker compose up -d --build
```

Verify it is running:
```bash
curl http://localhost:8080/health
```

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
