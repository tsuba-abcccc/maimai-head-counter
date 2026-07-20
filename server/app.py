import os
import sqlite3
import time
from datetime import datetime, timezone
from pathlib import Path

from flask import Flask, jsonify, request


BASE_DIR = Path(__file__).resolve().parent
DATABASE_PATH = Path(
    os.getenv("COUNTER_DB_PATH", str(BASE_DIR / "data" / "counter.db"))
)
MAX_PER_MACHINE = int(os.getenv("MAX_PER_MACHINE", "20"))
ONLINE_TIMEOUT_SECONDS = int(os.getenv("ONLINE_TIMEOUT_SECONDS", "30"))
CORS_ORIGIN = os.getenv("CORS_ORIGIN", "*")

app = Flask(__name__)


def utc_text(timestamp: int | None) -> str | None:
    if timestamp is None:
        return None
    return datetime.fromtimestamp(timestamp, timezone.utc).isoformat()


def open_database() -> sqlite3.Connection:
    connection = sqlite3.connect(DATABASE_PATH, timeout=10)
    connection.row_factory = sqlite3.Row
    connection.execute("PRAGMA foreign_keys = ON")
    return connection


def initialize_database() -> None:
    DATABASE_PATH.parent.mkdir(parents=True, exist_ok=True)

    with open_database() as connection:
        connection.execute("PRAGMA journal_mode = WAL")
        connection.execute(
            """
            CREATE TABLE IF NOT EXISTS counter (
                id INTEGER PRIMARY KEY CHECK (id = 1),
                left_count INTEGER NOT NULL DEFAULT 0,
                right_count INTEGER NOT NULL DEFAULT 0,
                updated_at INTEGER NOT NULL
            )
            """
        )
        connection.execute(
            """
            CREATE TABLE IF NOT EXISTS devices (
                device_id TEXT PRIMARY KEY,
                last_seen INTEGER NOT NULL
            )
            """
        )
        connection.execute(
            """
            INSERT OR IGNORE INTO counter
                (id, left_count, right_count, updated_at)
            VALUES
                (1, 0, 0, ?)
            """,
            (int(time.time()),),
        )


def touch_device(
    connection: sqlite3.Connection,
    timestamp: int,
) -> None:
    device_id = request.headers.get("X-Device-ID", "").strip()
    if not device_id:
        return

    device_id = device_id[:128]
    connection.execute(
        """
        INSERT INTO devices (device_id, last_seen)
        VALUES (?, ?)
        ON CONFLICT(device_id) DO UPDATE SET last_seen = excluded.last_seen
        """,
        (device_id, timestamp),
    )


def counter_response(connection: sqlite3.Connection) -> dict:
    now = int(time.time())
    counter = connection.execute(
        """
        SELECT left_count, right_count, updated_at
        FROM counter
        WHERE id = 1
        """
    ).fetchone()
    device = connection.execute(
        """
        SELECT device_id, last_seen
        FROM devices
        ORDER BY last_seen DESC
        LIMIT 1
        """
    ).fetchone()

    last_seen = device["last_seen"] if device else None
    return {
        "left": counter["left_count"],
        "right": counter["right_count"],
        "updatedAt": utc_text(counter["updated_at"]),
        "deviceOnline": (
            last_seen is not None
            and now - last_seen <= ONLINE_TIMEOUT_SECONDS
        ),
        "lastDeviceSeen": utc_text(last_seen),
        "deviceId": device["device_id"] if device else None,
    }


def read_count(payload: dict, key: str) -> int:
    value = payload.get(key)
    if type(value) is not int:
        raise ValueError(f"{key} must be an integer")
    if not 0 <= value <= MAX_PER_MACHINE:
        raise ValueError(
            f"{key} must be between 0 and {MAX_PER_MACHINE}"
        )
    return value


@app.after_request
def add_cors_headers(response):
    response.headers["Access-Control-Allow-Origin"] = CORS_ORIGIN
    response.headers["Access-Control-Allow-Methods"] = "GET, POST, OPTIONS"
    response.headers["Access-Control-Allow-Headers"] = (
        "Content-Type, X-Device-ID"
    )
    response.headers["Cache-Control"] = "no-store"
    return response


@app.route("/", methods=["GET"])
def index():
    return jsonify(
        {
            "service": "M5 Counter API",
            "status": "ok",
            "counterEndpoint": "/api/counter",
            "healthEndpoint": "/healthz",
        }
    )


@app.route("/healthz", methods=["GET"])
def health():
    with open_database() as connection:
        connection.execute("SELECT 1").fetchone()
    return jsonify({"status": "ok"})


@app.route("/api/counter", methods=["GET", "POST", "OPTIONS"])
def counter():
    if request.method == "OPTIONS":
        return "", 204

    now = int(time.time())

    with open_database() as connection:
        if request.method == "POST":
            payload = request.get_json(silent=True)
            if not isinstance(payload, dict):
                return jsonify({"error": "JSON object required"}), 400

            try:
                left = read_count(payload, "left")
                right = read_count(payload, "right")
            except ValueError as error:
                return jsonify({"error": str(error)}), 400

            connection.execute("BEGIN IMMEDIATE")
            connection.execute(
                """
                UPDATE counter
                SET left_count = ?, right_count = ?, updated_at = ?
                WHERE id = 1
                """,
                (left, right, now),
            )

        touch_device(connection, now)
        connection.commit()
        return jsonify(counter_response(connection))


initialize_database()


if __name__ == "__main__":
    host = os.getenv("HOST", "0.0.0.0")
    port = int(os.getenv("PORT", "8080"))
    app.run(host=host, port=port, debug=False)
