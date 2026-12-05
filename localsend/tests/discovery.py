"""Check reverse LocalSend discovery on a running PXA over a real IPv4 LAN."""
import argparse
import hashlib
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
from pathlib import Path
import socket
import ssl
import subprocess
import tempfile
import time


def check(board, directory):
    cert, key = directory / "cert.pem", directory / "key.pem"
    subprocess.run(["openssl", "req", "-new", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-subj", "/CN=LocalSend Discovery Test", "-days", "1", "-keyout", key,
                    "-out", cert], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    fingerprint = hashlib.sha256(ssl.PEM_cert_to_DER_cert(cert.read_text())).hexdigest().upper()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sender:
        sender.connect((board, 53317))
        host = sender.getsockname()[0]
        received = []

        class Register(BaseHTTPRequestHandler):
            def do_POST(self):
                assert self.client_address[0] == board
                assert self.path == "/api/localsend/v2/register"
                data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                assert data["protocol"] == "https" and data["port"] == 53317
                assert len(data["fingerprint"]) == 64
                received.append(data["alias"])
                self.send_response(200)
                body = json.dumps(peer).encode()
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        with HTTPServer((host, 0), Register) as server:
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            ctx.load_cert_chain(cert, key)
            server.socket = ctx.wrap_socket(server.socket, server_side=True)
            server.timeout = 0.5
            peer = dict(alias="Discovery Test", version="2.2", fingerprint=fingerprint,
                        protocol="https", port=server.server_port, deviceType="desktop")
            # UDP originates at an ephemeral port. The callback must use the
            # advertised TCP port. A burst must result in one registration.
            sender.send(json.dumps(dict(peer, announce=False)).encode())
            server.handle_request()
            assert not received, "a UDP reply triggered another reply"
            for _ in range(3):
                sender.send(json.dumps(dict(peer, announce=True)).encode())
            until = time.monotonic() + 12
            while not received and time.monotonic() < until:
                server.handle_request()
            assert len(received) == 1, received
            for _ in range(4):
                server.handle_request()
            assert len(received) == 1, received
            print(f"{received[0]} registered once on the advertised HTTPS port")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board", help="reachable IPv4 address of the PXA")
    with tempfile.TemporaryDirectory() as temp:
        check(parser.parse_args().board, Path(temp))
