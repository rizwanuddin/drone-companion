import os
import subprocess
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

W = int(os.environ.get("STREAM_W", 640))
H = int(os.environ.get("STREAM_H", 480))
FPS = int(os.environ.get("STREAM_FPS", 15))
PORT = int(os.environ.get("STREAM_PORT", 8000))
QUALITY = int(os.environ.get("STREAM_QUALITY", 50))
CMD = ["rpicam-vid", "-n", "-t", "0", "--codec", "mjpeg", "--flush", "--hflip", "--vflip", "--quality", str(QUALITY),
       "--width", str(W), "--height", str(H), "--framerate", str(FPS), "-o", "-"]

latest = None
seq = 0
cond = threading.Condition()


def camera_loop():
    global latest, seq
    proc = subprocess.Popen(CMD, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, bufsize=0)
    buf = b""
    while True:
        chunk = proc.stdout.read(65536)
        if not chunk:
            print("rpicam-vid stopped, exiting")
            os._exit(1)
        buf += chunk
        while True:
            start = buf.find(b"\xff\xd8")
            if start < 0:
                buf = b""
                break
            end = buf.find(b"\xff\xd9", start + 2)
            if end < 0:
                buf = buf[start:]
                break
            frame = buf[start:end + 2]
            buf = buf[end + 2:]
            with cond:
                latest = frame
                seq += 1
                cond.notify_all()


PAGE = (b"<html><body style='margin:0;background:#000;height:100vh;display:flex;"
        b"align-items:center;justify-content:center'>"
        b"<img src='/stream' style='max-width:100vw;max-height:100vh;object-fit:contain'>"
        b"</body></html>")


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/":
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(PAGE)
        elif self.path == "/frame.jpg":
            with cond:
                frame = latest
            if frame is None:
                self.send_error(503, "no frame yet")
                return
            self.send_response(200)
            self.send_header("Content-Type", "image/jpeg")
            self.send_header("Content-Length", str(len(frame)))
            self.end_headers()
            self.wfile.write(frame)
        elif self.path == "/stream":
            self.send_response(200)
            self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
            self.end_headers()
            last = 0
            try:
                while True:
                    with cond:
                        ok = cond.wait_for(lambda: seq != last, timeout=5)
                        frame, last = latest, seq
                    if not ok:
                        continue
                    head = b"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n" % len(frame)
                    self.wfile.write(head + frame + b"\r\n")
            except (BrokenPipeError, ConnectionResetError):
                pass
        else:
            self.send_error(404)


if __name__ == "__main__":
    threading.Thread(target=camera_loop, daemon=True).start()
    server = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    server.daemon_threads = True
    server.serve_forever()
