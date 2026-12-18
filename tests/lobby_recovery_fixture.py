"""Disposable WebSocket fault fixture for the actual libcurl lobby client.

No production endpoints. The host/hosted/update/takeover messages and listing
lifetime follow lobby/src/index.js; faults close only the lobby connection.
"""
import base64
import hashlib
import json
import os
import socket
import socketserver
import struct
import subprocess
import sys
import threading
import time


def exact(sock, count):
    result = bytearray()
    while len(result) < count:
        part = sock.recv(count - len(result))
        if not part:
            raise EOFError
        result.extend(part)
    return bytes(result)


def send(sock, obj):
    payload = (json.dumps(obj) if not isinstance(obj, str) else obj).encode()
    header = bytes([0x81, len(payload)]) if len(payload) < 126 else b"\x81\x7e" + struct.pack("!H", len(payload))
    sock.sendall(header + payload)


def receive(sock):
    a, b = exact(sock, 2)
    length = b & 127
    if length == 126:
        length = struct.unpack("!H", exact(sock, 2))[0]
    elif length == 127:
        length = struct.unpack("!Q", exact(sock, 8))[0]
    if length > 1_000_000:
        raise AssertionError("frame too large")
    mask = exact(sock, 4) if b & 128 else None
    payload = exact(sock, length)
    if mask:
        payload = bytes(v ^ mask[i % 4] for i, v in enumerate(payload))
    if a & 15 == 8:
        raise EOFError
    assert a & 15 == 1
    return payload.decode()


class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        fixture = self.server
        sock = self.request
        sock.settimeout(20)
        with fixture.guard:
            fixture.attempts += 1
            attempt = fixture.attempts
            fixture.times.append(time.monotonic())
        try:
            data = bytearray()
            while b"\r\n\r\n" not in data:
                data.extend(exact(sock, 1))
            headers = dict(line.split(":", 1) for line in data.decode().split("\r\n")[1:] if ":" in line)
            key = next(value.strip() for name, value in headers.items() if name.lower() == "sec-websocket-key")
            if attempt == 2 and fixture.mode in ("public", "private"):
                sock.sendall(b"HTTP/1.1 503 Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
                return
            accept = base64.b64encode(hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest())
            sock.sendall(b"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + b"\r\n\r\n")
            hello = json.loads(receive(sock))
            assert hello["t"] == "hello" and hello["build"] == "build-16" and hello["name"] == "Recovery"
            send(sock, {"t": "welcome", "turn": False})
            if fixture.mode == "guest":
                return
            stage = 0
            updates = 0
            state = {}
            while True:
                text = receive(sock)
                if text == "ping":
                    send(sock, "pong")
                    continue
                message = json.loads(text)
                fixture.received.append((attempt, message))
                if message["t"] == "host":
                    assert message["session"] == "1234567890abcdef" and message["port"] == 47000
                    assert message["seats"] == 4 and message["candidates"] == ["127.0.0.1:47000"]
                    assert message["public"] == (fixture.mode != "private")
                    if fixture.mode == "unconfirmed":
                        return
                    if attempt > 1:
                        assert message["takeover"] == "ABCDEF"
                    code = "BCDEFG" if stage else "ABCDEF"
                    state = {}
                    if fixture.mode == "timeout" and attempt == 2:
                        continue  # socket stays up, but hosted never arrives
                    send(sock, {"t": "hosted", "code": code})
                elif message["t"] == "update":
                    state.update(message)
                    updates += 1
                    if attempt == 1:
                        if state.get("watchers") == 1:
                            if fixture.mode == "idle":
                                continue
                            return  # drop the live listing with its socket
                    elif state.get("watchers") == 1:
                        assert state["taken"] == 2 and state["started"] is True
                        assert state["stage"] == 5 and state["area"] == 7 and state["difficulty"] == 3
                        if stage == 0:
                            stage = 1
                        else:
                            assert updates == 2, "obsolete updates replayed after reconnect"
                            fixture.success = True
                            send(sock, {"t": "done"})
                elif message["t"] == "fixture_ack":
                    assert stage == 1
                    send(sock, {"t": "error", "why": "no game offered"})
                elif message["t"] == "unhost":
                    return
        except (EOFError, ConnectionError, socket.timeout):
            pass
        except BaseException as exc:
            fixture.errors.append(repr(exc))


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


def case(exe, mode):
    with Server(("127.0.0.1", 0), Handler) as server:
        server.guard = threading.Lock()
        server.mode = mode
        server.attempts = 0
        server.times = []
        server.errors = []
        server.received = []
        server.success = False
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            result = subprocess.run([exe, f"ws://127.0.0.1:{server.server_address[1]}/v1/lobby", mode],
                                    text=True, capture_output=True, timeout=45)
            assert result.returncode == 0, (mode, result.returncode, result.stdout, result.stderr)
            assert not server.errors, server.errors
            if mode in ("public", "private", "timeout"):
                assert server.success and server.attempts == 3, (mode, server.attempts)
                assert server.times[1] - server.times[0] >= .9
                assert server.times[2] - server.times[1] >= 1.9
            else:
                assert server.attempts == 1, (mode, server.attempts)
            print(f"PASS {mode}: {server.attempts} connections; bounded recovery and teardown", flush=True)
        finally:
            server.shutdown()
            thread.join()
    # server_close releases the listener too; subprocess.run has reaped its child.


if __name__ == "__main__":
    for mode in ("public", "private", "timeout", "cancel", "destroy", "unconfirmed", "guest", "direct"):
        case(sys.argv[1], mode)
