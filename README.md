# STM32F407G-DISC1 Xilinx FPGA JTAG Programmer (XVC v1.0 over USB)

A bare-metal **Xilinx Virtual Cable (XVC v1.0)** JTAG programmer for the **STM32F407G-DISC1** Discovery board, paired with a Python TCP-to-USB-CDC host bridge compatible with **Xilinx Vivado** and **openFPGALoader**.

---

## 1. Firmware Build (CMake + `arm-none-eabi-gcc`)

```bash
cd firmware
cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-arm-none-eabi.cmake
cmake --build build
```

Artifacts produced in `firmware/build/`:
- `stm32_xilinx_xvc.elf`
- `stm32_xilinx_xvc.bin`
- `stm32_xilinx_xvc.hex`
- `stm32_xilinx_xvc.map`

---

## 2. Flashing the STM32F407G-DISC1

Connect the board via the **CN1 (ST-LINK/V2-A)** Mini-USB port, then flash using any of the following tools:

### Option A: `STM32_Programmer_CLI` (STM32CubeProgrammer)
```powershell
"C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe" `
  -c port=SWD -w firmware/build/stm32_xilinx_xvc.bin 0x08000000 -v -rst
```

### Option B: `st-flash` (stlink-org)
```bash
st-flash --reset write firmware/build/stm32_xilinx_xvc.bin 0x08000000
```

### Option C: `openocd`
```bash
openocd -f board/stm32f4discovery.cfg -c "program firmware/build/stm32_xilinx_xvc.elf verify reset exit"
```

After flashing, all 4 user LEDs flash briefly at boot and `PD15` (Blue) blinks at 1 Hz as a heartbeat. Plug a Micro-USB cable into **CN5 (USB OTG FS)** — the green LED (`PD12`) lights up once USB CDC enumerates.

---

## 3. Host Bridge & Hardware Tests

Install Python dependencies:
```bash
pip install -r host_bridge/requirements.txt
```

Run unit tests (mock serial backend):
```bash
pytest -v host_bridge/tests/test_xvc_protocol.py
```

Run PB15 (`TDI`) ↔ PB14 (`TDO`) hardware loopback test:
```bash
python host_bridge/test_loopback.py --serial-port COMx
```

Read Xilinx FPGA JTAG IDCODE:
```bash
python host_bridge/test_idcode.py --serial-port COMx
```

Start XVC v1.0 TCP server (`127.0.0.1:2542`) for Vivado / openFPGALoader:
```bash
python host_bridge/xvc_bridge.py --serial-port COMx
```

See [docs/wiring.md](docs/wiring.md) for the complete pinout, 1.8V level-shifter warnings, and Vivado Tcl commands.
