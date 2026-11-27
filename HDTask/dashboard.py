
import os
import time
import json
import sqlite3
import threading
import argparse
from datetime import datetime

import cv2
from flask import Flask, Response, jsonify, send_from_directory

app = Flask(__name__)

HERE = os.path.dirname(os.path.abspath(__file__))
DB_PATH = os.path.join(HERE, "ecotrace_dashboard.db")

PORT = 5000
OFFLINE_AFTER_S = 1.5
LID_OPEN_S = 1.2

CO2E_PER_KG = {
    "recyclable": 0.8,
    "organic": 0.3
}

state_lock = threading.Lock()

state = {
    "sensors": None,
    "last_sensor_update": None,
    "camera": {
        "prediction": "Waiting",
        "confidence": 0,
        "inference_ms": 0,
        "frames": 0,
        "required_frames": 0
    },
    "decision": {
        "prediction": "Waiting",
        "confidence": 0,
        "action": "Waiting",
        "reason": "System starting",
        "sent": False,
        "time": None,
        "lid_until": None
    },
    "frame": None,
    "version": 0
}


def get_connection():
    connection = sqlite3.connect(DB_PATH)
    connection.row_factory = sqlite3.Row
    return connection


def initialise_database():
    connection = get_connection()

    connection.execute("""
        CREATE TABLE IF NOT EXISTS decisions (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            timestamp TEXT,
            prediction TEXT,
            confidence REAL,
            weight REAL,
            moisture REAL,
            metal INTEGER,
            action TEXT,
            reason TEXT,
            command_sent INTEGER,
            co2e REAL
        )
    """)

    connection.commit()
    connection.close()


def update_state():
    with state_lock:
        state["version"] += 1


def sensors(new_sensors):
    with state_lock:
        if new_sensors is not None:
            state["sensors"] = new_sensors
            state["last_sensor_update"] = time.time()

        state["version"] += 1


def camera(prediction, confidence, inference_ms, frames, required_frames):
    with state_lock:
        state["camera"] = {
            "prediction": str(prediction),
            "confidence": float(confidence),
            "inference_ms": float(inference_ms),
            "frames": int(frames),
            "required_frames": int(required_frames)
        }
        state["version"] += 1


def frame(bgr):
    if bgr is None:
        return

    success, encoded = cv2.imencode(
        ".jpg",
        bgr,
        [cv2.IMWRITE_JPEG_QUALITY, 70]
    )

    if not success:
        return

    with state_lock:
        state["frame"] = encoded.tobytes()
        state["version"] += 1


def record_decision(prediction, confidence, sensor_data,
                    action, reason, sent=True):

    action_names = {
        0: "Hold",
        1: "Recyclable",
        2: "Organic",
        3: "Rejected"
    }

    action_name = action_names.get(action, "Unknown")
    timestamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")

    weight = 0
    moisture = 0
    metal = 0

    if sensor_data is not None:
        weight = float(sensor_data.get("weight", 0))
        moisture = float(sensor_data.get("moisture", 0))
        metal = int(bool(sensor_data.get("metal", False)))

    co2e = 0

    if sent and action == 1:
        co2e = weight / 1000 * CO2E_PER_KG["recyclable"]

    elif sent and action == 2:
        co2e = weight / 1000 * CO2E_PER_KG["organic"]

    connection = get_connection()

    connection.execute("""
        INSERT INTO decisions (
            timestamp, prediction, confidence,
            weight, moisture, metal,
            action, reason, command_sent, co2e
        )
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    """, (
        timestamp,
        str(prediction),
        float(confidence),
        weight,
        moisture,
        metal,
        action_name,
        str(reason),
        int(bool(sent)),
        co2e
    ))

    connection.commit()
    connection.close()

    with state_lock:
        state["decision"] = {
            "prediction": str(prediction),
            "confidence": float(confidence),
            "action": action_name,
            "reason": str(reason),
            "sent": bool(sent),
            "time": timestamp,
            "lid_until": time.time() + LID_OPEN_S
            if sent and action in (1, 3) else None
        }

        state["version"] += 1


def get_dashboard_data():
    with state_lock:
        data = {
            "sensors": state["sensors"],
            "camera": state["camera"],
            "decision": state["decision"],
            "version": state["version"],
            "sensor_online": False
        }

        last_update = state["last_sensor_update"]

        if last_update is not None:
            data["sensor_online"] = (
                time.time() - last_update <= OFFLINE_AFTER_S
            )

        return data


@app.route("/")
def index():
    return send_from_directory(HERE, "index.html")


@app.route("/api/data")
def api_data():
    return jsonify(get_dashboard_data())


@app.route("/stream")
def stream():

    def generate():
        previous_version = -1

        while True:
            data = get_dashboard_data()

            if data["version"] != previous_version:
                previous_version = data["version"]

                yield (
                    "data: "
                    + json.dumps(data)
                    + "\n\n"
                )

            time.sleep(0.2)

    return Response(
        generate(),
        mimetype="text/event-stream",
        headers={
            "Cache-Control": "no-cache",
            "X-Accel-Buffering": "no"
        }
    )


@app.route("/frame.jpg")
def camera_frame():
    with state_lock:
        image_data = state["frame"]

    if image_data is None:
        return "No camera frame available", 404

    return Response(
        image_data,
        mimetype="image/jpeg",
        headers={"Cache-Control": "no-cache"}
    )


@app.route("/api/history")
def history():

    connection = get_connection()

    rows = connection.execute("""
        SELECT *
        FROM decisions
        ORDER BY id DESC
        LIMIT 50
    """).fetchall()

    connection.close()

    return jsonify([dict(row) for row in rows])


@app.route("/api/summary")
def summary():

    connection = get_connection()

    result = connection.execute("""
        SELECT
            COUNT(*) AS total,
            SUM(CASE WHEN action = 'Recyclable' THEN 1 ELSE 0 END)
                AS recyclable,
            SUM(CASE WHEN action = 'Organic' THEN 1 ELSE 0 END)
                AS organic,
            SUM(CASE WHEN action = 'Rejected' THEN 1 ELSE 0 END)
                AS rejected,
            SUM(co2e) AS total_co2e
        FROM decisions
        WHERE command_sent = 1
    """).fetchone()

    connection.close()

    return jsonify(dict(result))


def start(port=PORT):
    initialise_database()

    thread = threading.Thread(
        target=lambda: app.run(
            host="0.0.0.0",
            port=port,
            debug=False,
            use_reloader=False,
            threaded=True
        ),
        daemon=True
    )

    thread.start()

    print("ECOTRACE dashboard running on port", port)


if __name__ == "__main__":

    parser = argparse.ArgumentParser()
    parser.add_argument("--demo", action="store_true")
    parser.add_argument("--port", type=int, default=PORT)

    args = parser.parse_args()

    initialise_database()

    if args.demo:
        start_time = time.time()

        def demo():
            examples = [
                ("Plastic bottle", 0.94, 1, "Recyclable"),
                ("Food waste", 0.91, 2, "Organic"),
                ("Unknown item", 0.52, 3, "Rejected")
            ]

            index = 0

            while True:
                prediction, confidence, action, label = examples[index % 3]

                sensors({
                    "metal": False,
                    "weight": 125,
                    "moisture": 35,
                    "moisture_raw": 35,
                    "measuring": False,
                    "sort_request": False,
                    "hx_fault": False,
                    "moisture_fault": False
                })

                camera(prediction, confidence, 45, 5, 7)

                record_decision(
                    prediction,
                    confidence,
                    {
                        "weight": 125,
                        "moisture": 35,
                        "metal": False
                    },
                    action,
                    "Demo decision",
                    True
                )

                index += 1
                time.sleep(5)

        threading.Thread(target=demo, daemon=True).start()

    start(args.port)

    print("Open http://localhost:" + str(args.port))

    while True:
        time.sleep(1)
