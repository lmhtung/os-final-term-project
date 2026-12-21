"""Display the single kernel experiment streamed by ESP32-S3 over local USB-UART."""
import argparse
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import socket
import threading
import time
from urllib.parse import parse_qs, urlsplit

import serial
from serial.tools import list_ports
from check_run import EVENTS, check, fields

WEB = Path(__file__).resolve().with_name("camera_web")
RESULTS = WEB.parents[1] / "results"
EXAMPLES = {"M0": "board-01/ext-M0-01.txt", "M5": "board-01/ext-M5-01.txt"}
ASSETS = {
    "/": ("index.html", "text/html; charset=utf-8"),
    "/style.css": ("style.css", "text/css; charset=utf-8"),
    "/app.js": ("app.js", "text/javascript; charset=utf-8"),
}


def examples():
    """Only compare complete board runs of the same extended workload."""
    runs = {}
    for mode, name in EXAMPLES.items():
        lines = (RESULTS / name).read_text(encoding="utf-8").splitlines()
        check(lines, suite="ext", target="board")
        boot = next(fields(line) for line in lines if line.startswith("BOOT,"))
        if boot["mode"] != mode:
            raise ValueError("Wrong mode in example")
        runs[mode] = [line for line in lines if line.partition(",")[0] in EVENTS]
    return runs


def available_ports():
    return [{"device": port.device, "label": port.description}
            for port in sorted(list_ports.comports())
            if not (port.hwid or "").upper().startswith("BTHENUM")]


def stream_run(port, baud, send):
    connection = serial.Serial(port=None, baudrate=baud, timeout=0.25)
    connection.port = port
    connection.dtr = False
    connection.rts = False
    with connection:
        records = []
        connection.reset_input_buffer()
        connection.rts = True
        time.sleep(0.12)
        connection.rts = False
        deadline = time.monotonic() + 12
        started = False
        while time.monotonic() < deadline:
            line = connection.readline(1024).decode("utf-8", "replace").strip()
            if not line:
                continue
            if line.startswith(("Guru Meditation", "assert failed", "abort()", "E (")):
                raise RuntimeError(line)
            if line.startswith(("CAMERA_DEMO_READY", "SUITE_BEGIN")) or "SUITE_BEGIN," in line:
                raise RuntimeError("Hãy nạp firmware Memory Domain từ thư mục build/domain.")
            if line.startswith("BOOT,mode="):
                if started:
                    raise RuntimeError("Bo đã khởi động lại giữa lượt.")
                started = True
                deadline = time.monotonic() + 300
            if not started:
                continue
            kind = line.partition(",")[0]
            if kind not in EVENTS:
                continue
            records.append(line)
            send({"event": kind, "line": line, "values": fields(line)})
            if kind == "END":
                try:
                    check(records, target="board")
                except (ValueError, KeyError) as error:
                    raise RuntimeError(f"Lượt đo chưa hợp lệ ({error}). Mở nhật ký để kiểm tra.") from error
                send({"event": "verified"})
                return
        raise RuntimeError("Hết thời gian chờ. Kiểm tra cổng UART và firmware Memory Domain.")


class DemoServer(ThreadingHTTPServer):
    def __init__(self, address, preferred_port, baud):
        super().__init__(address, DemoHandler)
        self.preferred_port = preferred_port
        self.baud = baud
        self.uart_lock = threading.Lock()


class DemoHandler(BaseHTTPRequestHandler):
    def valid_origin(self):
        port = self.server.server_port
        hosts = {f"127.0.0.1:{port}", f"localhost:{port}"}
        origin = self.headers.get("Origin")
        return (self.headers.get("Host") in hosts and
                (origin is None or origin in {f"http://{host}" for host in hosts}))

    def send_bytes(self, data, content_type):
        self.send_response(HTTPStatus.OK)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if not self.valid_origin():
            self.send_error(HTTPStatus.FORBIDDEN)
            return
        path = urlsplit(self.path).path
        if path in ASSETS:
            name, content_type = ASSETS[path]
            self.send_bytes((WEB / name).read_bytes(), content_type)
        elif path == "/api/examples":
            try:
                data = examples()
            except (OSError, ValueError, KeyError):
                self.send_error(HTTPStatus.SERVICE_UNAVAILABLE, "Missing or invalid board logs")
                return
            self.send_bytes(json.dumps(data).encode("utf-8"), "application/json; charset=utf-8")
        elif path == "/api/ports":
            data = json.dumps({"ports": available_ports(), "preferred": self.server.preferred_port}).encode("utf-8")
            self.send_bytes(data, "application/json; charset=utf-8")
        else:
            self.send_error(HTTPStatus.NOT_FOUND)

    def do_POST(self):
        if not self.valid_origin():
            self.send_error(HTTPStatus.FORBIDDEN)
            return
        url = urlsplit(self.path)
        if url.path != "/api/run":
            self.send_error(HTTPStatus.NOT_FOUND)
            return
        if self.headers.get("X-Heap-Lab") != "run":
            self.send_error(HTTPStatus.FORBIDDEN)
            return
        port = parse_qs(url.query).get("port", [""])[0]
        if port not in {item["device"] for item in available_ports()}:
            self.send_error(HTTPStatus.BAD_REQUEST, "Serial port is not connected")
            return
        if not self.server.uart_lock.acquire(blocking=False):
            self.send_error(HTTPStatus.CONFLICT, "A run is in progress")
            return
        try:
            self.connection.settimeout(15)
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "application/x-ndjson; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            try:
                stream_run(port, self.server.baud, self.send_event)
            except serial.SerialException as error:
                self.send_event({"event": "error", "message": f"Kiểm tra {port} và đóng IDF Monitor. {error}"})
            except RuntimeError as error:
                self.send_event({"event": "error", "message": str(error)})
        except (BrokenPipeError, ConnectionResetError, socket.timeout):
            pass
        finally:
            self.server.uart_lock.release()

    def send_event(self, event):
        self.wfile.write((json.dumps(event, ensure_ascii=False) + "\n").encode("utf-8"))
        self.wfile.flush()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--com", default="COM7", help="preferred UART port")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--http-port", type=int, default=8765)
    parser.add_argument("--open", action="store_true", help="Open the local dashboard in a browser")
    args = parser.parse_args()
    with DemoServer(("127.0.0.1", args.http_port), args.com, args.baud) as server:
        print(f"Heap Lab Kernel · http://127.0.0.1:{server.server_port}", flush=True)
        if args.open:
            import webbrowser
            webbrowser.open(f"http://127.0.0.1:{server.server_port}/")
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
