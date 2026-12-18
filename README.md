# STM32WL55 Dual-Core Satellite On-Board Computer (OBC) & Ground Station (GS)

[![Platform: STM32WL55](https://img.shields.io/badge/Platform-STM32WL55JC-blue.svg)](https://www.st.com/en/microcontrollers-microprocessors/stm32wl55jc.html)
[![Payloads: STM32F427](https://img.shields.io/badge/Payloads-STM32F427VIT6-007ec6.svg)](https://www.st.com/en/microcontrollers-microprocessors/stm32f427vi.html)
[![RTOS: Apache NuttX](https://img.shields.io/badge/RTOS-Apache%20NuttX-green.svg)](https://nuttx.apache.org/)
[![Radio: SX126x Sub-GHz](https://img.shields.io/badge/Radio-SX126x%20Sub--GHz-orange.svg)]()
[![Modulation: GMSK / AX.25 / CW](https://img.shields.io/badge/Modulation-GMSK%20%2F%20AX.25%20%2F%20CW-purple.svg)]()

A complete, production-grade flight firmware and ground station architecture for the **STM32WL55JC** dual-core OBC/COM SoC (Cortex-M4 + Cortex-M0+) and its **STM32F427VIT6** NuttX payload/mission subsystem boards (**MSN_BUS / ADCS**, **Camera (`camera_MSN2`)**, and **EPDM Quad-Magnetometer**).

- **CPU1 (Cortex-M4)** runs **Apache NuttX RTOS**, managing sensor telemetry acquisition (dual 16-channel SPI ADCs, 6-axis IMU/magnetometer), external NOR flash storage formatted with **LittleFS**, mission bus orchestration, and inter-core communication.
- **CPU2 (Cortex-M0+)** runs a dedicated, high-performance bare-metal **Sub-GHz radio coprocessor**, driving the embedded SX126x radio engine for **+22 dBm CW Morse beacons**, **4800-baud GMSK AX.25 + G3RUH** telemetry downlinks, and continuous **telecommand uplink listening**.
- **STM32F427 Payload Boards (`stm32f427-custom`)** run **Apache NuttX RTOS** across three dedicated flight controllers: **MSN_BUS** (OBC router, power switch, ADCS IMU/Mag), **camera_MSN2** (Dual OpenMV H7 RGB + NIR pure-UART controller), and **EPDM** (4× RM3100 quad-magnetometer payload).
- **Ground Station (GS)** standalone mode supports automated reception and physical-unit decoding of Beacon 1 (voltages & temperatures) and Beacon 2 (currents & attitude), along with telecommand uplinks (`CAMERA`, `ADCS`, `EPDM`, `BURST`).

---

## Table of Contents
1. [System Architecture](#1-system-architecture)
2. [Memory Map & Partitioning](#2-memory-map--partitioning)
3. [CPU1 (Cortex-M4): NuttX RTOS & Sensors](#3-cpu1-cortex-m4-nuttx-rtos--sensors)
4. [External NOR Flash & LittleFS](#4-external-nor-flash--littlefs)
5. [Shared SRAM2 Dual-Ring Buffer & IPCC](#5-shared-sram2-dual-ring-buffer--ipcc)
6. [CPU2 (Cortex-M0+): Sub-GHz Radio Coprocessor](#6-cpu2-cortex-m0-sub-ghz-radio-coprocessor)
7. [Flight Transmission Cadence](#7-flight-transmission-cadence)
8. [Ground Station (GS) Mode](#8-ground-station-gs-mode)
9. [Build and Flash Guide](#9-build-and-flash-guide)
10. [Serial Console & CuteCom Setup](#10-serial-console--cutecom-setup)
11. [STM32F427 Mission Bus & Payload Subsystems (MSN_BUS, Camera, EPDM, ADCS)](#11-stm32f427-mission-bus--payload-subsystems-msn_bus-camera-epdm-adcs)

---

## 1. System Architecture

```mermaid
graph TD
    subgraph CPU1["Cortex-M4 (CPU1) @ 48 MHz - Apache NuttX RTOS"]
        NuttX[NuttX RTOS Kernel]
        OBC[apps/examples/OBC_main]
        ADC1[ADS7953 ADC1 - 16ch Volt/Temp]
        ADC2[ADS7953 ADC2 - 16ch Currents]
        IMU[IAM20380 Gyro + MMC5983MA Mag]
        LFS[LittleFS on MT25Q 128MB NOR Flash]
        OBC --> ADC1
        OBC --> ADC2
        OBC --> IMU
        OBC --> LFS
    end

    subgraph IPC["Shared SRAM2 (0x20008000) & Hardware IPCC Mailbox"]
        RingPkt[Packet Ring Buffer: M4 -> M0+]
        RingLog[Radio Log Ring Buffer: M0+ -> M4]
        IPCC_HW[IPCC Mailbox Channel 0 & 1]
    end

    subgraph CPU2["Cortex-M0+ (CPU2) @ 48 MHz - Standalone Radio Engine"]
        M0_FW[ipcc_m0plus_main.c / gs_main.c]
        SX126x[Sub-GHz SX126x Transceiver]
        CW[CW Morse Carrier Generator]
        AX25[AX.25 + G3RUH Scrambler 4800bd]
        Uplink[Command Listener 437.375 MHz]
        M0_FW --> SX126x
        M0_FW --> CW
        M0_FW --> AX25
        M0_FW --> Uplink
    end

    OBC -- "Pushes HK1 & HK2 Telemetry" --> RingPkt
    RingPkt -- "Pulls Packets for Downlink" --> M0_FW
    M0_FW -- "Writes RF Diagnostic Logs" --> RingLog
    RingLog -- "Reads & Prints to NSH Console" --> OBC
    NuttX <==> IPCC_HW <==> M0_FW
```

---

## 2. Memory Map & Partitioning

### On-Chip Flash Memory (256 KB Total)
The STM32WL55 internal flash consists of 128 hardware sectors (2 KB each).

| Region | Owner | Flash Range | Sectors | Size | Purpose |
|:---|:---:|:---:|:---:|:---:|:---|
| **CPU1 Application** | Cortex-M4 | `0x08000000 - 0x08031FFF` | `0 - 99` | **200 KB** | NuttX kernel, drivers, LittleFS, OBC application |
| **CPU2 Application** | Cortex-M0+ | `0x08032000 - 0x0803FFFF` | `100 - 127` | **56 KB** | Standalone Radio Coprocessor (`ipcc_m0plus.bin` or `gs_m0plus.bin`) |

> **Flash Independence**: Erasing CPU2 sectors `[100 127]` never touches CPU1 sectors `[0 99]`. Both cores can be built and flashed independently or combined into a single binary.

### RAM Memory Allocation (64 KB Total)
| RAM Block | Address Range | Size | Allocation |
|:---|:---:|:---:|:---|
| **SRAM1** | `0x20000000 - 0x20007FFF` | 32 KB | CPU1 (Cortex-M4) dedicated RAM for NuttX OS heap & stacks |
| **SRAM2 (Shared)** | `0x20008000 - 0x2000BFFF` | 16 KB | Lock-free Dual-Ring Buffers for M4 $\leftrightarrow$ M0+ IPCC Inter-Core IPC |
| **SRAM2 (CPU2)** | `0x2000C000 - 0x2000FFFF` | 16 KB | CPU2 (Cortex-M0+) dedicated RAM for radio stack & packet buffers |

---

## 3. CPU1 (Cortex-M4): NuttX RTOS & Sensors

### Boot Flow (`stm32_boot.c`)
1. **Clock Configuration**: 48 MHz system clock derived from the 32 MHz TCXO HSE via PLL.
2. **External Flash Mount**: Initializes SPI1 MT25Q NOR Flash and creates block drivers.
3. **CPU2 Boot Activation**:
   - Pre-enables peripheral clocks: `C2AHB2ENR` (GPIOA, GPIOB, GPIOC) and `C2AHB3ENR` (IPCC, SRAM2).
   - Writes `PWR_CR4_C2BOOT` to boot Cortex-M0+ at `0x08032000`.
4. **ADC Registration**: Registers SPI2 ADS7953 ADC1 (`/dev/adc0`) and ADC2 (`/dev/adc1`).
5. **NuttShell (NSH)**: Starts interactive command-line interface on `/dev/console` (115200 baud).

### Dual ADS7953 SPI ADC Drivers
- **SPI Bus**: SPI2 (`PB13` SCK, `PB14` MISO, `PB15` MOSI).
- **ADC 1 (`/dev/adc0`, CS: `PC1`)**: Scans 16 channels:
  - CH00: `ADC_BAT_MON` (Battery Voltage)
  - CH01: `TOTAL_SOLAR_V` (Total Solar Bus Voltage)
  - CH02: `RAW_VOLT` (Raw Bus Voltage)
  - CH03–CH07: `SP1_V` through `SP5_V` (Solar Panels 1–5 Voltages)
  - CH08: `ANT_DEP_TEMP` (Antenna Deployment Temperature)
  - CH09: `BATT_TEMP` (Battery NTC Temperature)
  - CH10: `TEMP_BPB` (Backplane Board Temperature)
  - CH11–CH15: `TEMP1` through `TEMP5` (Onboard Thermistors)
- **ADC 2 (`/dev/adc1`, CS: `PC2`)**: Scans 16 channels:
  - CH01: `UNREG_I` (Unregulated Bus Current)
  - CH02: `SP4_I`, CH09: `SP2_I`, CH10: `SP1_I`, CH13: `SP5_I`, CH15: `SP3_I` (Solar Panel Currents)
  - CH03: `MAIN_3V3_I` (Main 3.3V Current)
  - CH05: `MISSION_3V3_I` (Payload 3.3V Current)
  - CH06: `SPT_I` (Sun Pointing Current)
  - CH08: `5V_I` (5V Regulated Bus Current)
  - CH11: `RAW_I` (Raw Bus Total Current)
  - CH14: `BAT_I` (Battery Charge/Discharge Current)

### Inertial & Magnetic Sensors
- **IAM20380**: 3-Axis digital gyroscope on SPI2 (`/dev/imu0`), providing angular rates in degrees/second ($\text{dps}$).
- **MMC5983MA**: 3-Axis high-precision digital magnetometer on SPI2 (`/dev/mag0`), providing magnetic field measurements in Gauss ($\text{G}$).

### Telemetry Packaging (`OBC_main/main.c`)
- **Beacon 1 (HK1: 34 Bytes)**: Packs all 16 ADC1 voltage and temperature readings (16-bit uint16 each) + 2-byte footer `0xAA55`.
- **Beacon 2 (HK2: 38 Bytes)**: Packs 12 current channels (uint16) + 3-axis gyro (uint16 each) + 3-axis magnetometer (uint16 each) + 2-byte footer `0xBB66`.

---

## 4. External NOR Flash & LittleFS

The board integrates a **Micron MT25QL01G** 1 Gbit / 128 MB SPI NOR Flash operated via SPI1 (`PA5`, `PA6`, `PA7`, `PD10` CS).

### Flash Partition Layout
```
+---------------------------+---------------------------+---------------------------------------+
|  /dev/hk1 (32 MB, Die 0)  |  /dev/hk2 (32 MB, Die 0)  |      /dev/camera (64 MB, Die 1)       |
|   Blocks: 0 - 131071      |  Blocks: 131072 - 262143  |        Blocks: 262144 - 524287        |
+---------------------------+---------------------------+---------------------------------------+
```

- **/dev/hk1 (32 MB)**: Formatted with **LittleFS**; stores historical Beacon 1 records.
- **/dev/hk2 (32 MB)**: Formatted with **LittleFS**; stores historical Beacon 2 records.
- **/dev/camera (64 MB)**: Raw high-speed storage partition for camera payload imagery.

**LittleFS Features**:
- Power-loss resilience (atomic transaction logging; survives unexpected brownouts or resets).
- Dynamic wear leveling across the entire 32 MB partition span.
- Bad-block detection and management.

---

## 5. Shared SRAM2 Dual-Ring Buffer & IPCC

Inter-core communication is entirely lock-free, implemented in **Shared SRAM2** (`0x20008000`):

```
Shared SRAM2 (0x20008000)
├── Magic Identifier (0x5352494E / "SRIN")
├── Shared Control Structure (Lock-free atomic head/tail indices)
├── Packet Ring Buffer (tx_ring): M4 -> M0+ (Holds up to 8 x 80-byte packets)
└── Radio Log Ring Buffer (log_ring): M0+ -> M4 (Holds up to 16 x 88-byte log lines)
```

### Protocol Flow
1. **M4 $\rightarrow$ M0+ (Downlink Telemetry)**:
   - `OBC_main` writes an HK1 or HK2 packet to `tx_ring` via `ring_buffer_write()`.
   - M4 signals IPCC Channel 0.
   - M0+ receives the notification, extracts the packet, wraps it in an AX.25 frame, applies G3RUH scrambling, and transmits over RF.
2. **M0+ $\rightarrow$ M4 (Radio Debug Logs)**:
   - M0+ writes diagnostic events (`radio_log_write()`) such as CW start, beacon transmission, RSSI, and errors.
   - M4 continuously polls `radio_log_read()` in `OBC_main` and prints them directly to the console terminal.
3. **Hardware IPCC Mailbox**:
   - Channel 0: M4 to M0+ packet-ready signal.
   - Channel 1: M0+ to M4 transmission-complete acknowledgment.

---

## 6. CPU2 (Cortex-M0+): Sub-GHz Radio Coprocessor

### Radio Architecture & Configuration
The Cortex-M0+ manages the built-in Semtech **SX126x** radio transceiver directly through the internal Sub-GHz SPI3 bus:

- **TX Downlink Frequency**: **`435.000 MHz`** (+22 dBm high-power PA)
- **RX Uplink Frequency**: **`437.375 MHz`**
- **Modulation**: GMSK / GFSK
- **Bitrate**: **`4800 baud`** (`4800 bps`)
- **Frequency Deviation**: `1200 Hz` ($h = 0.5$ modulation index)
- **RX Bandwidth Filter**: `23.4 kHz` (`23400 Hz`)
- **Preamble**: `128 bits` (16 bytes)
- **Scrambling**: Standard **G3RUH** polynomial ($1 + x^{12} + x^{17}$)
- **Framing**: Amateur radio standard **AX.25 UI-Frames** (Source: `NEPSAT-1`, Dest: `GROUND-0`)

### Persistent TCXO Clocking (Cold-Start Fix)
- **Problem**: Powering down the radio into `STDBY_RC` shuts down the 32 MHz TCXO power rail (DIO3). SX126x requires a 100 ms stabilization timeout when waking from `STDBY_RC`, which completely clipped 80 ms Morse dots.
- **Solution**: The radio operates in **`STDBY_XOSC`** mode during CW pauses. The 32 MHz oscillator stays continuously active, allowing the PLL to lock in **$< 40\ \mu\text{s}$** and radiating full RF energy on all Morse dots and dashes.

---

## 7. Flight Transmission Cadence

The satellite firmware executes a continuous, deterministic flight cycle with **zero extra delay**:

$$\mathbf{CW\;(90s)} \longrightarrow \mathbf{B1\;(Once)} \longrightarrow \mathbf{CW\;(90s)} \longrightarrow \mathbf{B2\;(Once)} \longrightarrow \mathbf{CW\;(90s)} \dots$$

```
+---------------------------------------------------------------------------------+
|  1. Continuous CW Morse Beacon (90 Seconds)                                     |
|     Frequency: 435.000 MHz | Power: +22 dBm | Speed: ~15 WPM                     |
|     Message: "9NS2S2 V<batt_v> T<sat_temp>" (e.g. "9NS2S2 V3.86 T21.0")          |
+---------------------------------------------------------------------------------+
                                      │
                                      ▼ (Immediate - 0 ms delay)
+---------------------------------------------------------------------------------+
|  2. Beacon 1 (HK1: 34 Bytes) Downlink                                           |
|     Frequency: 435.000 MHz | 4800 baud GMSK AX.25 + G3RUH                       |
|     Count: Exactly 1 Time (1x)                                                  |
+---------------------------------------------------------------------------------+
                                      │
                                      ▼ (Immediate - 0 ms delay)
+---------------------------------------------------------------------------------+
|  3. Continuous CW Morse Beacon (90 Seconds)                                     |
|     Frequency: 435.000 MHz | Power: +22 dBm | Speed: ~15 WPM                     |
+---------------------------------------------------------------------------------+
                                      │
                                      ▼ (Immediate - 0 ms delay)
+---------------------------------------------------------------------------------+
|  4. Beacon 2 (HK2: 38 Bytes) Downlink                                           |
|     Frequency: 435.000 MHz | 4800 baud GMSK AX.25 + G3RUH                       |
|     Count: Exactly 1 Time (1x)                                                  |
+---------------------------------------------------------------------------------+
                                      │
                                      └───► (Repeats continuously)
```

---

## 8. Ground Station (GS) Mode

Python GUI (works after a fresh clone — no `/home/prem` paths):

```bash
cd Ground_Station
sudo apt install python3 python3-pip python3-tk   # Debian/Ubuntu
pip3 install -r requirements.txt
python3 gs_communicator.py
# or: ./run_gs_python.sh
```

See [Ground_Station/README.md](Ground_Station/README.md) for Windows/macOS serial ports and the desktop GS launcher.

The same codebase can be compiled into dedicated Ground Station firmware (`gs_m0plus.bin`):

- **Continuous Listening**: Listens on **`435.000 MHz`** for incoming satellite transmissions.
- **Automated Physical Unit Decoding**:
  - **Beacon 1 (HK1)**: Decodes all 16 voltages (in Volts) and temperatures (in °C); verifies `0xAA55` footer.
  - **Beacon 2 (HK2)**: Decodes all 12 currents (in Amperes) and 6-axis IMU/Mag data (in $\text{dps}$ and Gauss); verifies `0xBB66` footer.
  - **Satellite Response**: Automatically parses Command `ACK` (`0xAA`) and `NACK` (`0x55`).
- **Telecommand Uplink Terminal (437.375 MHz)**:
  - `CAM` / `CAMERA`: Uplinks 13-byte Camera Run Command burst (`0x53, 0x04, 0xCC, 0x5E, 0xBD...`).
  - `ADCS`: Uplinks 13-byte ADCS Subsystem Command (`Opcode 0x03`).
  - `EPDM`: Uplinks 13-byte EPDM Payload Command (`Opcode 0x05`).
  - `BURST`: Requests 100-packet telemetry burst (`Opcode 0x01`).

---

## 9. Build and Flash Guide

> [!TIP]
> **Full step-by-step flashing instructions for every board** (**OBC M4**, **Satellite M0+**, **Ground Station M0+ & GUI**, **ADCS / `MSN_BUS`**, **EPDM**, and **Camera `camera_MSN2`**) — including pinouts, watchdog-safe flashing, and troubleshooting — are in **[FLASH_GUIDE.md](FLASH_GUIDE.md)**.

### Prerequisites
- ARM GNU Toolchain (`arm-none-eabi-gcc`), `make`, `kconfig-frontends` (for `configure.sh`)
- `openocd` and `stlink-tools` (`st-flash`) — and optionally STMicroelectronics `STM32_Programmer_CLI`
- Internet access on the first M4 build (NuttX downloads the LittleFS sources)

### Getting the Code

```bash
git clone https://github.com/PrmBRana/EPDM_ADCS_MANBUS_Mission-Code.git
cd EPDM_ADCS_MANBUS_Mission-Code
```

All commands below are run from the repository root.

### Building (STM32WL55JC OBC & Ground Station)

```bash
# CPU1 Cortex-M4 (NuttX OBC). Runs configure.sh with nucleo-wl55jc:nsh on the first build.
make build_m4          # -> nuttx/nuttx.bin

# CPU2 Cortex-M0+ Satellite firmware (JC1 board)
make build_sat_m0      # -> Satellite_M0+/Com_sat/satellite.bin

# CPU2 Cortex-M0+ Ground Station firmware (JC2 board)
make build_gs          # -> Ground_Station/gs_m0plus.bin

# Build all three STM32WL55 targets in one command
make build_all
```

To reset the M4 configuration to the project defaults (USART1 console, `launcher_main` entry point):

```bash
make -C nuttx distclean
make configure_m4
```

The NuttX entry point is `launcher_main` (`apps/examples/camera_launcher`). It starts the
`littlefs` (priority 90) and `obc_main` (priority 110) tasks and then the NSH shell on the USART1 console.

### Flashing STM32WL55JC (Independent Core Flashing, WDT-Safe)

Each core is flashed independently, in any order. `make flash_M4` and `make flash_M0` run
`flash_wdt_safe.sh`, which keeps the external 1.6 s watchdog (`PB8`) alive and preserves
Sector 99 internal flags (`0x08031800`) and CPU2 (`0x08032000`):

```bash
make flash_M4        # CPU1 (M4 NuttX, sectors 0..74), same image for both WL55 boards
make flash_M0        # CPU2 Satellite firmware   (JC1 board only, sectors 100..127)
make flash_GS        # CPU2 Ground Station firmware (JC2 board only, sectors 100..127)
```

> [!IMPORTANT]
> **After a full chip erase, power-cycle the board once after flashing.**
> A mass erase sets the `FLASH_ACR.EMPTY` flag, and while it is set the M4 boots the ST ROM
> bootloader instead of NuttX, so nothing prints on the console even though the image is
> correct. Unplugging and replugging USB clears the flag. With OpenOCD you can also clear
> it directly: `mww 0x58004000 0x00000602` followed by `reset run`.
>
> A mass erase also wipes the M0+ firmware, so flash CPU2 again (`make flashsatM0` or
> `make flash_GS`). NuttX still boots if CPU2 is empty; it prints a warning and does not start CPU2.

### Manual Flashing via `STM32_Programmer_CLI`

> [!WARNING]
> **DO NOT use Mass Erase (`-e all`)!** It wipes both cores. `-w` erases only the sectors being written.

```bash
STM32_Programmer_CLI -c port=SWD -w nuttx/nuttx.bin 0x08000000 -v -hardRst
STM32_Programmer_CLI -c port=SWD -w Satellite_M0+/Com_sat/satellite.bin 0x08032000 -v -hardRst
STM32_Programmer_CLI -c port=SWD -w Ground_Station/gs_m0plus.bin 0x08032000 -v -hardRst
```

### Manual Flashing via `OpenOCD`

```bash
openocd -f interface/stlink.cfg -f target/stm32wlx.cfg \
  -c "program nuttx/nuttx.bin 0x08000000 verify reset exit"
```

> If a VS Code debug session (Cortex-Debug) is running, it holds the ST-LINK and other
> flashing tools fail to connect. Stop the debug session first.

### Old Reference Code

The earlier prototype projects are separate repositories and are not included here:
- [Dual_Core_STM32WL55_GMSK_RIngbuffer](https://github.com/PrmBRana/Dual_Core_STM32WL55_GMSK_RIngbuffer)
- [CW1_CW2_live_HK_data_Dual_core_STM32WL55JC1](https://github.com/PrmBRana/CW1_CW2_live_HK_data_Dual_core_STM32WL55JC1)
- [test_M0-](https://github.com/PrmBRana/test_M0-)

---

## 10. Serial Console & CuteCom Setup

The NuttX console is **USART1**: **PA9 = TX**, **PA10 = RX** (plus GND). Connect a 3.3 V
USB-UART adapter to these pins. The ST-LINK virtual COM port (`/dev/ttyACM0`) is wired to
LPUART1, not USART1, so the console does not appear there.

| Parameter | Value |
|:---|:---|
| **Port** | `/dev/ttyUSB0` (Linux, USB-UART adapter) |
| **Baud Rate** | **`115200 bps`** |
| **Data Bits** | `8` |
| **Stop Bits** | `1` |
| **Parity** | `None` |
| **Flow Control** | `None` |
| **Line Ending** | `CR/LF` |

### Terminal Verification
Once booted, the terminal displays:
```text
Initializing external MT25Q NOR Flash...
MT25Q JEDEC ID: Mfg=0x20, Type=0xBA, Cap=0x21
Detected Micron MT25QL01G (1 Gbit / 128 MB)
Registered /dev/hk1 (32 MB - Die 0)
Registered /dev/hk2 (32 MB - Die 0)
Registered /dev/camera (64 MB - Die 1)
[SYSTEM] Booting Cortex-M0+ (CPU2) at 0x08032000 (M4: 200KB, M0+: 56KB)...
ADS7953 ADC1 registered at /dev/adc0
ADS7953 ADC2 registered at /dev/adc1

NuttShell (NSH) NuttX-12.13.0
nsh>
```

`launcher_main` then starts the `obc_main` and `littlefs` tasks automatically (no need to
run `OBC_main` by hand). Telemetry scans and real-time M0+ radio logs will begin streaming immediately.

---

## 11. STM32F427 Mission Bus & Payload Subsystems (MSN_BUS, Camera, EPDM, ADCS)

In addition to the STM32WL55JC OBC, the satellite contains three **STM32F427VIT6** boards running **Apache NuttX RTOS** under the custom board target `stm32f427-custom` (`nuttx/boards/arm/stm32/stm32f427-custom`):

| Board | NuttX App | Board Defconfig | Entry Point | Purpose |
|:---|:---|:---|:---|:---|
| **Mission Bus / ADCS** | `apps/examples/MSN_BUS` | `stm32f427-custom:msn_bus` | `MSN_BUS_main` | OBC router, payload power switches (`PB12`/`PB13`/`PB14`), JPEG filter, onboard ADCS Gyro + Mag |
| **Camera Controller** | `apps/examples/camera_MSN2` | `stm32f427-custom:camera_msn2` | `camera_MSN2_main` | Dual OpenMV H7 (RGB + NIR) pure-UART handshake & JPEG acquisition |
| **EPDM Payload** | `apps/examples/EPDM` | `stm32f427-custom:epdm` | `EPDM_main` | 4× PNI RM3100 quad-magnetometer SPI3 bring-up, BIST, and 5 Hz binary telemetry stream |

### 11.1 End-to-End Mission Bus Architecture

All payload boards stay **powered OFF** by default to conserve power. When a ground telecommand arrives at the OBC, the OBC powers on `MSN_BUS`, completes the `"MSN"` handshake, sends the mission command, and `MSN_BUS` switches power to the requested payload and streams its data back to the OBC for LittleFS NOR flash storage.

```mermaid
graph TD
    OBC["OBC (STM32WL55JC)<br/>apps/examples/OBC_main<br/>LPUART1: PC1 TX / PC0 RX"]

    subgraph MSNBUS["MSN_BUS / ADCS Board (STM32F427VIT6 — apps/examples/MSN_BUS)"]
        M_CTRL["Mission Router & JPEG Filter<br/>UART7 (OBC) | UART8 (CAM) | UART4 (EPDM)<br/>USART2 (FTDI Debug)"]
        M_PWR["Power Switches<br/>PB12: EN_CAM<br/>PB13: EN_EPDM | PB14: OCP_EPDM"]
        M_ADCS["Onboard ADCS Sensors<br/>SPI4 (PE4 CS): Gyro<br/>SPI1 (PA4 CS): Mag"]
        M_CTRL --- M_PWR
        M_CTRL --- M_ADCS
    end

    subgraph CAMBOARD["Camera Board (STM32F427VIT6 — apps/examples/camera_MSN2)"]
        C_CTRL["Dual OpenMV Pure-UART Controller<br/>UART4 & USART6: CMD RX + JPEG Out<br/>PB4: OpenMV Power Enable<br/>USART2: FTDI Debug"]
        RGB["OpenMV H7 RGB<br/>USART3 (PD8/PD9)"]
        NIR["OpenMV H7 NIR<br/>UART7 (PE8/PE7)"]
        C_CTRL <--> RGB
        C_CTRL <--> NIR
    end

    subgraph EPDMBOARD["EPDM Board (STM32F427VIT6 — apps/examples/EPDM)"]
        E_CTRL["Quad-Mag Controller<br/>UART4: CMD + 48B Stream<br/>UART7: FTDI Diagnostics"]
        RM["4x RM3100 on SPI3 (PC10/11/12)<br/>CS: PB0/1/2/10<br/>EN: PD11/10/9/8 | DRDY: PD7/6/5/4"]
        E_CTRL <--> RM
    end

    OBC <== "115200 8N1: 'MSN' Handshake + Commands + Payload Data" ==> M_CTRL
    M_CTRL <== "PB12 Power + UART8 (PE0/PE1) <-> UART4/USART6" ==> C_CTRL
    M_CTRL <== "PB13/PB14 Power + UART4 (PA0/PA1) <-> UART4" ==> E_CTRL
```

---

### 11.2 OBC $\leftrightarrow$ MSN_BUS Handshake & Command Protocol

Communication between **OBC** (`LPUART1` `/dev/ttyS1`) and **MSN_BUS** (`UART7` `PE7/PE8`) runs at **115200 8N1 raw**:

1. **Power On**: OBC enables the Mission Bus power rail (`PC13`, `PA12` 3.3V, and `PA0` 5V for Camera; 5V stays OFF for EPDM).
2. **`"MSN"` Handshake**:
   - `MSN_BUS` boots into `ADCS_STATE_WAIT_HANDSHAKE` and echoes received bytes back on `UART7`.
   - OBC transmits `"MSN"` (`0x4D 0x53 0x4E`). When `MSN_BUS` matches `'M' -> 'S' -> 'N'`, it transitions to `ADCS_STATE_WAIT_COMMAND`.
   - OBC verifies the `"MSN"` echo and proceeds to send the mission command.
3. **Accepted Mission Commands**:

| Mission | Command Bytes from OBC | Duration / Completion | OBC NOR Flash Storage |
|:---|:---|:---|:---|
| **Camera** | `0xCA`, ASCII `"CAM"`, or 13-byte frame `53 04 CC (5E/58) (BD/BC/BE) ...` | 70 s max, or stops early after 2 complete JPEGs + 1.5 s idle (paced 3.2 KB/s + 2.5 s inter-image pause) | `/mnt/cam_rgb/capture_01.raw` & `/mnt/cam_nir/capture_02.raw` |
| **EPDM** | `0xEA`, ASCII `"EPDM"`, or 13-byte frame `53 05 ...` | 60 s continuous 5 Hz stream | `/mnt/epdm/epdm.bin` (+ `0xFF 0xD9` footer) |
| **ADCS** | ASCII `"ADCS"`, or 13-byte frame `53 03 ...` | 60 samples @ 1 Hz (60 s) | `/mnt/adcs/adcs.bin` (`"ADCS"` + 60×16 B + `0xFF 0xD9`) |

When a mission completes, `MSN_BUS` powers down the payload GPIO rail(s) and returns to `ADCS_STATE_WAIT_HANDSHAKE`.

---

### 11.3 Mission Data Flows & Packet Formats

#### A. Camera Mission (`OBC ↔ MSN_BUS ↔ camera_MSN2 ↔ OpenMV RGB & NIR`)

```mermaid
sequenceDiagram
    participant OBC as OBC (STM32WL55)
    participant MSN as MSN_BUS (UART7/UART8)
    participant CAM as camera_MSN2 (UART4/6)
    participant OMV as RGB & NIR OpenMV H7

    OBC->>MSN: "MSN"
    MSN-->>OBC: "MSN" (echo)
    OBC->>MSN: 0xCA / "CAM" / 13B 0x53 0x04 ...
    MSN->>CAM: PB12 (EN_CAM) = HIGH (200 ms boot delay)
    CAM->>OMV: PB4 (ENABLE) = HIGH
    MSN->>CAM: 0xCA (retries every 1.5 s until first RX byte)
    CAM-->>MSN: "CAM_OK\n" (filtered as non-JPEG by MSN_BUS)

    loop RGB (USART3), 2.0 s gap (2.5 s MSN_BUS pause), then NIR (UART7)
        CAM->>OMV: "SNAP" (up to 12 retries, 1.0 s each)
        OMV-->>CAM: "<size>\n" (ASCII decimal JPEG byte count)
        CAM->>OMV: "READY"
        OMV-->>CAM: Raw JPEG payload (<size> bytes over UART)
        CAM->>MSN: Aligned JPEG (FF D8 ... FF D9) on UART4 & USART6
        MSN->>OBC: JPEG-only stream (128 B chunks @ 40 ms pace from 32 KB ring buffer)
    end

    MSN->>CAM: PB12 = LOW (after 2 JPEGs + 1.5 s idle, or 70 s timeout)
```

- **`MSN_BUS` JPEG Filter**: Discards any text/noise before `0xFF 0xD8` (SOI) and after `0xFF 0xD9` (EOI) so only clean JPEG frames reach the OBC.
- **`camera_MSN2` Pure-UART Transfer**: Validates `0 < payload_size < 30000`, locates `0xFF 0xD8`, and forwards the aligned JPEG identically on both `UART4` and `USART6`.

#### B. EPDM Mission (`OBC ↔ MSN_BUS ↔ EPDM ↔ 4× RM3100`)

```mermaid
sequenceDiagram
    participant OBC as OBC (STM32WL55)
    participant MSN as MSN_BUS (UART7/UART4)
    participant EPDM as EPDM (UART4/SPI3)
    participant RM as 4x RM3100 Sensors

    OBC->>MSN: "MSN" -> "MSN" -> "EPDM" (or 0xEA)
    MSN->>EPDM: PB14 (OCP_EPDM)=HIGH, PB13 (EN_EPDM)=HIGH
    EPDM->>RM: PD8..PD11=HIGH (300 ms settle), SPI3 probe + BIST
    MSN->>EPDM: "MSN" (retries every 500 ms after 200 ms boot)
    EPDM-->>MSN: "MSN"
    MSN->>EPDM: "START\r\n"
    EPDM-->>MSN: "EPDM" (4-byte ASCII header: 45 50 44 4D)
    MSN-->>OBC: "EPDM"
    loop Every 200 ms (5 Hz) for 60 seconds
        EPDM->>RM: SPI3 POLL XYZ (CS PB0/PB1/PB2/PB10), wait DRDY (PD7..PD4)
        RM-->>EPDM: 9-byte 24-bit signed X, Y, Z counts per sensor
        EPDM-->>MSN: 48-byte Big-Endian packet (4 sensors x 3 axes x int32 x100 uT)
        MSN-->>OBC: Forwarded in 128-byte chunks on UART7
    end
    MSN->>EPDM: PB13=LOW, PB14=LOW (60 s timeout)
```

- **EPDM Binary Packet Layout (48 bytes/sample @ 5 Hz)**:
  - Sent once at start: `45 50 44 4D` (`"EPDM"`).
  - Every 200 ms: `[S1_X, S1_Y, S1_Z, S2_X, S2_Y, S2_Z, S3_X, S3_Y, S3_Z, S4_X, S4_Y, S4_Z]`, each a signed 32-bit **Big-Endian** integer representing $\mu\text{T} \times 100$ (`counts / 75 * 100`).
  - Diagnostics (`REVID`, defaults, cycle-count R/W, BIST, per-sample counts, $\mu\text{T}$, $|B|$, and DWT conversion time in $\mu\text{s}$) print continuously to `UART7`.

#### C. ADCS Mission (`OBC ↔ MSN_BUS` Onboard Sensors)

1. Upon receiving `"ADCS"` (or `53 03 ...`), `MSN_BUS` initializes **SPI4** (Gyro, CS=`PE4`, `WHO_AM_I` `0x75`) and **SPI1** (Mag, CS=`PA4`, `ID` `0x2F`).
2. Sends 4-byte header `"ADCS"` (`41 44 43 53`) on `UART7`.
3. Samples every **1 s** for **60 samples**, transmitting a **16-byte Big-Endian packet** per sample:
   `[sample_idx:u16][gx:i16][gy:i16][gz:i16][gt:i16][mx:i16][my:i16][mz:i16]` (all physical values scaled $\times 100$).
4. Finishes with 2-byte footer `0xFF 0xD9` (966 bytes total).

---

### 11.4 Peripheral & Pinout Matrix (`stm32f427-custom`)

All UARTs run at **115200 8N1** and all SPI buses run in **Mode 0 (CPOL=0, CPHA=0), 8-bit, MSB-first, ≤ 1 MHz**. Each app dynamically resolves its `/dev/ttySx` device nodes from `<nuttx/config.h>` to match `stm32_serial.c`.

#### EPDM (`stm32f427-custom:epdm`)
| Peripheral | Pins | Config | Role |
|:---|:---|:---|:---|
| `UART4` | `PA0` TX, `PA1` RX | `CONFIG_STM32_UART4=y` | MSN_BUS handshake & 48 B telemetry |
| `UART7` | `PE8` TX, `PE7` RX | `CONFIG_STM32_UART7=y`, `CONFIG_UART7_SERIAL_CONSOLE=y` | FTDI diagnostics console |
| `SPI3` | `PC10` SCK, `PC11` MISO, `PC12` MOSI | `CONFIG_STM32_SPI3=y`, `CONFIG_SPI=y` | 4× RM3100 shared bus |
| GPIOs | CS: `PB0/1/2/10`, EN: `PD11/10/9/8`, DRDY: `PD7/6/5/4` | Configured in `mag_test.c` | Per-sensor CS, rail enable, DRDY |

> [!IMPORTANT]
> Keep **`USART3` disabled** on the EPDM board (`PD8`/`PD9` are used as RM3100 rail enable GPIOs `EN4`/`EN3`). Also keep `CONFIG_LIBM=y` and `CONFIG_SERIAL_TERMIOS=y` enabled.

#### MSN_BUS (`stm32f427-custom:msn_bus`)
| Peripheral | Pins | Config | Role |
|:---|:---|:---|:---|
| `USART2` | `PA2` TX, `PA3` RX | `CONFIG_STM32_USART2=y`, `CONFIG_USART2_SERIAL_CONSOLE=y` | FTDI debug console |
| `UART7` | `PE8` TX, `PE7` RX | `CONFIG_STM32_UART7=y` (`RX=1024`, `TX=2048`) | OBC command & data link |
| `UART8` | `PE1` TX, `PE0` RX | `CONFIG_STM32_UART8=y` (`RX=4096`) | Camera board link |
| `UART4` | `PA0` TX, `PA1` RX | `CONFIG_STM32_UART4=y` (`RX=2048`) | EPDM board link |
| `SPI1` | `PA5` SCK, `PA6` MISO, `PA7` MOSI (`PA4` CS) | `CONFIG_STM32_SPI1=y`, `CONFIG_SPI=y` | ADCS Magnetometer |
| `SPI3` | `PC10` SCK, `PC11` MISO, `PC12` MOSI (`PA15` CS) | `CONFIG_STM32_SPI3=y`, `CONFIG_MTD_M25P=y`, `CONFIG_FS_LITTLEFS=y` | FM-2 Backup MT25QL01G Flash (128 MB, 11 partitions) |
| `SPI4` | `PE2` SCK, `PE5` MISO, `PE6` MOSI (`PE4` CS) | `CONFIG_STM32_SPI4=y`, `CONFIG_SPI=y` | ADCS Gyroscope |
| GPIOs | `PB12` (`EN_CAM`), `PB13` (`EN_EPDM`), `PB14` (`OCP_EPDM`) | Configured in `MSN_BUS_main.c` | Payload power & OCP enables |

#### Camera Board (`stm32f427-custom:camera_msn2`)
| Peripheral | Pins | Config | Role |
|:---|:---|:---|:---|
| `USART2` | `PA2` TX, `PA3` RX | `CONFIG_STM32_USART2=y`, `CONFIG_USART2_SERIAL_CONSOLE=y` | FTDI debug terminal |
| `USART3` | `PD8` TX, `PD9` RX | `CONFIG_STM32_USART3=y` (`RX=4096`) | RGB OpenMV handshake + JPEG RX |
| `UART7` | `PE8` TX, `PE7` RX | `CONFIG_STM32_UART7=y` (`RX=4096`) | NIR OpenMV handshake + JPEG RX |
| `UART4` | `PA0` TX, `PA1` RX | `CONFIG_STM32_UART4=y` (`TX=2048`) | CMD RX & Raw JPEG Out 1 |
| `USART6` | `PC6` TX, `PC7` RX | `CONFIG_STM32_USART6=y` (`TX=2048`) | CMD RX & Raw JPEG Out 2 |
| GPIOs | `PB4` (`ENABLE`), `PC9` (`SPI3_CS`), `PE3` (`SPI4_CS`) | Configured in `camera_MSN2.c` (`JTAG_SW_ENABLE=y`) | OpenMV power HIGH & idle CS HIGH |

---

### 11.5 Building and Flashing the STM32F427 Boards

> [!WARNING]
> Do **not** use the top-level `make flash_M4` for STM32F427 boards — `make flash_M4` is exclusively for the STM32WL55JC OBC.

#### Build (`nuttx/nuttx.bin` & `nuttx/nuttx.hex`)

```bash
cd nuttx

# 1. EPDM board (Flash: ~91 KB, SRAM: ~7 KB)
make distclean && ./tools/configure.sh -l stm32f427-custom:epdm && make -j$(nproc)

# 2. MSN_BUS / ADCS board (Flash: ~94 KB, SRAM: ~35 KB)
make distclean && ./tools/configure.sh -l stm32f427-custom:msn_bus && make -j$(nproc)

# 3. Camera board (Flash: ~85 KB, SRAM: ~50 KB)
make distclean && ./tools/configure.sh -l stm32f427-custom:camera_msn2 && make -j$(nproc)
```

#### Flash via ST-LINK (choose any tool)

```bash
# Option 1: st-flash
st-flash --reset write nuttx.bin 0x08000000

# Option 2: OpenOCD
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
  -c "program nuttx.bin 0x08000000 verify reset exit"

# Option 3: STM32_Programmer_CLI
STM32_Programmer_CLI -c port=SWD -w nuttx.bin 0x08000000 -v -rst
```

*(After flashing STM32F427 boards, restore the OBC config before running top-level `make` for STM32WL55JC: `make -C nuttx distclean && make configure_m4`.)*

---

## 12. Redundant Flash (FM-1 / FM-2), Reservation (`RSV_Table` + `Seek_Pointer`), & 3x/24h Antenna Deployment

### 12.1 ADCS / Mission Bus SPI3 Backup Flash (FM-2)
- At boot (`stm32_bringup.c`), `MSN_BUS / ADCS` reads the **JEDEC ID (`0x9F`)** directly on **SPI3 (`PC10/PC11/PC12`, `CS=PA15`)** (`0x20 0xBA/BB 0x21` = Micron MT25QL01G 128 MB), and registers the **same 11 LittleFS partitions** as the OBC (`/dev/hk1` .. `/dev/seek_ptr`).
- Whenever **ADCS**, **Camera (RGB/NIR)**, or **EPDM** runs, `MSN_BUS` (and `apps/examples/ADCS`) stores the captured data locally in **FM-2 (SPI3)** and streams it to the OBC for **FM-1** storage.

### 12.2 FM-1 (OBC) vs FM-2 (ADCS SPI3) Command Table
| Partition | Base Addr | Size | FM-1 Erase | FM-2 Erase | FM-2 Copy (`OBC→ADCS`) | FM-2 Download |
|:---|:---|:---|:---|:---|:---|:---|
| `HK_1` | `0x00000000` | 32 MB | `53 01 1E D1 F3` | `53 01 1E D3 F3` | `53 01 1C D3 F3` | `53 01 1D D3 F3` |
| `HK_2` | `0x02000000` | 32 MB | `53 01 1E D1 FA` | `53 01 1E D3 FA` | `53 01 1C D3 FA` | `53 01 1D D3 FA` |
| `FLAG` (`Imp_Flags`) | `0x07A00000` | 2 MB | `53 01 1E D1 F1` | `53 01 1E D3 F1` | `53 01 1C D3 F1` | `53 01 1D D3 F1` |
| `RSV_Table` | `0x07800000` | 2 MB | `53 01 1E D1 F4` | `53 01 1E D3 F4` | `53 01 1C D3 F4` | `53 01 1D D3 F4` |
| `Seek_Ptr` | `0x07E00000` | 2 MB | `53 01 1E D1 F0` | `53 01 1E D3 F0` | `53 01 1C D3 F0` | `53 01 1D D3 F0` |
| `CAM_NIR` | `0x05800000` | 16 MB | `53 01 1E D2 F5` | `53 01 1E D4 F5` | Auto Dual Storage | `53 01 1D D4 F6` |
| `CAM_RGB` | `0x04800000` | 16 MB | `53 01 1E D2 F6` | `53 01 1E D4 F6` | Auto Dual Storage | `53 01 1D D4 F5` |
| `EPDM` | `0x06800000` | 8 MB | `53 01 1E D2 F7` | `53 01 1E D4 F7` | Auto Dual Storage | `53 01 1D D4 F7` |
| `ADCS` | `0x04000000` | 8 MB | `53 01 1E D2 F8` | `53 01 1E D4 F8` | Auto Dual Storage | `53 01 1D D4 F8` |
| `DP-M` | `0x07000000` | 8 MB | `53 01 1E D2 FB` | `53 01 1E D4 FB` | — | — |

### 12.3 Reservation (`RSV_Table`) & `Seek_Pointer`
- For **Camera (`04`)**, **ADCS (`03`)**, and **EPDM (`05`)** mission commands, the last 4 bytes (`[9..12]`, Big-Endian `uint32`) specify the delay in seconds:
  - `00 00 00 00` → execute immediately.
  - `> 0` (e.g., `00 00 00 3C` = 60 s) → queued in `/mnt/rsv_table/rsv.bin` in FIFO arrival order (1st received = priority 1).
- `/mnt/seek_ptr/seek.bin` stores `read_index` / `read_offset`. When an entry becomes due, the OBC **advances `Seek_Pointer` first** and then runs the mission, preventing old commands from ever re-running across reboots.

### 12.4 Antenna Deployment (3 Attempts Every 24 Hours)
- While `ANT_FLAG == 0`, each boot waits 30 minutes (`ANT_DEPLOY_WAIT_SEC`), fires `PA8` (`EN_UNREG`) + `PA15` (`BURNER`) for 10 seconds, and increments `ant_deploy_count`.
- `SAT_STATUS_ANT_DEPLOYED` (`ANT_FLAG = 1`) is **only set once `ant_deploy_count >= 3`** (after 3 daily 24-hour reset cycles).
# ADCS_MSN_BUS_Reservation_Table_Antenna
# Slippers2Sat_Version2_OBC_COM_EPDM_ADCS_CAM
# Cubus_Version2.1
