"""Exercise the packaged receiver on an isolated simulator with a selected test folder.

Example: python tests/receiver.py 10.66.0.1 /tmp/simulator.sock /path/to/test/media
The test taps the simulator's accept/reject buttons and checks the actual saved files.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import http.client
import json
from pathlib import Path
import secrets
import socket
import ssl
import time
from urllib.parse import urlencode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host")
    parser.add_argument("control_socket", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()

    def control(command):
        with socket.socket(socket.AF_UNIX) as s:
            s.settimeout(3)
            s.connect(str(args.control_socket))
            s.sendall((command + "\n").encode())
            with s.makefile("rb") as f:
                header = f.readline()
                if header.startswith(b"JSON "):
                    return json.loads(f.read(int(header.split()[1])))
                assert header == b"OK\n", header

    def read_saved(name):
        path = args.destination / name
        return path.read_bytes() if path.exists() else None

    exercise(args.host, control, read_saved)


def exercise(host, control, read_saved):
    run = secrets.token_hex(8)
    # Self-signed test device, on an isolated LAN. Pin its leaf after first contact.
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    tls.check_hostname = False
    tls.verify_mode = ssl.CERT_NONE
    fingerprint = None

    def call(path, body=b"", *, method="POST", chunked=False):
        nonlocal fingerprint
        client = http.client.HTTPSConnection(host, 53317, context=tls, timeout=10)
        try:
            client.connect()
            digest = hashlib.sha256(client.sock.getpeercert(binary_form=True)).hexdigest().upper()
            if fingerprint is None:
                fingerprint = digest
            assert digest == fingerprint
            client.request(method, "/api/localsend/v2/" + path, body, encode_chunked=chunked)
            reply = client.getresponse()
            return reply.status, reply.read()
        finally:
            client.close()

    def tap(label):
        deadline = time.monotonic() + 6
        tapped = False
        while time.monotonic() < deadline:
            nodes = [n for n in control("UI INSPECT")["nodes"] if n["visible"] and n["clip"]["height"] > 0]
            matches = [n["clip"] for n in nodes if n["text"] == label]
            if label == "接收" and not any(n["text"] == "拒绝" for n in nodes):
                matches.clear()  # The home screen also has a heading named 接收.
            if matches:
                box = max(matches, key=lambda r: r["y"])
                control(f"TAP {box['x'] + box['width']//2} {box['y'] + box['height']//2}")
                tapped = True
                time.sleep(.25)
            elif tapped:
                return
            else:
                time.sleep(.05)
        raise AssertionError(f"Button did not respond: {label}")

    def wait_labels(*expected):
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            texts = {n["text"] for n in control("UI INSPECT")["nodes"]
                     if n["visible"] and n["clip"]["height"] > 0}
            if set(expected) <= texts:
                return
            time.sleep(0.1)
        raise AssertionError((expected, texts))

    status, raw = call("info", method="GET")
    assert status == 200 and json.loads(raw)["fingerprint"] == fingerprint
    info = dict(alias="Protocol test", version="2.2", fingerprint=run, protocol="http", port=53318)
    data = {f"{run}-空.txt": b"", f"{run}-二进制.bin": bytes(range(256)) * 413}
    files = {str(i): dict(id=str(i), fileName=name, fileType="application/octet-stream", size=len(content),
                          sha256=hashlib.sha256(content).hexdigest())
             for i, (name, content) in enumerate(data.items())}
    offer = json.dumps(dict(info=info, files=files)).encode()

    def prepare(pool, accept=True):
        pending = pool.submit(call, "prepare-upload", offer)
        tap("接收" if accept else "拒绝")
        status, body = pending.result()
        assert status == (200 if accept else 403), (status, body)
        return json.loads(body) if accept else None

    def upload_path(job, index, token=None):
        key = str(index)
        return "upload?" + urlencode(dict(sessionId=job["sessionId"], fileId=key,
                                          token=token or job["files"][key]))

    with ThreadPoolExecutor(3) as pool:
        prepare(pool, False)
        job = prepare(pool)
        assert call("prepare-upload", offer)[0] == 409
        assert call(upload_path(job, 0, "wrong"), b"")[0] == 403
        assert call("cancel?" + urlencode(dict(sessionId=job["sessionId"])))[0] == 200
        assert call(upload_path(job, 0), b"")[0] == 403

        blob = list(data.values())[1]
        job = prepare(pool)

        def cancelled_parts():
            yield blob[:len(blob) // 4]
            wait_labels("25%")
            tap("取消传输")
            wait_labels("已取消接收")

        assert call(upload_path(job, 1), cancelled_parts(), chunked=True)[0] == 403
        assert read_saved(files["1"]["fileName"]) is None
        job = prepare(pool)
        assert call(upload_path(job, 1), bytes(len(blob)))[0] == 422
        wait_labels("0%", "已保存 0 / 2 个文件")
        assert read_saved(files["1"]["fileName"]) is None
        empty = pool.submit(call, upload_path(job, 0))
        def parts():
            half = len(blob) // 2
            yield blob[:half]
            wait_labels("50%", "51 KiB / 103 KiB", "已保存 1 / 2 个文件")
            yield blob[half:]

        assert call(upload_path(job, 1), parts(), chunked=True)[0] == 200
        assert empty.result()[0] == 200
        wait_labels("已接收 2 个文件")
        for name, content in data.items():
            assert read_saved(name) == content

        job = prepare(pool)
        assert call(upload_path(job, 0), b"")[0] == 409
        assert call("cancel?" + urlencode(dict(sessionId=job["sessionId"])))[0] == 200
    print("PASS: TLS identity, consent, busy, cancel, tokens, checksum/retry, concurrent files, live receive progress, chunked body, no overwrite")


if __name__ == "__main__":
    main()
