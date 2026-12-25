"""Probeserver nur für diesen PC: python server.py <Ordner>, dann http://127.0.0.1:8791
Auch ein echter Server muss diese Kopfzeilen mitschicken, sonst startet Motiz nicht."""
import functools, http.server, sys
class H(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm", ".js": "text/javascript", ".data": "application/octet-stream"}
    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin"); self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Content-Security-Policy", "default-src 'self' blob:; script-src 'self' 'unsafe-eval' blob:; worker-src 'self' blob:; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
        self.send_header("Cache-Control", "no-cache"); super().end_headers()
    def log_message(self, *a): pass
http.server.ThreadingHTTPServer.request_queue_size = 128  # mehrere Browser gleichzeitig
http.server.ThreadingHTTPServer(("127.0.0.1", 8791), functools.partial(H, directory=sys.argv[1])).serve_forever()
