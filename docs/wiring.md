# STM32F407G-DISC1 XVC JTAG Wiring & Usage Guide

## 1. Hardware Pinout (STM32F407G-DISC1)

The JTAG signals are mapped to `GPIOB` (`PB12`–`PB15`) so the pinout matches `SPI2` (`NSS/SCK/MISO/MOSI`) for optional future SPI+DMA acceleration without rewiring.

| JTAG Signal | Direction (Host → FPGA) | STM32F407 Pin | Discovery Header | Pin Mode |
| --- | --- | --- | --- | --- |
| **TMS** | Output | `PB12` | `P1` Pin 34 | Push-Pull, Very High Speed |
| **TCK** | Output | `PB13` | `P1` Pin 35 | Push-Pull, Very High Speed |
| **TDO** | Input (FPGA → STM32) | `PB14` | `P1` Pin 36 | Input, Pull-Up |
| **TDI** | Output | `PB15` | `P1` Pin 37 | Push-Pull, Very High Speed |
| **GND** | Common Ground | `GND` | `P1`/`P2` GND | Reference |

> **Note:** Verify `P1` header pin numbering against the silkscreen on the bottom of your STM32F407G-DISC1 PCB (`PB12`, `PB13`, `PB14`, `PB15` are clearly labeled next to the double-row header pins).

### USB & Status LEDs

| Interface / LED | STM32 Pin / Port | Function |
| --- | --- | --- |
| **USB CDC (XVC Data)** | **CN5** Micro-USB (`PA11` DM, `PA12` DP) | USB OTG FS Virtual COM Port |
| **ST-LINK / Flash** | **CN1** Mini-USB | SWD flashing and board power |
| **LD4 (Green)** | `PD12` | USB CDC enumerated / connected |
| **LD3 (Orange)** | `PD13` | Active JTAG `SHIFT` transaction in progress |
| **LD5 (Red)** | `PD14` | Protocol error, invalid command, HSE fault, or oversized vector (>2048 bytes) |
| **LD6 (Blue)** | `PD15` | Firmware alive heartbeat (blinks at 1 Hz; all 4 LEDs flash briefly at boot) |

---

## 2. Voltage Level Shifting (CRITICAL for 1.8V / 2.5V FPGAs)

The STM32F407VGT6 operates at **3.3V** (`VDD = 3.0V–3.3V` on the Discovery board).

> [!CAUTION]
> **DO NOT connect `PB12`–`PB15` directly to 1.8V JTAG banks** (such as Xilinx Zynq-7000 PS/PL JTAG with 1.8V `VCCO_0`, Zynq UltraScale+, Kintex/Virtex UltraScale, or Versal boards). Connecting 3.3V outputs directly to 1.8V JTAG pins can exceed absolute maximum ratings and permanently damage the FPGA!

- **3.3V JTAG targets** (most Artix-7 / Spartan-7 / Kintex-7 boards with `VCCO_0 = 3.3V`, e.g., Basys 3, Arty A7, Nexys A7): May be connected directly with short jumper wires and a solid common `GND`. Adding 22–47 Ω series damping resistors on `TCK`, `TMS`, `TDI` helps signal integrity at higher frequencies.
- **1.8V / 2.5V JTAG targets** (Zynq UltraScale+, UltraScale, 1.8V Artix/Kintex): Use a voltage level translator powered by `3.3V` on Side A (STM32) and target `VREF_JTAG` (`1.8V` or `2.5V`) on Side B (FPGA):
  - **Recommended (fixed-direction):** **TI `SN74AVC4T774`** (explicit `DIR` per channel: 3 channels A→B for `TMS`, `TCK`, `TDI`; 1 channel B→A for `TDO`). Fixed-direction translators have clean edge rates and never oscillate on JTAG signals.
  - **Alternative (auto-direction):** **TI `TXB0104`** (ensure no strong pull-up/pull-down resistors below 50 kΩ on the target JTAG lines, and keep wires short).

---

## 3. Loopback & IDCODE Hardware Self-Tests

1. **Loopback Test (no FPGA needed):**
   Connect a jumper between `PB15` (`TDI`) and `PB14` (`TDO`), then run:
   ```bash
   python host_bridge/test_loopback.py --serial-port COMx   # or /dev/ttyACMx
   ```
2. **FPGA IDCODE Test:**
   Wire `PB12`–`PB15` and `GND` to your Xilinx target board (with level shifter if `< 3.3V`), then run:
   ```bash
   python host_bridge/test_idcode.py --serial-port COMx
   ```
   A Xilinx FPGA will report Manufacturer JEDEC ID `0x093`.

---

## 4. Using with Xilinx Vivado (XVC v1.0)

1. Start the Python TCP-to-USB host bridge:
   ```bash
   python host_bridge/xvc_bridge.py --serial-port COMx --host 127.0.0.1 --tcp-port 2542
   ```
2. In **Vivado** (GUI Tcl Console or `vivado -mode tcl`):
   ```tcl
   open_hw_manager
   connect_hw_server -allow_non_jtag
   if {[catch {open_hw_target -xvc_url 127.0.0.1:2542}]} {
       catch {close_hw_target}
       after 1000
       disconnect_hw_server
       connect_hw_server -allow_non_jtag
       open_hw_target [lindex [get_hw_targets *2542*] 0]
   }
   refresh_hw_device [lindex [get_hw_devices *xc7*] 0]
   ```
   > **Note (Zynq / Multi-TAP chains):** On the very first `open_hw_target -xvc_url`, Vivado's `hw_server` can take ~0.4 s to finish CoreSight DAP discovery and report no devices until re-registered. The `disconnect_hw_server` / `connect_hw_server` block above handles this automatically.
3. To program a bitstream via Tcl:
   ```tcl
   set dev [lindex [get_hw_devices] 0]
   current_hw_device $dev
   set_property PROGRAM.FILE {/path/to/design.bit} $dev
   program_hw_devices $dev
   ```

---

## 5. Using with openFPGALoader

With `xvc_bridge.py` running on `127.0.0.1:2542`:

```bash
# Detect FPGA on the XVC chain
openFPGALoader -c xvc --xvc-url 127.0.0.1:2542 --detect

# Program SRAM bitstream
openFPGALoader -c xvc --xvc-url 127.0.0.1:2542 bitstream.bit
```
