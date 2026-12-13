#!/usr/bin/env python3
"""
Xilinx Virtual Cable (XVC v1.0) TCP-to-USB-CDC Host Bridge for STM32F407.

Listens for Xilinx Vivado / openFPGALoader XVC v1.0 TCP connections
(default 127.0.0.1:2542) and translates commands into the compact binary
protocol over the STM32 USB CDC Virtual COM Port.
"""

import argparse
import logging
import socket
import struct
import threading
from typing import Optional

try:
    import serial
except ImportError:  # pragma: no cover
    serial = None


CMD_GET_INFO = 0x01
CMD_SET_TCK = 0x02
CMD_SHIFT = 0x03

DEFAULT_MAX_VECTOR_BYTES = 2048


def _read_exact_stream(stream, length: int) -> bytes:
    """Read exactly `length` bytes from a serial-like stream."""
    buf = bytearray()
    while len(buf) < length:
        chunk = stream.read(length - len(buf))
        if not chunk:
            raise TimeoutError(
                f"Timed out waiting for STM32 USB response ({len(buf)}/{length} bytes)"
            )
        buf.extend(chunk)
    return bytes(buf)


class STM32XvcClient:
    """Binary protocol client communicating with the STM32F407 over USB CDC."""

    def __init__(self, serial_port, reconnect_fn=None) -> None:
        self._ser = serial_port
        self._reconnect_fn = reconnect_fn
        self._lock = threading.Lock()
        self.max_vector_bytes = DEFAULT_MAX_VECTOR_BYTES
        self.proto_major = 1
        self.proto_minor = 0

    def _transact(self, payload: bytes, resp_len: int) -> bytes:
        """Write request and read exact response, reconnecting once on stale USB handle."""
        for attempt in range(2):
            try:
                self._ser.write(payload)
                self._ser.flush()
                return _read_exact_stream(self._ser, resp_len) if resp_len > 0 else b""
            except (OSError, TimeoutError) as exc:
                if attempt == 0 and self._reconnect_fn is not None:
                    self._ser = self._reconnect_fn(self._ser, exc)
                    continue
                raise
        raise RuntimeError("Unreachable")

    def get_info(self) -> tuple[int, int, int]:
        """Query STM32 GET_INFO -> (max_vector_bytes, major, minor)."""
        with self._lock:
            resp = self._transact(bytes([CMD_GET_INFO]), 4)
        max_bytes, major, minor = struct.unpack("<HBB", resp)
        if max_bytes == 0:
            raise ValueError("STM32 reported invalid max_vector_bytes=0")
        self.max_vector_bytes = max_bytes
        self.proto_major = major
        self.proto_minor = minor
        return max_bytes, major, minor

    def set_tck(self, period_ns: int) -> int:
        """Send SET_TCK (period_ns) -> returns actual_period_ns."""
        with self._lock:
            pkt = struct.pack("<BI", CMD_SET_TCK, period_ns & 0xFFFFFFFF)
            resp = self._transact(pkt, 4)
        (actual_ns,) = struct.unpack("<I", resp)
        return actual_ns

    def shift(self, num_bits: int, tms: bytes, tdi: bytes) -> bytes:
        """
        Execute JTAG shift for `num_bits` bits (LSB-first).
        Automatically chunks large vectors to respect `self.max_vector_bytes`.
        """
        if num_bits < 0:
            raise ValueError(f"num_bits must be non-negative, got {num_bits}")
        expected_bytes = (num_bits + 7) // 8
        if len(tms) != expected_bytes or len(tdi) != expected_bytes:
            raise ValueError(
                f"Expected {expected_bytes} bytes for {num_bits} bits, "
                f"got tms={len(tms)}, tdi={len(tdi)}"
            )
        if num_bits == 0:
            return b""

        max_chunk_bits = self.max_vector_bytes * 8
        tdo_out = bytearray()
        bit_offset = 0

        with self._lock:
            while bit_offset < num_bits:
                chunk_bits = min(num_bits - bit_offset, max_chunk_bits)
                byte_start = bit_offset // 8
                chunk_bytes = (chunk_bits + 7) // 8
                tms_chunk = tms[byte_start : byte_start + chunk_bytes]
                tdi_chunk = tdi[byte_start : byte_start + chunk_bytes]

                header = struct.pack("<BI", CMD_SHIFT, chunk_bits)
                tdo_chunk = self._transact(header + tms_chunk + tdi_chunk, chunk_bytes)
                tdo_out.extend(tdo_chunk)
                bit_offset += chunk_bits

        return bytes(tdo_out)


class TcpBufferedReader:
    """Buffered TCP reader supporting exact reads and delimiter scanning."""

    def __init__(self, conn: socket.socket) -> None:
        self._conn = conn
        self._buf = bytearray()

    def read_until(self, delimiter: bytes, max_len: int = 32) -> Optional[bytes]:
        """Read until delimiter (inclusive). Returns None on clean EOF before data."""
        while True:
            idx = self._buf.find(delimiter)
            if idx != -1:
                end = idx + len(delimiter)
                out = bytes(self._buf[:end])
                del self._buf[:end]
                return out
            if len(self._buf) >= max_len:
                raise ValueError(f"Command header exceeded {max_len} bytes: {bytes(self._buf)!r}")
            chunk = self._conn.recv(65536)
            if not chunk:
                if not self._buf:
                    return None
                raise ConnectionError("Unexpected EOF while reading XVC command")
            self._buf.extend(chunk)

    def read_exact(self, length: int) -> bytes:
        """Read exactly `length` bytes from the TCP stream."""
        while len(self._buf) < length:
            chunk = self._conn.recv(max(65536, length - len(self._buf)))
            if not chunk:
                raise ConnectionError(
                    f"Unexpected EOF while reading payload ({len(self._buf)}/{length} bytes)"
                )
            self._buf.extend(chunk)
        out = bytes(self._buf[:length])
        del self._buf[:length]
        return out


def handle_xvc_client(
    conn: socket.socket,
    client: STM32XvcClient,
    logger: Optional[logging.Logger] = None,
) -> None:
    """Serve XVC v1.0 requests on an accepted TCP socket until disconnect."""
    conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    reader = TcpBufferedReader(conn)

    while True:
        cmd = reader.read_until(b":")
        if cmd is None:
            break

        if cmd == b"getinfo:":
            max_bytes, major, minor = client.get_info()
            reply = f"xvcServer_v{major}.{minor}:{max_bytes}\n".encode("ascii")
            conn.sendall(reply)
            if logger:
                logger.debug("getinfo: -> %r", reply)

        elif cmd == b"settck:":
            (period_ns,) = struct.unpack("<I", reader.read_exact(4))
            actual_ns = client.set_tck(period_ns)
            conn.sendall(struct.pack("<I", actual_ns))
            if logger:
                logger.debug("settck: req=%d ns -> actual=%d ns", period_ns, actual_ns)

        elif cmd == b"shift:":
            (num_bits,) = struct.unpack("<I", reader.read_exact(4))
            num_bytes = (num_bits + 7) // 8
            tms = reader.read_exact(num_bytes)
            tdi = reader.read_exact(num_bytes)
            tdo = client.shift(num_bits, tms, tdi)
            conn.sendall(tdo)
            if logger:
                logger.debug("shift: %d bits (%d bytes)", num_bits, num_bytes)

        else:
            raise ValueError(f"Unsupported XVC command: {cmd!r}")


class XvcBridgeServer:
    """TCP server wrapping STM32XvcClient for Vivado and openFPGALoader."""

    def __init__(
        self,
        host: str,
        tcp_port: int,
        serial_port,
        logger: Optional[logging.Logger] = None,
        reconnect_fn=None,
    ) -> None:
        self.host = host
        self.tcp_port = tcp_port
        self.client = STM32XvcClient(serial_port, reconnect_fn=reconnect_fn)
        self.logger = logger or logging.getLogger("xvc_bridge")
        self._server_sock: Optional[socket.socket] = None
        self._stop_event = threading.Event()

    def start(self) -> int:
        """Bind and start listening. Returns bound TCP port."""
        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind((self.host, self.tcp_port))
        sock.listen(1)
        sock.settimeout(0.5)
        self._server_sock = sock
        bound_port = sock.getsockname()[1]
        self.logger.info("XVC v1.0 server listening on %s:%d", self.host, bound_port)
        return bound_port

    def serve_forever(self) -> None:
        """Accept and serve XVC clients until stop() is called."""
        if self._server_sock is None:
            self.start()
        assert self._server_sock is not None

        while not self._stop_event.is_set():
            try:
                conn, addr = self._server_sock.accept()
            except socket.timeout:
                continue
            except OSError:
                break

            self.logger.info("Client connected from %s:%d", addr[0], addr[1])
            try:
                with conn:
                    handle_xvc_client(conn, self.client, self.logger)
            except (ConnectionError, ValueError, TimeoutError, OSError) as exc:
                self.logger.warning("Client session ended (%s:%d): %s", addr[0], addr[1], exc)
            else:
                self.logger.info("Client disconnected (%s:%d)", addr[0], addr[1])

    def stop(self) -> None:
        """Signal the accept loop to stop and close the listening socket."""
        self._stop_event.set()
        if self._server_sock is not None:
            try:
                self._server_sock.close()
            except OSError:
                pass
            self._server_sock = None


def parse_args(argv=None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="XVC v1.0 TCP-to-USB-CDC host bridge for STM32F407G-DISC1"
    )
    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="TCP bind address (default: 127.0.0.1)",
    )
    parser.add_argument(
        "--tcp-port",
        type=int,
        default=2542,
        help="TCP listen port (default: 2542)",
    )
    parser.add_argument(
        "--serial-port",
        required=True,
        help="STM32 USB CDC serial port (e.g., COM3 or /dev/ttyACM0)",
    )
    parser.add_argument(
        "--baudrate",
        type=int,
        default=115200,
        help="Serial baudrate metadata for CDC ACM (default: 115200)",
    )
    parser.add_argument(
        "--verbose",
        action="store_true",
        help="Enable verbose debug logging",
    )
    return parser.parse_args(argv)


def main(argv=None) -> int:
    args = parse_args(argv)
    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
    )
    logger = logging.getLogger("xvc_bridge")

    if serial is None:
        logger.error("pyserial is not installed. Run: pip install -r requirements.txt")
        return 1

    ser_holder = [serial.Serial(args.serial_port, baudrate=args.baudrate, timeout=2.0)]

    def reconnect_serial(old_ser, exc):
        logger.warning("Serial link error (%s); reopening %s...", exc, args.serial_port)
        try:
            old_ser.close()
        except Exception:
            pass
        new_ser = serial.Serial(args.serial_port, baudrate=args.baudrate, timeout=2.0)
        ser_holder[0] = new_ser
        return new_ser

    server = XvcBridgeServer(
        args.host,
        args.tcp_port,
        ser_holder[0],
        logger=logger,
        reconnect_fn=reconnect_serial,
    )
    try:
        max_bytes, major, minor = server.client.get_info()
        logger.info(
            "Connected to STM32 XVC v%d.%d (max_vector_bytes=%d)",
            major,
            minor,
            max_bytes,
        )
        server.start()
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            logger.info("Shutting down XVC bridge")
        finally:
            server.stop()
    finally:
        try:
            ser_holder[0].close()
        except Exception:
            pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
