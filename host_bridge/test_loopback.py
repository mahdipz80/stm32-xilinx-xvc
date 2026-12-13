#!/usr/bin/env python3
"""
TDI-to-TDO Hardware Loopback Verifier for STM32F407 XVC JTAG Programmer.

Connect PB15 (TDI) to PB14 (TDO) with a jumper wire before running.
Tests bit lengths 1, 7, 8, 13, 32, 255, 1024, 4096 with random payloads.
"""

import argparse
import os
import socket
import struct
import sys

try:
    import serial
except ImportError:
    serial = None

from xvc_bridge import STM32XvcClient, TcpBufferedReader

TEST_BIT_LENGTHS = [1, 7, 8, 13, 32, 255, 1024, 4096]


def mask_unused_bits(data: bytes, num_bits: int) -> bytes:
    """Zero out unused high bits in the final byte of an LSB-first bit vector."""
    if num_bits == 0:
        return b""
    out = bytearray(data)
    rem = num_bits % 8
    if rem != 0:
        out[-1] &= (1 << rem) - 1
    return bytes(out)


class TcpXvcClient:
    """Minimal XVC v1.0 TCP client for loopback/IDCODE verification."""

    def __init__(self, host: str, port: int) -> None:
        self._sock = socket.create_connection((host, port), timeout=5.0)
        self._sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self._reader = TcpBufferedReader(self._sock)

    def close(self) -> None:
        self._sock.close()

    def get_info(self) -> str:
        self._sock.sendall(b"getinfo:")
        line = self._reader.read_until(b"\n", max_len=64)
        if line is None:
            raise ConnectionError("XVC server closed connection before replying to getinfo:")
        return line.decode("ascii").strip()

    def set_tck(self, period_ns: int) -> int:
        self._sock.sendall(b"settck:" + struct.pack("<I", period_ns))
        (actual_ns,) = struct.unpack("<I", self._reader.read_exact(4))
        return actual_ns

    def shift(self, num_bits: int, tms: bytes, tdi: bytes) -> bytes:
        num_bytes = (num_bits + 7) // 8
        self._sock.sendall(b"shift:" + struct.pack("<I", num_bits) + tms + tdi)
        return self._reader.read_exact(num_bytes)


def run_loopback_suite(shift_fn) -> bool:
    """Run loopback checks for all required bit lengths."""
    all_ok = True
    for num_bits in TEST_BIT_LENGTHS:
        num_bytes = (num_bits + 7) // 8
        tms = bytes(num_bytes)
        raw_tdi = os.urandom(num_bytes)
        expected_tdi = mask_unused_bits(raw_tdi, num_bits)

        tdo = shift_fn(num_bits, tms, expected_tdi)
        tdo_masked = mask_unused_bits(tdo, num_bits)

        if tdo_masked == expected_tdi:
            print(f"[PASS] {num_bits:4d} bits ({num_bytes:3d} bytes): TDO == TDI")
        else:
            print(
                f"[FAIL] {num_bits:4d} bits: expected {expected_tdi.hex()}, "
                f"got {tdo_masked.hex()}"
            )
            all_ok = False
    return all_ok


def parse_args(argv=None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Verify PB15 (TDI) -> PB14 (TDO) hardware loopback"
    )
    parser.add_argument(
        "--serial-port",
        help="Direct STM32 USB CDC port (e.g., COM3 or /dev/ttyACM0)",
    )
    parser.add_argument(
        "--xvc-host",
        default="127.0.0.1",
        help="XVC TCP bridge host when --serial-port is not given (default: 127.0.0.1)",
    )
    parser.add_argument(
        "--xvc-port",
        type=int,
        default=2542,
        help="XVC TCP bridge port (default: 2542)",
    )
    parser.add_argument(
        "--tck-ns",
        type=int,
        default=1000,
        help="TCK period in nanoseconds (default: 1000 ns = 1 MHz)",
    )
    return parser.parse_args(argv)


def main(argv=None) -> int:
    args = parse_args(argv)

    if args.serial_port:
        if serial is None:
            print("Error: pyserial is required for --serial-port", file=sys.stderr)
            return 1
        with serial.Serial(args.serial_port, baudrate=115200, timeout=2.0) as ser:
            client = STM32XvcClient(ser)
            max_bytes, major, minor = client.get_info()
            actual_ns = client.set_tck(args.tck_ns)
            print(f"STM32 XVC v{major}.{minor}, max_bytes={max_bytes}, TCK={actual_ns} ns")
            ok = run_loopback_suite(client.shift)
    else:
        tcp_client = TcpXvcClient(args.xvc_host, args.xvc_port)
        try:
            info = tcp_client.get_info()
            actual_ns = tcp_client.set_tck(args.tck_ns)
            print(f"XVC Server: {info}, TCK={actual_ns} ns")
            ok = run_loopback_suite(tcp_client.shift)
        finally:
            tcp_client.close()

    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
