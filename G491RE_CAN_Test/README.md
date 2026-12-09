# Nucleo-G491RE CAN test node

Second CAN node for testing the SDL PDB board's CAN (250 kbit/s, 87.5 %).

It prints every frame it receives (and toggles LD2), echoes every standard
frame back with ID + 1, and sends `0x200` with a 4-byte counter every 500 ms.
Terminal keys on the Nucleo's ST-Link COM port (115200): `h` help, `s` send
`0x201`, `e` echo on/off, `p` periodic on/off, `c` status, `r` restart FDCAN.

## Wiring

The Nucleo has no CAN transceiver. Use a 3.3 V module (SN65HVD230, TJA1051T/3, ...):

| Nucleo | Transceiver | Bus |
|---|---|---|
| PA12 (FDCAN1_TX) | TXD / D | |
| PA11 (FDCAN1_RX) | RXD / R | |
| 3V3, GND | VCC, GND | |
| | CANH, CANL | to PDB CANH, CANL |
| GND | | to PDB GND |

120 ohm across CANH/CANL at each end of the bus (about 60 ohm measured with power off).

## Creating the CubeMX project (once)

1. STM32CubeMX → New Project → **Board Selector** → `NUCLEO-G491RE` → Start Project →
   "Initialize all peripherals with their default mode?" **Yes**.
2. Connectivity → **FDCAN1** → Activated. Make sure the pins are **PA11 = FDCAN1_RX**
   and **PA12 = FDCAN1_TX** (click the pin in the pinout to change it).
   Parameters: Frame Format Classic, Mode Normal, Auto Retransmission Enable,
   Std Filters Nbr 1. The bit timing is computed by the code at start-up from the
   real FDCAN clock, so the Nominal fields don't matter here.
3. Project Manager: Project Name **G491RE_CAN_Test**, Project Location
   **C:\Code\TM\SDL_PDB_Fall_2026**, Toolchain/IDE **CMake**. Generate Code.

Then these go in (already done if Claude did it):

- `Core/Src/main.c`: `#include "can_test.h"` in USER CODE Includes,
  `can_test_init();` in USER CODE 2, `can_test_loop();` in USER CODE 3.
- `CMakeLists.txt` (root): `App/src/can_test.c` and `App/src/hwt_can.c` in
  target_sources, `App/inc` in target_include_directories.

`App/src/hwt_can.c` is a copy of the PDB's `STM/App/portable/src/hwt_can.c`
(bit-timing maths and frame formatting).

## Build and flash

`flash` in this folder (same script as the PDB: builds with CMake, flashes over the Nucleo's ST-Link).

## Test with the PDB

1. PDB terminal: `can selftest` → PASS (PDB alone).
2. PDB: `can mon on` → `RX 200 [4] 00 00 00 01`, `... 02`, ... every 500 ms.
3. PDB: `can send 123 01 02` → Nucleo prints `RX 123 [2] 01 02` and echoes;
   PDB prints `RX 124 [2] 01 02`.
4. Nucleo: `s` → PDB prints `RX 201 [8] 11 22 33 44 55 66 77 88`.
5. `can` on the PDB / `c` on the Nucleo: no errors, TEC/REC 0.
