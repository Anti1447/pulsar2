#!/usr/bin/env python3
"""MatchLikeState sign-off review server (tools/matchlike_review/README.md).

Serves the review page, the recorded state set, and the RocketSimVisWeb 3D viewer from ONE origin, so the page can drive the
viewer's camera (POV) directly. Saves the sign-off table to tools/matchlike_review/signoff.json and docs/MATCHLIKE_SIGNOFF.md.
Local only by default (127.0.0.1). No GPU, no trainer, no checkpoint.
"""
import argparse
import datetime
import http.server
import json
import os
import socketserver
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
VIS = os.path.join(REPO, "tools", "viz", "RocketSimVisWeb")
DATA = os.path.join(HERE, "out", "review_data.json")
SIGNOFF = os.path.join(HERE, "signoff.json")
SIGNOFF_MD = os.path.join(REPO, "docs", "MATCHLIKE_SIGNOFF.md")

ROUTES = {  # url prefix -> directory (static, read-only)
    "/vis/": os.path.join(VIS, "visualizer"),
    "/data/": os.path.join(VIS, "data"),
}


def write_markdown(doc):
    rows = doc.get("rows", {})
    states = doc.get("states", [])
    lines = [
        "# MatchLikeState sign-off",
        "",
        f"Saved {doc.get('saved', '')} from the review page (`tools/matchlike_review`). Design: `docs/SMART_RANDOM_STATE.md`.",
        "",
    ]
    counts = {}
    for s in states:
        v = rows.get(s["id"], {}).get("verdict", "") or "(not reviewed)"
        counts[v] = counts.get(v, 0) + 1
    lines.append("Totals: " + ", ".join(f"{k} {v}" for k, v in sorted(counts.items())))
    lines.append("")
    done = sum(1 for s in states if rows.get(s["id"], {}).get("done"))
    lines.append(f"Done: {done}/{len(states)}")
    lines.append("")
    lines.append("| State | Mode | Family | Description | POVs watched | Verdict | Comments | Done |")
    lines.append("|---|---|---|---|---|---|---|---|")
    for s in states:
        r = rows.get(s["id"], {})
        povs = ", ".join(str(p) for p in sorted(r.get("povsSeen", [])))
        com = (r.get("comment", "") or "").replace("|", "/").replace("\n", " ")
        lines.append(f"| {s['id']} | {s['mode']}v{s['mode']} | {s['family']} | {s['description']} | {povs} | {r.get('verdict', '')} | {com} | {'yes' if r.get('done') else ''} |")
    with open(SIGNOFF_MD, "w") as f:
        f.write("\n".join(lines) + "\n")


class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass

    def send_file(self, path, ctype=None):
        if not os.path.isfile(path):
            self.send_error(404)
            return
        with open(path, "rb") as f:
            body = f.read()
        self.send_response(200)
        self.send_header("Content-Type", ctype or self.guess_type(path))
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        p = self.path.split("?", 1)[0]
        if p in ("/", "/index.html"):
            return self.send_file(os.path.join(HERE, "review.html"), "text/html; charset=utf-8")
        if p == "/review_data.json":
            return self.send_file(DATA, "application/json")
        if p == "/signoff":
            if not os.path.isfile(SIGNOFF):
                body = b"{}"
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                return self.wfile.write(body)
            return self.send_file(SIGNOFF, "application/json")
        for prefix, root in ROUTES.items():
            if p.startswith(prefix):
                rel = os.path.normpath(p[len(prefix):]).lstrip("/")
                full = os.path.abspath(os.path.join(root, rel))
                if not full.startswith(os.path.abspath(root) + os.sep):
                    return self.send_error(403)
                return self.send_file(full)
        self.send_error(404)

    def do_POST(self):
        if self.path.split("?", 1)[0] != "/signoff":
            return self.send_error(404)
        n = int(self.headers.get("Content-Length", "0"))
        if n <= 0 or n > 5_000_000:
            return self.send_error(400)
        try:
            doc = json.loads(self.rfile.read(n))
            assert isinstance(doc, dict) and isinstance(doc.get("rows", {}), dict)
        except Exception:
            return self.send_error(400)
        doc["saved"] = datetime.datetime.now().isoformat(timespec="seconds")
        tmp = SIGNOFF + ".tmp"
        with open(tmp, "w") as f:
            json.dump(doc, f, indent=1)
        os.replace(tmp, SIGNOFF)
        write_markdown(doc)
        body = json.dumps({"ok": True, "saved": doc["saved"]}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", type=int, default=8770)
    ap.add_argument("--bind", default="127.0.0.1")
    a = ap.parse_args()
    if not os.path.isfile(DATA):
        sys.exit(f"missing {DATA}: build and run gen_review first (see README.md)")
    socketserver.ThreadingTCPServer.allow_reuse_address = True
    with socketserver.ThreadingTCPServer((a.bind, a.port), Handler) as httpd:
        print(f"MatchLike review: http://{a.bind}:{a.port}/")
        httpd.serve_forever()


if __name__ == "__main__":
    main()
