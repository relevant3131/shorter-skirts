"""Answers like GitHub's releases/latest, for the update check: python3 tests/server.py PORT LOG. The path says what is the newest."""
import http.server, json, sys, time
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        tag = self.path[1:]
        with open(sys.argv[2], "a") as f: f.write(json.dumps([self.path, dict(self.headers)]) + "\n")
        if tag == "slow": time.sleep(30)
        b = b"<html>" if tag == "garbage" else json.dumps({"url": "x", "author": {"login": "a"}, "tag_name": tag, "name": "tag_name v9.9.9", "body": "\"tag_name\": \"v9.9.9\""}).encode()
        self.send_response(404 if tag == "missing" else 200); self.send_header("Content-Length", str(len(b))); self.end_headers()
        try: self.wfile.write(b)
        except OSError: pass  # it gave up waiting
    def log_message(self, *a): pass
http.server.ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
