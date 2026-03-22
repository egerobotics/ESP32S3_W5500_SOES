# ESP32S3_W5500_SOES

ESP32-S3 based EtherCAT slave using W5500 SPI Ethernet and SOES (Simple Open EtherCAT Slave).

Software ESC emulation - no dedicated EtherCAT slave controller chip required.

## Features

- Software EtherCAT Slave Controller (ESC) emulation over W5500
- SOES (Simple Open EtherCAT Slave) stack integration
- 3x Digital Inputs (virtual, controllable via UART1)
- 3x Digital Outputs (GPIO + UART1 status reporting)
- CoE (CANopen over EtherCAT) support
- EEPROM (SII) emulation in RAM
- ESI XML file for TwinCAT included
- Works with TwinCAT 3 and other EtherCAT masters

## Pin Assignment

| Function | GPIO |
|----------|------|
| W5500 MOSI | 11 |
| W5500 MISO | 13 |
| W5500 CLK | 12 |
| W5500 CS | 10 |
| W5500 INT | 14 |
| W5500 RST | 15 |
| UART1 TX | 17 |
| UART1 RX | 18 |
| DIN1 | 1 (input, pull-up) |
| DIN2 | 2 (input, pull-up) |
| DIN3 | 4 (input, pull-up) |
| DOUT1 | 5 (output) |
| DOUT2 | 6 (output) |
| DOUT3 | 7 (output) |

## Prerequisites

- ESP-IDF v5.3.x
- ESP32-S3 board with W5500 Ethernet module
- Enable W5500 in menuconfig: `Component config > Ethernet > Support SPI to Ethernet Module > Use W5500`

## Build

```bash
# Clone SOES into components
cd components/soes
git clone https://github.com/OpenEtherCATsociety/SOES.git soes_src
cd ../..

# Build and flash
idf.py set-target esp32s3
idf.py build
idf.py -p COM14 flash monitor
```

## TwinCAT Setup

1. Copy `ESP32S3_SOES.xml` to `C:\TwinCAT\3.1\Config\Io\EtherCAT\`
2. Reload device descriptions in TwinCAT
3. Scan for devices - should find "ESP32S3_SOES_W5500"
4. Connect directly (no switch) between TwinCAT NIC and W5500

## UART1 Interface (115200 8N1)

**Inputs (UART to TwinCAT):**
- Send `1` to toggle DIN1
- Send `2` to toggle DIN2
- Send `3` to toggle DIN3

**Outputs (TwinCAT to UART):**
- Receives `DO:xyz` when DOUT values change (x/y/z = 0 or 1)

## EtherCAT Objects

| Index | Name | Type |
|-------|------|------|
| 0x6000:01 | DIN1 | TxPDO (Slave to Master) |
| 0x6000:02 | DIN2 | TxPDO |
| 0x6000:03 | DIN3 | TxPDO |
| 0x7000:01 | DOUT1 | RxPDO (Master to Slave) |
| 0x7000:02 | DOUT2 | RxPDO |
| 0x7000:03 | DOUT3 | RxPDO |

## Architecture

This project implements a software EtherCAT Slave Controller (ESC) that:
- Receives raw EtherCAT frames (EtherType 0x88A4) via W5500
- Processes EtherCAT datagrams (APRD/APWR/FPRD/FPWR/BRD/BWR/LRW etc.)
- Maintains ESC register space in RAM (16KB)
- Handles FMMU logical-to-physical address mapping with read/write type awareness
- Emulates EEPROM (SII) for slave identification
- Integrates with SOES for state machine, CoE, and PDO handling

## License

SOES is licensed under GPLv2. Application code is provided as-is.
