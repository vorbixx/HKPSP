"""Small client for the local AssetRipper 2 API; exports stay in _private.

Start AssetRipper with --headless --port 58291, then load a private input
folder containing Managed assemblies. Collection indices are session-specific.
"""
import argparse
import html
import http.client
import json
import socket
import re
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class _Connection:
    """Minimal HTTP/1.1 keep-alive GET for the local AssetRipper server.

    2026-12-02: http.client parses every response's headers through the email package; a route room makes
    ~5,500 requests, and on 2 cores the client's own parsing was a large part of the Python side of the route
    step. This reads the status line, the few headers it needs and a Content-Length or chunked body."""

    def __init__(self, port, timeout):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.file = self.sock.makefile("rb")

    def close(self):
        for item in (self.file, self.sock):
            try:
                item.close()
            except OSError:
                pass

    def get(self, path):
        self.sock.sendall(b"GET " + path.encode("ascii") +
                          b" HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: keep-alive\r\n\r\n")
        read = self.file.readline
        line = read(65537)
        if not line:
            raise ConnectionResetError("AssetRipper closed the connection")
        parts = line.split(None, 2)
        if len(parts) < 2 or not parts[0].startswith(b"HTTP/"):
            raise ConnectionError(f"Bad status line {line[:80]!r}")
        status = int(parts[1])
        reason = parts[2].strip().decode("latin-1") if len(parts) > 2 else ""
        close = parts[0] == b"HTTP/1.0"
        length, chunked = None, False
        while True:
            line = read(65537)
            if not line:
                raise ConnectionResetError("Truncated headers")
            if line in (b"\r\n", b"\n"):
                break
            name, _, value = line.partition(b":")
            name, value = name.strip().lower(), value.strip().lower()
            if name == b"content-length":
                length = int(value)
            elif name == b"transfer-encoding":
                chunked = b"chunked" in value
            elif name == b"connection":
                close = value == b"close" or (close and value != b"keep-alive")
        if chunked:
            body = bytearray()
            while True:
                size = int(read(65537).split(b";", 1)[0].strip(), 16)
                if size == 0:
                    while read(65537) not in (b"\r\n", b"\n", b""):
                        pass
                    break
                chunk = self.file.read(size)
                if len(chunk) != size:
                    raise ConnectionResetError("Truncated chunk")
                body += chunk
                read(65537)
            body = bytes(body)
        elif length is not None:
            body = self.file.read(length)
            if len(body) != length:
                raise ConnectionResetError("Truncated body")
        else:
            body, close = self.file.read(), True
        return status, reason, body, close


class Client:
    def __init__(self, port=58291):
        self.port = port
        self.base = f"http://127.0.0.1:{port}"
        self._local = threading.local()

    def _connection(self):
        connection = getattr(self._local, "connection", None)
        if connection is None:
            connection = self._local.connection = _Connection(self.port, 120)
        return connection

    def request(self, endpoint, **query):
        # One kept-alive connection per thread: a new connection per request left thousands of
        # sockets in TIME_WAIT and ran Windows out of ports (WSAENOBUFS 10055) on fast PCs.
        path = endpoint + "?" + urllib.parse.urlencode(query)
        for attempt in range(5):
            connection = None
            try:
                connection = self._connection()
                status, reason, body, close = connection.get(path)
                if close:
                    connection.close()
                    self._local.connection = None
            except (OSError, ValueError):
                if connection is not None:
                    connection.close()
                self._local.connection = None
                if attempt == 4:
                    raise
                time.sleep(0.5 * 2 ** attempt)
                continue
            if status >= 400:
                raise urllib.error.HTTPError(self.base + path, status, reason, None, None)
            return body

    def search(self, query):
        page = self.request("/Search/View", q=query).decode()
        result = []
        for row in re.findall(r'<tr data-class="[\s\S]*?</tr>', page):
            cells = re.findall(r"<td>([\s\S]*?)</td>", row)
            url = html.unescape(re.search(r'href="([^"]+)"', cells[2])[1])
            path = json.loads(urllib.parse.parse_qs(urllib.parse.urlsplit(url).query)["Path"][0])
            result.append(dict(path=path, type=re.sub("<[^>]+>", "", cells[1]),
                               name=html.unescape(re.sub("<[^>]+>", "", cells[2])),
                               collection=html.unescape(re.sub("<[^>]+>", "", cells[3]))))
        return result

    def asset(self, path, format="Json"):
        return self.request("/Assets/" + format, Path=json.dumps(path, separators=(",", ":")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=58291)
    commands = parser.add_subparsers(dest="command", required=True)
    search = commands.add_parser("search")
    search.add_argument("query")
    fetch = commands.add_parser("fetch")
    fetch.add_argument("collection", type=int)
    fetch.add_argument("ids", type=int, nargs="+")
    args = parser.parse_args()
    client = Client(args.port)
    if args.command == "search":
        print(json.dumps(client.search(args.query), indent=2, ensure_ascii=False))
    else:
        output = ROOT / "_private/research/assets"
        output.mkdir(parents=True, exist_ok=True)
        for asset_id in args.ids:
            path = {"C": {"B": {"P": []}, "I": args.collection}, "D": asset_id}
            target = output / f"c{args.collection}-{asset_id}.json"
            target.write_bytes(client.asset(path))
            print(target)


if __name__ == "__main__":
    main()
