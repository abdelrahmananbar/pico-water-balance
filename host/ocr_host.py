#!/usr/bin/env python3
"""
Reads the clue that the UV LED reveals and sends it to the Pico.

The Pico prints OCR_REQUEST on its USB serial port when the player wins.
This program then takes a frame from the camera, cleans it up, reads it with
Tesseract and answers with TEXT:<clue>, which the Pico shows on its LCD.
Every other line the Pico prints is echoed here as its log.

    python ocr_host.py                   find the Pico, open camera 0
    python ocr_host.py --port COM5       or /dev/ttyACM0
    python ocr_host.py --image clue.jpg  read one picture and exit

In the camera window: Space reads the current frame (and sends the text if
the Pico is connected), P switches to the processed view, Q quits.
"""

import argparse
import os
import queue
import shutil
import sys
import threading
import time
from datetime import datetime

import cv2
import pytesseract
import serial
import serial.tools.list_ports

BAUD = 115200
PICO_USB_VENDOR = 0x2E8A  # Raspberry Pi
TESSERACT_CONFIG = "--oem 3 --psm 6 -c tessedit_char_whitelist=ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/ "
WINDOW = "Station 4 - UV clue reader"
GREEN, YELLOW, ORANGE = (90, 220, 90), (60, 220, 230), (0, 165, 255)


def find_tesseract(path):
    """Uses --tesseract, then tesseract on the PATH, then the usual Windows install folder."""
    candidates = [path, shutil.which("tesseract"), r"C:\Program Files\Tesseract-OCR\tesseract.exe"]
    for candidate in candidates:
        if candidate and os.path.exists(candidate):
            pytesseract.pytesseract.tesseract_cmd = candidate
            return candidate
    sys.exit("Tesseract was not found. Install it, or pass its path with --tesseract.")


def preprocess(frame):
    """Grey scale, more contrast, less noise, then black and white."""
    gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
    contrast = cv2.createCLAHE(clipLimit=2.0, tileGridSize=(8, 8)).apply(gray)
    denoised = cv2.fastNlMeansDenoising(contrast, h=10)
    _, binary = cv2.threshold(denoised, 0, 255, cv2.THRESH_BINARY + cv2.THRESH_OTSU)
    return binary


def read_clue(frame):
    processed = preprocess(frame)
    text = pytesseract.image_to_string(processed, config=TESSERACT_CONFIG)
    return " ".join(text.split()), processed


def save_capture(original, processed, text, folder="captures"):
    os.makedirs(folder, exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    cv2.imwrite(os.path.join(folder, f"original_{stamp}.jpg"), original)
    cv2.imwrite(os.path.join(folder, f"processed_{stamp}.jpg"), processed)
    with open(os.path.join(folder, f"result_{stamp}.txt"), "w", encoding="utf-8") as f:
        f.write(text + "\n")
    print(f"Saved the capture to {folder}/ ({stamp})")


def open_pico(port):
    """Opens the given port, or the first one whose USB vendor is Raspberry Pi."""
    if not port:
        pico_ports = [p.device for p in serial.tools.list_ports.comports() if p.vid == PICO_USB_VENDOR]
        if not pico_ports:
            print("No Pico found. Running without it; Space still reads the camera.")
            return None
        port = pico_ports[0]
    try:
        connection = serial.Serial(port, BAUD, timeout=0.2)
    except serial.SerialException as error:
        sys.exit(f"Can't open {port}: {error}")
    print(f"Connected to the Pico on {port}")
    return connection


class PicoListener(threading.Thread):
    """Reads the Pico's lines in the background and queues each OCR request."""

    def __init__(self, connection):
        super().__init__(daemon=True)
        self.connection = connection
        self.requests = queue.Queue()
        self.running = True

    def run(self):
        while self.running:
            try:
                line = self.connection.readline().decode("utf-8", errors="replace").strip()
            except serial.SerialException as error:
                print(f"Lost the Pico: {error}")
                return
            if line == "OCR_REQUEST":
                self.requests.put(time.time())
            elif line:
                print(f"  pico | {line}")

    def send_clue(self, text):
        self.connection.write(f"TEXT:{text}\n".encode("utf-8"))
        self.connection.flush()
        print(f"Sent to the Pico: {text}")


def draw_overlay(display, connected, last_text, processed_view):
    h, w = display.shape[:2]
    cv2.rectangle(display, (w // 2 - 220, h // 2 - 70), (w // 2 + 220, h // 2 + 70), GREEN, 2)
    panel = display.copy()
    cv2.rectangle(panel, (0, 0), (w, 92), (0, 0, 0), -1)
    cv2.addWeighted(panel, 0.65, display, 0.35, 0, display)
    status = "Pico connected" if connected else "No Pico"
    view = "processed view" if processed_view else "camera view"
    cv2.putText(display, f"{status} | {view} | Space read  P view  Q quit", (12, 30),
                cv2.FONT_HERSHEY_SIMPLEX, 0.6, GREEN if connected else ORANGE, 2)
    cv2.putText(display, f"Last clue: {last_text or '-'}", (12, 70),
                cv2.FONT_HERSHEY_SIMPLEX, 0.8, YELLOW, 2)


def run_camera(camera_index, pico):
    camera = cv2.VideoCapture(camera_index)
    if not camera.isOpened():
        sys.exit(f"Can't open camera {camera_index}.")
    camera.set(cv2.CAP_PROP_FRAME_WIDTH, 1280)
    camera.set(cv2.CAP_PROP_FRAME_HEIGHT, 720)
    camera.set(cv2.CAP_PROP_AUTOFOCUS, 1)

    listener = PicoListener(pico) if pico else None
    if listener:
        listener.start()
    last_text, processed_view = "", False
    try:
        while True:
            ok, frame = camera.read()
            if not ok:
                print("The camera stopped sending frames.")
                break

            # Only this thread touches the camera, so requests are answered here.
            manual = False
            key = cv2.waitKey(1) & 0xFF
            if key == ord("q"):
                break
            if key == ord("p"):
                processed_view = not processed_view
            if key == ord(" "):
                manual = True
            requested = listener is not None and not listener.requests.empty()
            if requested:
                listener.requests.get()
                print("The Pico asked for the clue.")
            if manual or requested:
                text, processed = read_clue(frame)
                if text:
                    print(f"Read: {text}")
                    save_capture(frame, processed, text)
                    last_text = text
                else:
                    print("No text found. Check the light and the camera position.")
                if listener and (requested or text):
                    listener.send_clue(text or "NO TEXT")

            display = cv2.cvtColor(preprocess(frame), cv2.COLOR_GRAY2BGR) if processed_view else frame.copy()
            draw_overlay(display, listener is not None, last_text, processed_view)
            cv2.imshow(WINDOW, display)
    finally:
        if listener:
            listener.running = False
        camera.release()
        cv2.destroyAllWindows()


def main():
    parser = argparse.ArgumentParser(description="Reads the UV clue with a camera and sends it to the Pico.")
    parser.add_argument("--port", help="the Pico's serial port; found automatically if left out")
    parser.add_argument("--camera", type=int, default=0, help="camera index (default 0)")
    parser.add_argument("--tesseract", help="path to the tesseract program")
    parser.add_argument("--image", help="read this picture, print the text and exit")
    args = parser.parse_args()

    find_tesseract(args.tesseract)
    if args.image:
        frame = cv2.imread(args.image)
        if frame is None:
            sys.exit(f"Can't read {args.image}.")
        text, _ = read_clue(frame)
        print(text or "(no text found)")
        return

    pico = open_pico(args.port)
    try:
        run_camera(args.camera, pico)
    except KeyboardInterrupt:
        pass
    finally:
        if pico:
            pico.close()


if __name__ == "__main__":
    main()
