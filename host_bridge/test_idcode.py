#!/usr/bin/env python3
"""
Xilinx FPGA JTAG IDCODE Reader & Decoder for STM32F407 XVC Programmer.

Resets the TAP (5 clocks with TMS=1), navigates to Shift-DR, shifts 32 bits,
and verifies the Xilinx JEDEC manufacturer ID (0x093 in IDCODE[11:0]).
"""

import argparse
import struct
import sys

try:
    import serial
except ImportError:
    serial = None

from test_loopback import TcpXvcClient
from xvc_bridge import STM32XvcClient

XILINX_JEDEC_ID_12BIT = 0x093

# Known Xilinx 7-Series / UltraScale partial IDCODE lookup (bits [27:12] = part/family)
KNOWN_XILINX_PARTS = {
    0x362D: "Artix-7 XC7A35T",
    0x362C: "Artix-7 XC7A50T",
    0x3631: "Artix-7 XC7A100T",
    0x3636: "Artix-7 XC7A200T",
    0x3651: "Kintex-7 XC7K325T",
    0x364C: "Kintex-7 XC7K160T",
    0x3727: "Zynq-7000 XC7Z020",
    0x3722: "Zynq-7000 XC7Z010",
    0x3731: "Zynq-7000 XC7Z045",
    0x4002: "Spartan-6 XC6SLX9",
}


def decode_idcode(idcode: int) -> dict:
    """Decode 32-bit IEEE 1149.1 / Xilinx JTAG IDCODE fields."""
    mfg_12bit = idcode & 0xFFF
    jedec_11bit = (idcode >> 1) & 0x7FF
    part_code = (idcode >> 12) & 0xFFFF
    version = (idcode >> 28) & 0xF
    return {
        "raw": idcode,
        "mfg_12bit": mfg_12bit,
        "jedec_11bit": jedec_11bit,
        "part_code": part_code,
        "version": version,
        "is_xilinx": mfg_12bit == XILINX_JEDEC_ID_12BIT,
        "part_name": KNOWN_XILINX_PARTS.get(part_code, "Unknown Xilinx/Other Device"),
    }


def read_idcode(shift_fn) -> int:
    """
    Reset JTAG TAP and read the 32-bit IDCODE register:
      1. 5 clocks with TMS=1 -> Test-Logic-Reset (selects IDCODE DR)
      2. TMS=0 -> Run-Test/Idle
      3. TMS=1 -> Select-DR-Scan
      4. TMS=0 -> Capture-DR
      5. TMS=0 -> Shift-DR
         Bit vector (9 bits, LSB-first): 1,1,1,1,1,0,1,0,0 -> 0x5F, 0x00
      6. Shift 32 bits out of Shift-DR (TMS=1 on final bit -> Exit1-DR)
      7. Return to Run-Test/Idle (2 clocks: TMS=1,0 -> Update-DR -> Run-Test/Idle)
    """
    nav_tms = bytes([0x5F, 0x00])
    nav_tdi = bytes([0x00, 0x00])
    shift_fn(9, nav_tms, nav_tdi)

    # 32-bit shift; TMS=1 on bit 31 (0x80000000 LE) exits Shift-DR cleanly
    dr_tms = struct.pack("<I", 0x80000000)
    dr_tdi = struct.pack("<I", 0x00000000)
    tdo = shift_fn(32, dr_tms, dr_tdi)

    # Return TAP to Run-Test/Idle (Update-DR=1, Run-Test/Idle=0 -> 0b01 = 0x01)
    shift_fn(2, bytes([0x01]), bytes([0x00]))

    (idcode,) = struct.unpack("<I", tdo)
    return idcode


def parse_args(argv=None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Read and decode 32-bit Xilinx FPGA JTAG IDCODE"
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
            client.get_info()
            client.set_tck(args.tck_ns)
            idcode = read_idcode(client.shift)
    else:
        tcp_client = TcpXvcClient(args.xvc_host, args.xvc_port)
        try:
            tcp_client.get_info()
            tcp_client.set_tck(args.tck_ns)
            idcode = read_idcode(tcp_client.shift)
        finally:
            tcp_client.close()

    info = decode_idcode(idcode)
    print(f"Raw IDCODE       : 0x{info['raw']:08X}")
    print(f"Version          : 0x{info['version']:X}")
    print(f"Part Code        : 0x{info['part_code']:04X} ({info['part_name']})")
    print(
        f"Manufacturer ID  : 0x{info['mfg_12bit']:03X} "
        f"(11-bit JEDEC: 0x{info['jedec_11bit']:03X})"
    )

    if info["is_xilinx"]:
        print("[PASS] Valid Xilinx JEDEC Manufacturer ID (0x093) detected.")
        return 0

    print(
        f"[FAIL] Expected Xilinx Manufacturer ID 0x093, got 0x{info['mfg_12bit']:03X}.",
        file=sys.stderr,
    )
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
