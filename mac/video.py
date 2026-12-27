"""Live video from the rover's camera program (protocol.md, "Video").

The network is read on a background thread; the drive window asks for the
newest frame and status whenever it redraws, so a slow network never slows
down driving.
"""
import json
import socket
import struct
import threading
import time

PORT = 3001
RECONNECT_SECONDS = 2

FRAME = 1
STATUS = 2


class MessageReader:
    """Turns a byte stream into (type, payload) messages, across any chunking."""

    def __init__(self):
        self._buffer = b""

    def feed(self, data):
        self._buffer += data
        messages = []
        while len(self._buffer) >= 5:
            kind = self._buffer[0]
            (length,) = struct.unpack(">I", self._buffer[1:5])
            if len(self._buffer) < 5 + length:
                break
            messages.append((kind, self._buffer[5 : 5 + length]))
            self._buffer = self._buffer[5 + length :]
        return messages


def parse_frame(payload):
    """(frame number, sensor time in ns, JPEG bytes)."""
    seq, sensor_ns = struct.unpack(">IQ", payload[:12])
    return seq, sensor_ns, payload[12:]


def parse_status(payload):
    return json.loads(payload)


class VideoLink:
    """Keeps a connection to the camera program, reconnecting when it is lost."""

    def __init__(self, host, port=PORT):
        self._address = (host, port)
        self._lock = threading.Lock()
        self._jpeg = None
        self._status = None
        self._connected = False
        self._socket = None

    def start(self):
        threading.Thread(target=self._run, daemon=True).start()

    def latest(self):
        """(newest JPEG or None, newest status dict or None, connected)."""
        with self._lock:
            return self._jpeg, self._status, self._connected

    def send(self, command):
        """Sends a command byte (b"R", b"S" or b"L"); ignored when not connected."""
        with self._lock:
            sock = self._socket
        if sock is None:
            return
        try:
            sock.sendall(command)
        except OSError:
            pass

    def _run(self):
        while True:
            try:
                sock = socket.create_connection(self._address, timeout=RECONNECT_SECONDS)
            except OSError:
                time.sleep(RECONNECT_SECONDS)
                continue
            sock.settimeout(RECONNECT_SECONDS * 2)  # a status arrives every second
            with self._lock:
                self._socket, self._connected = sock, True
            try:
                self._read(sock)
            except OSError:
                pass
            finally:
                sock.close()
                with self._lock:
                    self._socket, self._connected = None, False
                    self._jpeg = None
            time.sleep(RECONNECT_SECONDS)

    def _read(self, sock):
        reader = MessageReader()
        while True:
            data = sock.recv(1 << 16)
            if not data:
                return
            for kind, payload in reader.feed(data):
                with self._lock:
                    if kind == FRAME:
                        self._jpeg = parse_frame(payload)[2]
                    elif kind == STATUS:
                        self._status = parse_status(payload)
