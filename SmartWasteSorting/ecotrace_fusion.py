
import cv2
import time
import json
import csv
import os
import numpy as np
import dashboard

from collections import deque, Counter
from datetime import datetime

from smbus2 import SMBus, i2c_msg
from ai_edge_litert.interpreter import Interpreter


# ==========================================
# CONFIGURATION
# ==========================================

MODEL = "/home/pi/ecotrace/model/ecotrace(1).tflite"
LABELS = "/home/pi/ecotrace/model/classes.json"

I2C_BUS = 1
ARDUINO_ADDRESS = 0x08

THRESHOLD = 0.70
ROI = (160, 20, 480, 340)

FRAME_HISTORY_SIZE = 7
MINIMUM_MATCHES = 5

# Timing settings
CAMERA_INTERVAL = 0.25
SENSOR_INTERVAL = 0.2
DASHBOARD_CAMERA_INTERVAL = 0.5
DASHBOARD_FRAME_INTERVAL = 0.2

HOLD = 0
BIN_1 = 1
BIN_2 = 2
REJECT = 3

LOG_FILE = "/home/pi/ecotrace/fusion_log.csv"


# ==========================================
# LOAD MODEL AND LABELS
# ==========================================

with open(LABELS, "r") as file:
    labels = json.load(file)

interpreter = Interpreter(
    model_path=MODEL,
    num_threads=2
)

interpreter.allocate_tensors()

inp = interpreter.get_input_details()[0]
out = interpreter.get_output_details()[0]

size = (
    int(inp["shape"][2]),
    int(inp["shape"][1])
)

if len(labels) != int(out["shape"][-1]):
    raise ValueError("Model output and label count do not match.")

print("Model loaded.")
print("Classes:", labels)
print("Input size:", size)


# ==========================================
# CONNECT TO ARDUINO
# ==========================================

bus = SMBus(I2C_BUS)


def read_arduino():

    try:
        read_message = i2c_msg.read(ARDUINO_ADDRESS, 9)
        bus.i2c_rdwr(read_message)

        data = list(read_message)

        if len(data) != 9:
            print("Invalid packet length:", len(data))
            return None

        if data[0] != 0xAA:
            print("Invalid packet header:", hex(data[0]))
            return None

        checksum = sum(data[1:8]) & 0xFF

        if checksum != data[8]:
            print("Invalid packet checksum.")
            return None

        metal = data[1]

        weight = (data[2] << 8) | data[3]

        moisture_percent = (data[4] << 8) | data[5]

        status = data[6]
        faults = data[7]

        measuring = bool(status & 0x01)
        sort_request = bool(status & 0x80)

        moisture_percent = max(
            0,
            min(100, moisture_percent)
        )

        return {
            "metal": metal,
            "weight": weight,
            "moisture_raw": moisture_percent,
            "moisture": moisture_percent,
            "measuring": measuring,
            "sort_request": sort_request,
            "hx_fault": bool(faults & 0x01),
            "moisture_fault": bool(faults & 0x02)
        }

    except OSError as error:
        print("I2C reading error:", error)
        return None


# ==========================================
# SEND SORTING COMMAND
# ==========================================

def send_command(action):

    try:
        message = i2c_msg.write(
            ARDUINO_ADDRESS,
            [0xBB, action, action]
        )

        bus.i2c_rdwr(message)

        print("Command sent:", action)
        return True

    except OSError as error:
        print("I2C command error:", error)
        return False


# ==========================================
# CAMERA CLASSIFICATION
# ==========================================

def classify_image(frame):

    x1, y1, x2, y2 = ROI

    tray = frame[y1:y2, x1:x2]

    if tray.size == 0:
        return "uncertain", 0.0, 0.0

    rgb = cv2.cvtColor(
        tray,
        cv2.COLOR_BGR2RGB
    )

    image = cv2.resize(rgb, size)

    image = image.astype(np.float32)
    image = np.expand_dims(image, axis=0)

    start = time.time()

    interpreter.set_tensor(
        inp["index"],
        image
    )

    interpreter.invoke()

    probabilities = interpreter.get_tensor(
        out["index"]
    )[0]

    elapsed = (time.time() - start) * 1000

    best = int(np.argmax(probabilities))
    confidence = float(probabilities[best])

    return labels[best], confidence, elapsed


# ==========================================
# MULTIPLE-FRAME CONFIRMATION
# ==========================================

frame_history = deque(maxlen=FRAME_HISTORY_SIZE)


def confirm_prediction():

    if len(frame_history) < FRAME_HISTORY_SIZE:
        print("Not enough camera frames for confirmation.")
        return "uncertain", 0.0

    confident_frames = [
        (name, confidence)
        for name, confidence in frame_history
        if confidence >= THRESHOLD
    ]

    if len(confident_frames) < MINIMUM_MATCHES:
        print("Not enough confident camera predictions.")
        return "uncertain", 0.0

    counts = Counter(
        name for name, confidence in confident_frames
    )

    prediction, matches = counts.most_common(1)[0]

    print("\nCamera frame results:", dict(counts))

    if matches < MINIMUM_MATCHES:
        print("Camera predictions disagree.")
        return "conflict", 0.0

    matching_confidences = [
        confidence
        for name, confidence in confident_frames
        if name == prediction
    ]

    average_confidence = sum(
        matching_confidences
    ) / len(matching_confidences)

    print("Confirmed prediction:", prediction)
    print("Matching frames:", matches, "/", FRAME_HISTORY_SIZE)

    return prediction, average_confidence


# ==========================================
# SENSOR FUSION
# ==========================================

def sensor_fusion(prediction, confidence, sensors):

    metal = sensors["metal"]
    weight = sensors["weight"]
    moisture = sensors["moisture"]

    print("\n========== SENSOR FUSION ==========")

    print("Camera:", prediction)
    print("Confidence:", round(confidence * 100, 2), "%")
    print("Metal detected:", metal)
    print("Weight:", weight, "g")
    print("Moisture:", moisture, "%")

    if sensors["hx_fault"]:
        print("Decision: HOLD. Load cell fault.")
        return HOLD, "Load cell fault"

    if weight <= 0:
        print("Decision: HOLD. No measurable item weight.")
        return HOLD, "No measurable item weight"

    if sensors["moisture_fault"]:
        print("Warning: Moisture sensor fault. Moisture not trusted.")

    if prediction == "uncertain":
        print("Decision: REJECT. Insufficient camera confirmation.")
        return REJECT, "Insufficient camera confirmation"

    if prediction == "conflict":
        print("Decision: REJECT. Camera predictions disagree.")
        return REJECT, "Camera prediction conflict"

    if prediction == "empty":
        print("Decision: HOLD. No waste detected.")
        return HOLD, "Empty tray"

    if prediction == "metal":

        if metal == 1:
            print("Decision: BIN 1. Metal confirmed.")
            return BIN_1, "Metal confirmed"

        print("Decision: REJECT. Metal not confirmed.")
        return REJECT, "Metal not confirmed"

    if metal == 1:
        print("Decision: REJECT. Metal sensor conflict.")
        return REJECT, "Metal sensor conflict"

    if prediction in ["glass", "paper", "plastic"]:
        print("Decision: BIN 1. Recyclable material.")
        return BIN_1, "Recyclable material"

    if prediction == "organic":
        print("Decision: BIN 2. Organic material.")
        return BIN_2, "Organic material"

    if prediction == "other":
        print("Decision: BIN 3. Rejected material.")
        return REJECT, "Other material"

    print("Decision: REJECT. Unknown material.")
    return REJECT, "Unknown material"


# ==========================================
# SAVE SENSOR AND SORTING DATA
# ==========================================

def save_log(prediction, confidence, sensors, action, reason):

    file_exists = os.path.exists(LOG_FILE)

    try:
        with open(LOG_FILE, "a", newline="") as file:

            writer = csv.writer(file)

            if not file_exists:
                writer.writerow([
                    "Timestamp",
                    "Prediction",
                    "Confidence",
                    "Metal",
                    "Weight_g",
                    "Moisture_percent",
                    "HX711_fault",
                    "Moisture_fault",
                    "Decision",
                    "Reason"
                ])

            writer.writerow([
                datetime.now().isoformat(timespec="seconds"),
                prediction,
                round(confidence, 4),
                sensors["metal"],
                sensors["weight"],
                sensors["moisture"],
                sensors["hx_fault"],
                sensors["moisture_fault"],
                action,
                reason
            ])

        print("Sensor data saved to:", LOG_FILE)

    except OSError as error:
        print("Could not save sensor log:", error)


# ==========================================
# CAMERA SETUP
# ==========================================

cam = cv2.VideoCapture(
    0,
    cv2.CAP_V4L2
)

cam.set(
    cv2.CAP_PROP_FOURCC,
    cv2.VideoWriter_fourcc(*"YUYV")
)

cam.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
cam.set(cv2.CAP_PROP_FRAME_HEIGHT, 360)
cam.set(cv2.CAP_PROP_FPS, 30)
cam.set(cv2.CAP_PROP_BUFFERSIZE, 1)

cam.set(cv2.CAP_PROP_AUTO_EXPOSURE, 3)
cam.set(cv2.CAP_PROP_AUTO_WB, 1)

if not cam.isOpened():
    bus.close()
    raise RuntimeError("Camera could not be opened.")

for _ in range(10):
    cam.read()


# ==========================================
# START DASHBOARD
# ==========================================

dashboard.start(port=5000)

print("Dashboard started at http://localhost:5000")


# ==========================================
# MAIN LOOP
# ==========================================

print("\nECOTRACE SENSOR FUSION STARTED")
print("Press D6 on Arduino to start measurement.")
print("Press D7 to request sorting.")
print("Press q to quit.")

request_handled = False

last_sensor_read = 0
last_inference = 0
last_dashboard_camera = 0
last_dashboard_frame = 0

sensors = None
previous_measuring = False

prediction = "uncertain"
confidence = 0.0
inference_ms = 0.0

try:

    while True:

        ok, frame = cam.read()

        if not ok:
            print("Camera capture failed.")
            break

        current_time = time.time()

        # ==================================
        # CAMERA CLASSIFICATION
        # ==================================

        if current_time - last_inference >= CAMERA_INTERVAL:

            prediction, confidence, inference_ms = (
                classify_image(frame)
            )

            frame_history.append(
                (prediction, confidence)
            )

            last_inference = current_time

        # ==================================
        # DASHBOARD CAMERA INFORMATION
        # ==================================

        if current_time - last_dashboard_camera >= DASHBOARD_CAMERA_INTERVAL:

            dashboard.camera(
                prediction,
                confidence,
                inference_ms,
                len(frame_history),
                FRAME_HISTORY_SIZE
            )

            last_dashboard_camera = current_time

        # ==================================
        # READ ARDUINO SENSORS
        # ==================================

        if current_time - last_sensor_read >= SENSOR_INTERVAL:

            new_sensors = read_arduino()

            last_sensor_read = current_time

            dashboard.sensors(new_sensors)

            if new_sensors is not None:
                sensors = new_sensors

        # ==================================
        # MEASUREMENT AND SORTING
        # ==================================

        if sensors is not None:

            if sensors["measuring"] and not previous_measuring:

                frame_history.clear()
                request_handled = False

                print("\nNew measurement started. Camera history cleared.")

            previous_measuring = sensors["measuring"]

            if not sensors["sort_request"]:
                request_handled = False

            if (
                sensors["sort_request"]
                and not request_handled
            ):

                request_handled = True

                confirmed_prediction, confirmed_confidence = (
                    confirm_prediction()
                )

                action, reason = sensor_fusion(
                    confirmed_prediction,
                    confirmed_confidence,
                    sensors
                )

                sent = send_command(action)

                dashboard.record_decision(
                    confirmed_prediction,
                    confirmed_confidence,
                    sensors,
                    action,
                    reason,
                    sent
                )

                if sent:

                    save_log(
                        confirmed_prediction,
                        confirmed_confidence,
                        sensors,
                        action,
                        reason
                    )

        # ==================================
        # DISPLAY INFORMATION
        # ==================================

        x1, y1, x2, y2 = ROI

        if confidence >= THRESHOLD:
            colour = (0, 255, 0)
        else:
            colour = (0, 165, 255)

        cv2.rectangle(
            frame,
            (x1, y1),
            (x2, y2),
            (0, 255, 0),
            2
        )

        cv2.putText(
            frame,
            f"{prediction} {confidence:.0%}",
            (10, 30),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.7,
            colour,
            2
        )

        cv2.putText(
            frame,
            f"Inference: {inference_ms:.0f} ms",
            (10, 60),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.6,
            (255, 255, 255),
            2
        )

        cv2.putText(
            frame,
            f"Frame confirmation: {len(frame_history)}/{FRAME_HISTORY_SIZE}",
            (10, 85),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.5,
            (255, 255, 255),
            2
        )

        if sensors is not None:

            display_values = [
                f"Metal: {sensors['metal']}",
                f"Weight: {sensors['weight']} g",
                f"Moisture: {sensors['moisture']}%",
                f"Measuring: {sensors['measuring']}",
                f"Sort request: {sensors['sort_request']}"
            ]

            for index, value in enumerate(display_values):

                cv2.putText(
                    frame,
                    value,
                    (10, 115 + index * 25),
                    cv2.FONT_HERSHEY_SIMPLEX,
                    0.5,
                    (255, 255, 255),
                    2
                )

        # ==================================
        # DASHBOARD FRAME STREAMING
        # ==================================

        if current_time - last_dashboard_frame >= DASHBOARD_FRAME_INTERVAL:

            dashboard.frame(frame)

            last_dashboard_frame = current_time

        # ==================================
        # LOCAL CAMERA DISPLAY
        # ==================================

        cv2.imshow("ECOTRACE SENSOR FUSION", frame)

        if cv2.waitKey(1) & 0xFF == ord("q"):
            break

finally:

    cam.release()
    cv2.destroyAllWindows()
    bus.close()

    print("EcoTrace sensor fusion stopped.")
