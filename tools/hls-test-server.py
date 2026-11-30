import os, sys
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "hls")
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8080
os.makedirs(ROOT, exist_ok=True)

class H(SimpleHTTPRequestHandler):
    # Keep-alive: OBS's HLS muxer reuses one connection for all its PUTs. With
    # HTTP/1.0 the server closes it after each request and updates get lost.
    protocol_version = "HTTP/1.1"
    def __init__(self, *a, **k):
        super().__init__(*a, directory=ROOT, **k)
    def _path(self):
        p = os.path.abspath(os.path.join(ROOT, self.path.split("?")[0].lstrip("/")))
        return p if p.startswith(ROOT) else None
    def do_PUT(self):
        p = self._path()
        if not p: return self.send_error(403)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        if self.headers.get("Transfer-Encoding", "").lower() == "chunked":
            data = b""
            while True:
                n = int(self.rfile.readline().strip() or b"0", 16)
                if n == 0:
                    self.rfile.readline(); break
                data += self.rfile.read(n); self.rfile.readline()
        else:
            data = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        with open(p, "wb") as f: f.write(data)
        self.send_response(201); self.send_header("Content-Length", "0"); self.end_headers()
    do_POST = do_PUT
    def do_DELETE(self):
        p = self._path()
        if p and os.path.isfile(p): os.remove(p)
        self.send_response(200); self.send_header("Content-Length", "0"); self.end_headers()
    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

class S(ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        # Players routinely drop connections (seek, stop, 404 retry); not an error.
        if isinstance(sys.exc_info()[1], (ConnectionError, TimeoutError)):
            return
        super().handle_error(request, client_address)

print(f"Serving {ROOT} on 0.0.0.0:{PORT}")
S(("0.0.0.0", PORT), H).serve_forever()
