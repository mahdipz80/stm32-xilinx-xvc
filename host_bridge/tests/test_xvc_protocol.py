"""Pytest unit tests for XVC v1.0 TCP-to-USB protocol using a mock serial port."""

import os
import socket
import struct
import sys
import threading
from pathlib import Path

import pytest

# Allow importing host_bridge modules directly
HOST_BRIDGE_DIR = Path(__file__).resolve().parents[1]
if str(HOST_BRIDGE_DIR) not in sys.path:
    sys.path.insert(0, str(HOST_BRIDGE_DIR))

from test_idcode import decode_idcode, read_idcode  # noqa: E402
from xvc_bridge import (  # noqa: E402
    CMD_GET_INFO,
    CMD_SET_TCK,
    CMD_SHIFT,
    XvcBridgeServer,
)


class MockSTM32Serial:
    """
    In-memory emulator of the STM32F407 binary USB CDC XVC firmware.

    Supports loopback mode (TDO == TDI masked to num_bits) or custom IDCODE
    shift-register mode, and records every binary frame received from the host.
    """

    def __init__(
        self,
        max_vector_bytes: int = 2048,
        major: int = 1,
        minor: int = 0,
        min_tck_ns: int = 71,
        fake_idcode: int | None = None,
        read_chunk_limit: int = 64,
    ) -> None:
        self.max_vector_bytes = max_vector_bytes
        self.major = major
        self.minor = minor
        self.min_tck_ns = min_tck_ns
        self.fake_idcode = fake_idcode
        self.read_chunk_limit = read_chunk_limit

        self._rx_buf = bytearray()
        self._tx_buf = bytearray()
        self.recorded_commands: list[tuple[int, dict]] = []
        self.tck_period_ns = 1000

        # Minimal TAP state machine for IDCODE verification
        self._tap_ones = 0
        self._tap_state = "RESET"
        self._dr_shift_reg = 0

    def write(self, data: bytes) -> int:
        self._rx_buf.extend(data)
        self._process_rx()
        return len(data)

    def flush(self) -> None:
        pass

    def read(self, size: int = 1) -> bytes:
        # Simulate USB FS 64-byte packet fragmentation on reads
        n = min(size, len(self._tx_buf), self.read_chunk_limit)
        if n == 0:
            return b""
        out = bytes(self._tx_buf[:n])
        del self._tx_buf[:n]
        return out

    def _step_tap(self, tms_bit: int) -> int:
        """Advance simplified IEEE 1149.1 TAP state for IDCODE test."""
        tdo_bit = 0
        if self._tap_state == "SHIFT_DR":
            tdo_bit = self._dr_shift_reg & 1
            self._dr_shift_reg >>= 1

        if tms_bit:
            self._tap_ones += 1
        else:
            self._tap_ones = 0

        if self._tap_ones >= 5:
            self._tap_state = "RESET"
        elif self._tap_state == "RESET":
            self._tap_state = "RESET" if tms_bit else "IDLE"
        elif self._tap_state == "IDLE":
            self._tap_state = "SELECT_DR" if tms_bit else "IDLE"
        elif self._tap_state == "SELECT_DR":
            self._tap_state = "SELECT_IR" if tms_bit else "CAPTURE_DR"
        elif self._tap_state == "CAPTURE_DR":
            if self.fake_idcode is not None:
                self._dr_shift_reg = self.fake_idcode
            self._tap_state = "EXIT1_DR" if tms_bit else "SHIFT_DR"
        elif self._tap_state == "SHIFT_DR":
            self._tap_state = "EXIT1_DR" if tms_bit else "SHIFT_DR"
        elif self._tap_state == "EXIT1_DR":
            self._tap_state = "UPDATE_DR" if tms_bit else "PAUSE_DR"
        elif self._tap_state == "UPDATE_DR":
            self._tap_state = "SELECT_DR" if tms_bit else "IDLE"
        else:
            self._tap_state = "RESET" if tms_bit else "IDLE"

        return tdo_bit

    def _process_rx(self) -> None:
        while self._rx_buf:
            cmd = self._rx_buf[0]
            if cmd == CMD_GET_INFO:
                del self._rx_buf[:1]
                self.recorded_commands.append((CMD_GET_INFO, {}))
                self._tx_buf.extend(
                    struct.pack("<HBB", self.max_vector_bytes, self.major, self.minor)
                )

            elif cmd == CMD_SET_TCK:
                if len(self._rx_buf) < 5:
                    return
                (period_ns,) = struct.unpack("<I", self._rx_buf[1:5])
                del self._rx_buf[:5]
                actual_ns = max(period_ns, self.min_tck_ns)
                self.tck_period_ns = actual_ns
                self.recorded_commands.append((CMD_SET_TCK, {"period_ns": period_ns}))
                self._tx_buf.extend(struct.pack("<I", actual_ns))

            elif cmd == CMD_SHIFT:
                if len(self._rx_buf) < 5:
                    return
                (num_bits,) = struct.unpack("<I", self._rx_buf[1:5])
                num_bytes = (num_bits + 7) // 8
                assert num_bytes <= self.max_vector_bytes, (
                    f"Host exceeded max_vector_bytes: {num_bytes} > {self.max_vector_bytes}"
                )
                total_len = 5 + 2 * num_bytes
                if len(self._rx_buf) < total_len:
                    return
                tms = bytes(self._rx_buf[5 : 5 + num_bytes])
                tdi = bytes(self._rx_buf[5 + num_bytes : total_len])
                del self._rx_buf[:total_len]

                self.recorded_commands.append(
                    (CMD_SHIFT, {"num_bits": num_bits, "tms": tms, "tdi": tdi})
                )

                if self.fake_idcode is not None:
                    tdo = bytearray(num_bytes)
                    for bit_idx in range(num_bits):
                        b_idx = bit_idx // 8
                        bit_pos = bit_idx % 8
                        tms_bit = (tms[b_idx] >> bit_pos) & 1
                        tdo_bit = self._step_tap(tms_bit)
                        if tdo_bit:
                            tdo[b_idx] |= 1 << bit_pos
                    self._tx_buf.extend(tdo)
                else:
                    # Loopback mode: mask unused trailing bits to 0
                    tdo = bytearray(tdi)
                    rem = num_bits % 8
                    if rem != 0 and num_bytes > 0:
                        tdo[-1] &= (1 << rem) - 1
                    self._tx_buf.extend(tdo)
            else:
                raise AssertionError(f"Unexpected binary command: 0x{cmd:02X}")


@pytest.fixture
def xvc_server():
    """Start XvcBridgeServer on an ephemeral localhost port with MockSTM32Serial."""
    mock_ser = MockSTM32Serial(max_vector_bytes=2048, min_tck_ns=71)
    server = XvcBridgeServer("127.0.0.1", 0, mock_ser)
    port = server.start()
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        yield ("127.0.0.1", port, mock_ser)
    finally:
        server.stop()
        thread.join(timeout=2.0)


def _recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        assert chunk, "Unexpected socket close"
        buf.extend(chunk)
    return bytes(buf)


def test_getinfo(xvc_server):
    host, port, mock_ser = xvc_server
    with socket.create_connection((host, port), timeout=2.0) as sock:
        sock.sendall(b"getinfo:")
        resp = _recv_exact(sock, len(b"xvcServer_v1.0:2048\n"))
        assert resp == b"xvcServer_v1.0:2048\n"
    assert mock_ser.recorded_commands == [(CMD_GET_INFO, {})]


def test_settck(xvc_server):
    host, port, mock_ser = xvc_server
    with socket.create_connection((host, port), timeout=2.0) as sock:
        sock.sendall(b"settck:" + struct.pack("<I", 250))
        (actual_ns,) = struct.unpack("<I", _recv_exact(sock, 4))
        assert actual_ns == 250

        # Request below hardware minimum should clamp to 71 ns
        sock.sendall(b"settck:" + struct.pack("<I", 10))
        (clamped_ns,) = struct.unpack("<I", _recv_exact(sock, 4))
        assert clamped_ns == 71

    assert mock_ser.recorded_commands[0] == (CMD_SET_TCK, {"period_ns": 250})
    assert mock_ser.recorded_commands[1] == (CMD_SET_TCK, {"period_ns": 10})


@pytest.mark.parametrize("num_bits", [1, 7, 8, 13, 32, 255, 1024, 4096])
def test_shift_partial_and_full_bytes(xvc_server, num_bits):
    host, port, _ = xvc_server
    num_bytes = (num_bits + 7) // 8
    tms = os.urandom(num_bytes)
    tdi = bytearray(os.urandom(num_bytes))
    rem = num_bits % 8
    if rem != 0:
        tdi[-1] &= (1 << rem) - 1
    expected_tdi = bytes(tdi)

    with socket.create_connection((host, port), timeout=2.0) as sock:
        # Deliberately send in two fragmented TCP chunks to test reassembly
        payload = b"shift:" + struct.pack("<I", num_bits) + tms + expected_tdi
        mid = len(payload) // 2
        sock.sendall(payload[:mid])
        sock.sendall(payload[mid:])

        tdo = _recv_exact(sock, num_bytes)
        assert tdo == expected_tdi


def test_shift_multi_packet_chunking():
    """Verify shifts larger than max_vector_bytes are chunked into multiple USB frames."""
    # Use small max_vector_bytes=64 (512 bits) to test multi-chunk splitting cleanly
    mock_ser = MockSTM32Serial(max_vector_bytes=64, read_chunk_limit=16)
    server = XvcBridgeServer("127.0.0.1", 0, mock_ser)
    port = server.start()
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()

    try:
        with socket.create_connection(("127.0.0.1", port), timeout=2.0) as sock:
            sock.sendall(b"getinfo:")
            info = _recv_exact(sock, len(b"xvcServer_v1.0:64\n"))
            assert info == b"xvcServer_v1.0:64\n"

            # 1200 bits = 150 bytes -> requires 3 STM32 chunks: 512 + 512 + 176 bits
            num_bits = 1200
            num_bytes = 150
            tms = os.urandom(num_bytes)
            tdi = os.urandom(num_bytes)

            sock.sendall(b"shift:" + struct.pack("<I", num_bits) + tms + tdi)
            tdo = _recv_exact(sock, num_bytes)
            assert tdo == tdi

        shift_cmds = [c for c in mock_ser.recorded_commands if c[0] == CMD_SHIFT]
        assert [c[1]["num_bits"] for c in shift_cmds] == [512, 512, 176]
    finally:
        server.stop()
        thread.join(timeout=2.0)


def test_idcode_sequence_via_xvc():
    """Verify test_idcode.read_idcode() extracts and decodes Xilinx Artix-7 IDCODE."""
    artix7_idcode = 0x0362D093
    mock_ser = MockSTM32Serial(max_vector_bytes=2048, fake_idcode=artix7_idcode)
    server = XvcBridgeServer("127.0.0.1", 0, mock_ser)
    port = server.start()
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()

    try:
        from test_loopback import TcpXvcClient

        client = TcpXvcClient("127.0.0.1", port)
        try:
            got_idcode = read_idcode(client.shift)
        finally:
            client.close()

        assert got_idcode == artix7_idcode
        decoded = decode_idcode(got_idcode)
        assert decoded["is_xilinx"] is True
        assert decoded["mfg_12bit"] == 0x093
        assert decoded["part_code"] == 0x362D
    finally:
        server.stop()
        thread.join(timeout=2.0)
