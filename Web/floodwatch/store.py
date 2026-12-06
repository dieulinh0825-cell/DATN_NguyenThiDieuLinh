import json
import socket
import time
from email.utils import parsedate_to_datetime
from http.client import RemoteDisconnected, IncompleteRead
from pathlib import Path
from urllib.error import HTTPError, URLError
from uuid import uuid4


class FirebaseStore:
    def __init__(self, database_url, credential_path=None):
        if not database_url or "YOUR_PROJECT" in database_url:
            raise ValueError("Thiếu FIREBASE_DATABASE_URL.")
        self.database_url = database_url.rstrip("/")
        self.root = None
        self.last_server_time_ms = None
        if credential_path and Path(credential_path).exists():
            import firebase_admin
            from firebase_admin import credentials, db

            app = firebase_admin.initialize_app(
                credentials.Certificate(str(credential_path)),
                {"databaseURL": self.database_url, "httpTimeout": 10},
                name=f"floodwatch-{uuid4().hex}",
            )
            self.root = db.reference("/", app=app)

    def read(self):
        if self.root is not None:
            # The Admin SDK already retries transient failures internally.
            return self.root.get()
        import urllib.request
        req = urllib.request.Request(f"{self.database_url}/.json", headers={"Accept": "application/json"})
        for attempt in range(2):
            try:
                with urllib.request.urlopen(req, timeout=10) as resp:
                    headers = getattr(resp, "headers", None)
                    date_header = headers.get("Date") if headers else None
                    if date_header:
                        try:
                            self.last_server_time_ms = int(parsedate_to_datetime(date_header).timestamp() * 1000)
                        except Exception:
                            self.last_server_time_ms = None
                    return json.loads(resp.read().decode("utf-8"))
            except HTTPError as exc:
                exc.close()
                if attempt or exc.code not in (408, 429, 500, 502, 503, 504):
                    raise
            except URLError as exc:
                if attempt or not isinstance(exc.reason, (TimeoutError, ConnectionError, socket.gaierror)):
                    raise
            except (TimeoutError, ConnectionError, RemoteDisconnected, IncompleteRead):
                if attempt:
                    raise
            time.sleep(0.3)

