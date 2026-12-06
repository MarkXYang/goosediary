#!/usr/bin/env python3
"""
goosediary Private Cloud Sync Server (Phase 2)

Supports:
  - Database backends:
      * PostgreSQL (DATABASE_URL=postgresql://user:pass@host:5432/goosediary)
      * SQLite     (DATABASE_URL=sqlite:///path/to/server.db, default for local dev/tests)
  - Media storage backends (pictures & videos):
      * local  (MEDIA_BACKEND=local, stores content-addressed blobs in MEDIA_DIR)
      * s3     (MEDIA_BACKEND=s3, works with Google Cloud Storage S3 interop, MinIO, AWS S3)

Endpoints:
  GET  /health
  POST /api/v1/sync/push            (JSON: { entries: [...], attachments: [...] })
  GET  /api/v1/sync/pull?since=<ts> (JSON: { server_time, entries: [...], attachments: [...] })
  HEAD /api/v1/media/<sha256>       (200 if exists, 404 if missing)
  PUT  /api/v1/media/<sha256>?ext=  (raw binary upload)
  GET  /api/v1/media/<sha256>       (raw binary download)
"""

import json
import os
import re
import sqlite3
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
EXT_RE = re.compile(r"^[a-z0-9]{1,12}$")


# ---------------------------------------------------------------------------
# Database Abstraction (PostgreSQL or SQLite)
# ---------------------------------------------------------------------------

class SyncDB:
    def __init__(self, database_url: str):
        self.database_url = database_url
        self.is_pg = database_url.startswith("postgres://") or database_url.startswith("postgresql://")
        if self.is_pg:
            try:
                import psycopg  # type: ignore
                self._pg = psycopg
            except ImportError:
                print("ERROR: PostgreSQL URL configured but 'psycopg' is not installed.", file=sys.stderr)
                sys.exit(1)
        else:
            path = database_url.removeprefix("sqlite:///") if database_url.startswith("sqlite:///") else database_url
            Path(path).parent.mkdir(parents=True, exist_ok=True)
            self._sqlite_path = path
        self.init_schema()

    def _connect(self):
        if self.is_pg:
            return self._pg.connect(self.database_url, autocommit=False)
        conn = sqlite3.connect(self._sqlite_path, check_same_thread=False)
        conn.execute("PRAGMA journal_mode=WAL;")
        conn.execute("PRAGMA foreign_keys=ON;")
        return conn

    def _ph(self) -> str:
        return "%s" if self.is_pg else "?"

    def init_schema(self):
        schema_path = Path(__file__).parent / "schema_postgres.sql"
        sql = schema_path.read_text(encoding="utf-8")
        conn = self._connect()
        try:
            cur = conn.cursor()
            if self.is_pg:
                cur.execute(sql)
            else:
                conn.executescript(sql)
            conn.commit()
        finally:
            conn.close()

    def push(self, payload: dict) -> dict:
        entries = payload.get("entries", [])
        attachments = payload.get("attachments", [])
        ph = self._ph()
        applied_entries = 0
        applied_attachments = 0

        conn = self._connect()
        try:
            cur = conn.cursor()
            for e in entries:
                uuid = e["uuid"]
                cur.execute(f"SELECT updated_at FROM entries WHERE uuid = {ph}", (uuid,))
                row = cur.fetchone()
                incoming_upd = int(e.get("updated_at", 0))
                if row is not None and int(row[0]) > incoming_upd:
                    continue  # Server has newer version (last-write-wins)

                tags_json = json.dumps(e.get("tags", []))
                deleted_at = e.get("deleted_at", None)
                if row is None:
                    cur.execute(
                        f"INSERT INTO entries(uuid, title, body, mood, tags_json, created_at, updated_at, deleted_at) "
                        f"VALUES({ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph})",
                        (
                            uuid,
                            e.get("title", ""),
                            e.get("body", ""),
                            e.get("mood", ""),
                            tags_json,
                            int(e.get("created_at", incoming_upd)),
                            incoming_upd,
                            deleted_at,
                        ),
                    )
                else:
                    cur.execute(
                        f"UPDATE entries SET title={ph}, body={ph}, mood={ph}, tags_json={ph}, "
                        f"updated_at={ph}, deleted_at={ph} WHERE uuid={ph}",
                        (
                            e.get("title", ""),
                            e.get("body", ""),
                            e.get("mood", ""),
                            tags_json,
                            incoming_upd,
                            deleted_at,
                            uuid,
                        ),
                    )
                applied_entries += 1

            for a in attachments:
                auuid = a["uuid"]
                cur.execute(f"SELECT updated_at FROM attachments WHERE uuid = {ph}", (auuid,))
                row = cur.fetchone()
                incoming_upd = int(a.get("updated_at", a.get("created_at", 0)))
                if row is not None and int(row[0]) > incoming_upd:
                    continue

                deleted_at = a.get("deleted_at", None)
                if row is None:
                    cur.execute(
                        f"INSERT INTO attachments(uuid, entry_uuid, kind, mime_type, original_name, sha256, "
                        f"storage_rel, size_bytes, cloud_key, created_at, updated_at, deleted_at) "
                        f"VALUES({ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph}, {ph})",
                        (
                            auuid,
                            a["entry_uuid"],
                            a.get("kind", "file"),
                            a.get("mime_type", "application/octet-stream"),
                            a.get("original_name", "file"),
                            a["sha256"],
                            a.get("storage_rel", ""),
                            int(a.get("size_bytes", 0)),
                            a.get("cloud_key", ""),
                            int(a.get("created_at", incoming_upd)),
                            incoming_upd,
                            deleted_at,
                        ),
                    )
                else:
                    cur.execute(
                        f"UPDATE attachments SET cloud_key={ph}, updated_at={ph}, deleted_at={ph} WHERE uuid={ph}",
                        (a.get("cloud_key", ""), incoming_upd, deleted_at, auuid),
                    )
                applied_attachments += 1

            conn.commit()
        finally:
            conn.close()

        return {
            "ok": True,
            "server_time": int(time.time()),
            "applied_entries": applied_entries,
            "applied_attachments": applied_attachments,
        }

    def pull(self, since: int) -> dict:
        ph = self._ph()
        conn = self._connect()
        try:
            cur = conn.cursor()
            cur.execute(
                f"SELECT uuid, title, body, mood, tags_json, created_at, updated_at, deleted_at "
                f"FROM entries WHERE updated_at >= {ph} ORDER BY updated_at ASC",
                (since,),
            )
            entries = []
            for r in cur.fetchall():
                entries.append({
                    "uuid": r[0],
                    "title": r[1],
                    "body": r[2],
                    "mood": r[3],
                    "tags": json.loads(r[4]) if r[4] else [],
                    "created_at": int(r[5]),
                    "updated_at": int(r[6]),
                    "deleted_at": int(r[7]) if r[7] is not None else None,
                })

            cur.execute(
                f"SELECT uuid, entry_uuid, kind, mime_type, original_name, sha256, storage_rel, "
                f"size_bytes, cloud_key, created_at, updated_at, deleted_at "
                f"FROM attachments WHERE updated_at >= {ph} ORDER BY updated_at ASC",
                (since,),
            )
            attachments = []
            for r in cur.fetchall():
                attachments.append({
                    "uuid": r[0],
                    "entry_uuid": r[1],
                    "kind": r[2],
                    "mime_type": r[3],
                    "original_name": r[4],
                    "sha256": r[5],
                    "storage_rel": r[6],
                    "size_bytes": int(r[7]),
                    "cloud_key": r[8],
                    "created_at": int(r[9]),
                    "updated_at": int(r[10]),
                    "deleted_at": int(r[11]) if r[11] is not None else None,
                })
        finally:
            conn.close()

        return {
            "server_time": int(time.time()),
            "entries": entries,
            "attachments": attachments,
        }


# ---------------------------------------------------------------------------
# Media Blob Storage Abstraction (Local disk or S3 / Google Cloud Storage)
# ---------------------------------------------------------------------------

class LocalMediaStore:
    def __init__(self, root_dir: str):
        self.root = Path(root_dir)
        self.root.mkdir(parents=True, exist_ok=True)

    def _find(self, sha256: str) -> Path | None:
        direct = self.root / sha256
        if direct.is_file():
            return direct
        for p in self.root.glob(f"{sha256}.*"):
            if p.is_file():
                return p
        return None

    def exists(self, sha256: str) -> bool:
        return self._find(sha256) is not None

    def put(self, sha256: str, data: bytes, ext: str = "bin") -> str:
        ext = ext if EXT_RE.match(ext) else "bin"
        dst = self.root / f"{sha256}.{ext}"
        if not dst.exists():
            tmp = self.root / f".{sha256}.{os.getpid()}.tmp"
            tmp.write_bytes(data)
            tmp.replace(dst)
        return f"media/{sha256}.{ext}"

    def get(self, sha256: str) -> bytes | None:
        p = self._find(sha256)
        return p.read_bytes() if p else None


class S3MediaStore:
    """S3-compatible object store (works with Google Cloud Storage S3 interop, MinIO, AWS S3)."""

    def __init__(self):
        import boto3  # type: ignore
        self.bucket = os.environ["S3_BUCKET"]
        endpoint = os.environ.get("S3_ENDPOINT") or None
        self.client = boto3.client(
            "s3",
            endpoint_url=endpoint,
            aws_access_key_id=os.environ.get("S3_ACCESS_KEY"),
            aws_secret_access_key=os.environ.get("S3_SECRET_KEY"),
            region_name=os.environ.get("S3_REGION", "auto"),
        )

    def exists(self, sha256: str) -> bool:
        try:
            self.client.head_object(Bucket=self.bucket, Key=f"media/{sha256}")
            return True
        except Exception:
            return False

    def put(self, sha256: str, data: bytes, ext: str = "bin") -> str:
        key = f"media/{sha256}"
        self.client.put_object(Bucket=self.bucket, Key=key, Body=data)
        return key

    def get(self, sha256: str) -> bytes | None:
        try:
            resp = self.client.get_object(Bucket=self.bucket, Key=f"media/{sha256}")
            return resp["Body"].read()
        except Exception:
            return None


# ---------------------------------------------------------------------------
# HTTP Server
# ---------------------------------------------------------------------------

def make_handler(db: SyncDB, media_store, auth_token: str):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            if os.environ.get("GOOSEDIARY_QUIET") != "1":
                super().log_message(fmt, *args)

        def _send_json(self, code: int, obj: dict):
            raw = json.dumps(obj).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def _check_auth(self) -> bool:
            if not auth_token:
                return True
            hdr = self.headers.get("Authorization", "")
            if hdr == f"Bearer {auth_token}":
                return True
            self._send_json(401, {"error": "unauthorized"})
            return False

        def do_GET(self):
            parsed = urlparse(self.path)
            if parsed.path == "/health":
                self._send_json(200, {
                    "status": "ok",
                    "db": "postgresql" if db.is_pg else "sqlite",
                    "server_time": int(time.time()),
                })
                return

            if not self._check_auth():
                return

            if parsed.path == "/api/v1/sync/pull":
                qs = parse_qs(parsed.query)
                since = int(qs.get("since", ["0"])[0])
                self._send_json(200, db.pull(since))
                return

            if parsed.path.startswith("/api/v1/media/"):
                sha = parsed.path.removeprefix("/api/v1/media/").lower()
                if not SHA256_RE.match(sha):
                    self._send_json(400, {"error": "invalid sha256"})
                    return
                data = media_store.get(sha)
                if data is None:
                    self._send_json(404, {"error": "not found"})
                    return
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(data)))
                self.end_headers()
                self.wfile.write(data)
                return

            self._send_json(404, {"error": "not found"})

        def do_HEAD(self):
            parsed = urlparse(self.path)
            if not self._check_auth():
                return
            if parsed.path.startswith("/api/v1/media/"):
                sha = parsed.path.removeprefix("/api/v1/media/").lower()
                if not SHA256_RE.match(sha):
                    self.send_response(400)
                    self.end_headers()
                    return
                self.send_response(200 if media_store.exists(sha) else 404)
                self.end_headers()
                return
            self.send_response(404)
            self.end_headers()

        def do_POST(self):
            parsed = urlparse(self.path)
            if not self._check_auth():
                return
            if parsed.path == "/api/v1/sync/push":
                clen = int(self.headers.get("Content-Length", "0"))
                raw = self.rfile.read(clen) if clen > 0 else b"{}"
                try:
                    payload = json.loads(raw.decode("utf-8"))
                except Exception as exc:
                    self._send_json(400, {"error": f"invalid json: {exc}"})
                    return
                result = db.push(payload)
                self._send_json(200, result)
                return
            self._send_json(404, {"error": "not found"})

        def do_PUT(self):
            parsed = urlparse(self.path)
            if not self._check_auth():
                return
            if parsed.path.startswith("/api/v1/media/"):
                sha = parsed.path.removeprefix("/api/v1/media/").lower()
                if not SHA256_RE.match(sha):
                    self._send_json(400, {"error": "invalid sha256"})
                    return
                qs = parse_qs(parsed.query)
                ext = qs.get("ext", ["bin"])[0].lower()
                clen = int(self.headers.get("Content-Length", "0"))
                data = self.rfile.read(clen) if clen > 0 else b""
                key = media_store.put(sha, data, ext)
                self._send_json(200, {"ok": True, "sha256": sha, "cloud_key": key, "size_bytes": len(data)})
                return
            self._send_json(404, {"error": "not found"})

    return Handler


def main():
    host = os.environ.get("HOST", "0.0.0.0")
    port = int(os.environ.get("PORT", "8080"))
    db_url = os.environ.get("DATABASE_URL", "sqlite:///./server_data/sync.db")
    media_backend = os.environ.get("MEDIA_BACKEND", "local").lower()
    media_dir = os.environ.get("MEDIA_DIR", "./server_data/media")
    auth_token = os.environ.get("GOOSEDIARY_TOKEN", "")

    db = SyncDB(db_url)
    media_store = S3MediaStore() if media_backend == "s3" else LocalMediaStore(media_dir)

    server = ThreadingHTTPServer((host, port), make_handler(db, media_store, auth_token))
    print(f"goosediary sync server listening on http://{host}:{port} (db={'postgresql' if db.is_pg else 'sqlite'}, media={media_backend})", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
