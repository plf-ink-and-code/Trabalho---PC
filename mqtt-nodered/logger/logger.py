import os
import sqlite3
import time

import paho.mqtt.client as mqtt

TOPICS = ["end_device/#", "lora/#", "esp32/#"]

SCHEMA = """
CREATE TABLE IF NOT EXISTS samples (
  ts_ms INTEGER NOT NULL,
  topic TEXT NOT NULL,
  value REAL,
  raw   TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_samples_topic_ts ON samples(topic, ts_ms);
"""

def open_db(path):
    db = sqlite3.connect(path, check_same_thread=False)
    db.execute("PRAGMA journal_mode=WAL")
    db.executescript(SCHEMA)

    if "ts_ns" not in [r[1] for r in db.execute("PRAGMA table_info(samples)")]:
        db.execute("ALTER TABLE samples ADD COLUMN ts_ns INTEGER")
        db.commit()
    return db

def to_number(raw):
    try:
        return float(raw)
    except ValueError:
        return None

def store(db, topic, payload, ts_ms=None):
    raw = payload.decode("utf-8", errors="replace")
    if ts_ms is None:
        ts_ns = time.time_ns()
        ts_ms = ts_ns // 1_000_000
    else:
        ts_ns = ts_ms * 1_000_000
    db.execute(
        "INSERT INTO samples(ts_ms, ts_ns, topic, value, raw) VALUES (?,?,?,?,?)",
        (ts_ms, ts_ns, topic, to_number(raw), raw),
    )
    db.commit()

def build_client(db, user, password):

    def on_connect(client, userdata, flags, reason_code, properties):
        print(f"[logger] conectado ({reason_code}); assinando {TOPICS}", flush=True)
        for t in TOPICS:
            client.subscribe(t)

    def on_message(client, userdata, msg):
        if msg.retain:
            return
        store(db, msg.topic, msg.payload)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    client.username_pw_set(user, password)
    client.on_connect = on_connect
    client.on_message = on_message
    client.reconnect_delay_set(min_delay=1, max_delay=30)
    return client

def main():
    db = open_db(os.environ.get("DB_PATH", "/data/lora.db"))
    client = build_client(db, os.environ["MQTT_USER"], os.environ["MQTT_PASS"])
    client.connect(os.environ.get("MQTT_HOST", "mosquitto"), int(os.environ.get("MQTT_PORT", "1883")), 60)
    client.loop_forever()

if __name__ == "__main__":
    main()
