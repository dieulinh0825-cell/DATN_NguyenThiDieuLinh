import os
import time
from pathlib import Path

from dotenv import load_dotenv
from flask import Flask, jsonify, render_template

from .domain import snapshot
from .store import FirebaseStore

WEB_ROOT = Path(__file__).resolve().parents[1]
PROJECT_ROOT = WEB_ROOT.parent


def credential_file(value):
    """Resolve credential paths from the project root, independent of cwd."""
    if not value:
        return None
    path = Path(value).expanduser()
    return path if path.is_absolute() else PROJECT_ROOT / path


def create_app(test_config=None, store=None):
    load_dotenv(WEB_ROOT / ".env")
    app = Flask(
        __name__,
        template_folder=str(WEB_ROOT / "templates"),
        static_folder=str(WEB_ROOT / "static"),
    )
    app.config.from_mapping(
        DEMO_MODE=False,
        MAP_DEFAULT_LAYER=os.getenv("MAP_DEFAULT_LAYER", "google_street"),
        HOST=os.getenv("HOST", "0.0.0.0"),
        PORT=int(os.getenv("PORT", "5000")),
        MAX_CONTENT_LENGTH=4096,
    )
    if test_config:
        app.config.update(test_config)
    if store is None:
        try:
            store = FirebaseStore(
                os.getenv("FIREBASE_DATABASE_URL"),
                credential_file(os.getenv("GOOGLE_APPLICATION_CREDENTIALS")),
            )
        except Exception:
            app.logger.warning("Nguồn dữ liệu chưa được cấu hình. Xem README.md.")
    app.extensions["store"] = store

    @app.after_request
    def headers(response):
        response.headers["Cache-Control"] = "no-store"
        response.headers["X-Content-Type-Options"] = "nosniff"
        response.headers["Referrer-Policy"] = "strict-origin-when-cross-origin"
        return response

    @app.get("/")
    def index():
        return render_template("index.html", client_config={
            "defaultLayer": app.config["MAP_DEFAULT_LAYER"],
            "demo": app.config["DEMO_MODE"],
        })

    @app.get("/api/state")
    def state():
        if store is None:
            return jsonify(error="Chưa cấu hình nguồn dữ liệu. Xem README.md và Web/.env."), 503
        try:
            data = store.read()
        except Exception as exc:
            reason = getattr(exc, "reason", exc)
            status = getattr(exc, "code", None)
            # Log diagnostic types/status only; exception text can contain URLs or tokens.
            app.logger.warning("Source read failed: type=%s reason=%s status=%s",
                               type(exc).__name__, type(reason).__name__, status)
            if isinstance(reason, TimeoutError):
                message = "Nguồn dữ liệu phản hồi quá chậm. Hệ thống sẽ tự kết nối lại."
            elif status in (401, 403):
                message = "Không có quyền đọc Firebase. Kiểm tra khóa truy cập và database rules."
            else:
                message = "Không đọc được nguồn dữ liệu. Hệ thống sẽ tự kết nối lại."
            return jsonify(error=message), 503
        try:
            server_time = getattr(store, "last_server_time_ms", None)
            now_ms = int(server_time) if isinstance(server_time, (int, float)) else int(time.time() * 1000)
            result = snapshot(data, now_ms)
        except (ValueError, TypeError, AttributeError) as exc:
            app.logger.warning("Invalid source data: type=%s", type(exc).__name__)
            return jsonify(error="Dữ liệu trạm không đúng định dạng. Kiểm tra cấu trúc dữ liệu nguồn."), 503
        result["demo"] = app.config["DEMO_MODE"]
        return jsonify(result)

    return app
