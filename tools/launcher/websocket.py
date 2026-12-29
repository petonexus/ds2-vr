"""A WebSocket client (RFC 6455) with only what OBS asks of it: text messages to one server on this PC."""
import base64
import hashlib
import os
import socket
import struct

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
LARGEST = 1 << 20  # what a reply may weigh; OBS answers in a few hundred bytes
TEXT, CONTINUE, CLOSE, PING, PONG = 0x1, 0x0, 0x8, 0x9, 0xA


class Broken(OSError):
    """The server did not speak WebSocket, or it closed the connection. An OSError, like a refused or a slow one."""


class Connection:
    def __init__(self, sock):
        self.sock, self.reader = sock, sock.makefile("rb")

    def frame(self, opcode, payload):
        """One whole frame to the server. A client must mask what it sends."""
        size = len(payload)
        length = bytes([0x80 | size]) if size < 126 else b"\xfe" + struct.pack("!H", size) if size < 65536 else b"\xff" + struct.pack("!Q", size)
        key = os.urandom(4)
        masked = bytes(byte ^ key[at % 4] for at, byte in enumerate(payload))
        self.sock.sendall(bytes([0x80 | opcode]) + length + key + masked)

    def send(self, text):
        self.frame(TEXT, text.encode("utf-8"))

    def read(self, count):
        data = self.reader.read(count)
        if len(data) < count:
            raise Broken("the server closed the connection")
        return data

    def next(self):
        """(last piece of a message, opcode, payload) of the next frame."""
        head = self.read(2)
        size = head[1] & 0x7F
        if size == 126:
            size = struct.unpack("!H", self.read(2))[0]
        elif size == 127:
            size = struct.unpack("!Q", self.read(8))[0]
        if size > LARGEST:
            raise Broken("a message too large for OBS to have sent")
        key = self.read(4) if head[1] & 0x80 else b""
        data = self.read(size)
        return bool(head[0] & 0x80), head[0] & 0xF, bytes(byte ^ key[at % 4] for at, byte in enumerate(data)) if key else data

    def receive(self):
        """The next text message. A ping is answered on the way; a close ends the wait with Broken."""
        message = b""
        while True:
            last, opcode, payload = self.next()
            if opcode == CLOSE:
                raise Broken("the server closed the connection")
            if opcode == PING:
                self.frame(PONG, payload)
            elif opcode in (TEXT, CONTINUE):
                message += payload
                if last:
                    return message.decode("utf-8")

    def close(self):
        try:
            self.frame(CLOSE, struct.pack("!H", 1000))
        except OSError:
            pass
        self.reader.close()
        self.sock.close()


def connect(host, port, protocol, timeout=5):
    """The connection to ws://host:port, with the sub-protocol the server asks for, after a handshake that proved itself."""
    sock = socket.create_connection((host, port), timeout)
    try:
        key = base64.b64encode(os.urandom(16)).decode()
        sock.sendall((f"GET / HTTP/1.1\r\nHost: {host}:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: {protocol}\r\n\r\n").encode())
        connection = Connection(sock)
        lines = []
        while (line := connection.reader.readline(8192)) not in (b"\r\n", b""):
            lines.append(line.decode("latin-1").strip())
        headers = {name.strip().lower(): value.strip() for name, _, value in (line.partition(":") for line in lines[1:])}
        accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
        if not lines or " 101 " not in lines[0] + " " or headers.get("sec-websocket-accept") != accept:
            raise Broken("the server did not complete a WebSocket handshake")
        return connection
    except BaseException:
        sock.close()
        raise
