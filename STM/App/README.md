# GLV board hardware test firmware

A UART terminal for bench-testing the GLV control board: drive every output,
watch every input live, and confirm that flashing worked.

Terminal: **USART3, PD8 TX / PD9 RX → ST-Link VCP (J6 pins 13/14), 115200 8N1**.
Use any serial terminal (PuTTY, Tera Term, VS Code Serial Monitor, `screen`).
Local echo off; send CR or CRLF on Enter.

## Layout

```
App/
  portable/            no HAL, compiles on a PC, unit tested
    inc/hwt_board.h    list of outputs/inputs (names, pins, divider ratios)
    inc/hwt_port.h     the ONLY interface to hardware (struct of function pointers)
    inc/hwt_cli.h      command parser, line editor, live display state
    inc/hwt_conv.h     ADC->volts, Hz formatting, CRC-32, frequency tracker
    src/*.c
  hw/                  STM32H723 / HAL only
    src/hw_board.c     pin map, ADC reads, input capture, AIR+ PWM, IWDG, fail-safe
    src/hw_uart.c      USART3 RX interrupt + ring buffer, blocking TX
    src/app_main.c     glue: app_init() / app_loop()
test/                  host unit tests for App/portable (fake hwt_port_t)
```

CubeMX files are only touched inside `USER CODE` blocks:

- `Core/Src/main.c`: includes, `app_init()` in USER CODE 2, `app_loop()` in USER CODE 3, `hw_safe_state()` in `Error_Handler`.
- `Core/Src/stm32h7xx_it.c`: `hw_safe_state()` at the top of NMI/HardFault/MemManage/BusFault/UsageFault.
- `CMakeLists.txt` (root, CubeMX writes it only once): App sources and include dirs added in the "user" sections.

Regenerating from the .ioc keeps all of this.

## Commands

| command | what it does |
|---|---|
| `help` / `?` | command list |
| `status` / `s` | every output and input once (analog shows volts, pin volts, raw counts) |
| `set <out> on\|off` | drive an output (`1/0`, `high/low` also work; outputs can be given by index) |
| `toggle <out>` / `t <out>` | flip an output |
| `off` | everything off, AIR+ and pump included |
| `pwm <out> <duty%> [hz]` | PWM outputs (pump): e.g. `pwm pump 30 1000`. `set pump on` = 100 %, `off` = pin low |
| `show <in\|group> ...` | toggle live display; groups `all none digital analog freq outputs` |
| `show` | what is being displayed |
| `rate <ms>` | live display period, 50 to 10000 ms (default 500) |
| `list` | names, pins and nets |
| `info` | build date/time, image CRC-32, sysclk, reset cause, chip UID |
| `reset` | outputs off, then software reset |
| `can` | CAN status: bit rate, sample point, error state, TEC/REC, last error, counters |
| `can send <id> [bytes]` | send one frame, hex: `can send 123 01 02 FF`. IDs above 7FF or ending in `x` are extended |
| `can every <ms> <id> [bytes]` | send repeatedly; with no bytes, bytes 0-3 are a counter. `can every off` stops |
| `can mon [on\|off]` | print received frames as they arrive |
| `can selftest` | internal loopback: proves FDCAN + clock without any wiring |
| `can selftest ext` | external loopback: the frame also goes out on the bus, no ACK needed |
| `can reset` | restart FDCAN (recovers from bus-off) |
| Ctrl-C | stop live displays, CAN monitor and CAN repeat |

Live lines are held back while you are typing, so the prompt doesn't get mangled.

Outputs: `air mc extra rtds tssir tssig lamp prechflt pump`
Inputs: `vsb tsms canimd amsbots imdflt amsflt` (digital), `glvbat glvpwr an1 an2 temp` (analog),
`prech1 prech2` (frequency).

Example:

```
> show glvbat vsb prech1
> rate 200
> set mc on
> set air on          <- asks for confirmation
> set air on          <- AIR+ charge pump now running at 10 kHz
> off
```

### AIR+ safety

AIR+ (PA5 / TIM8_CH1N) feeds the AC-coupled charge pump. The firmware never
holds the pin static: when AIR+ is off, PA5 is reconfigured as a GPIO driven
low. `app_loop()` checks every pass that if the pin is in timer mode, TIM8 is
really running; otherwise AIR+ is forced off and `info` counts an "air fault".
Faults, `Error_Handler` and resets all call `hw_safe_state()`. The IWDG (about 1 s)
resets the board if the loop stalls; it is frozen while a debugger halts the core.

### CAN test

FDCAN1 on PD0 (RX) / PD1 (TX) through the TCAN332, 250 kbit/s, 87.5 % sample
point, same as Control_Board. All received frames (standard and extended) are
accepted. If the .ioc bit timing does not give 250 kbit/s, the code replaces it
at start-up and `can` says so.

1. `info` should say `from HSE 24 MHz`. If it says `HSI (HSE did NOT start...)`,
   the 24 MHz oscillator (Y1) isn't running; CAN still works but on the less
   accurate internal clock.
2. `can` should show `250000 bit/s, sample point 87.5 %`.
3. `can selftest` should PASS. This needs no wiring.
4. Wire the second node: CANH-CANH, CANL-CANL, GND-GND. With power off, the
   resistance between CANH and CANL should read about 60 ohm (120 ohm at each end).
5. `can mon on`, then watch for frames from the other node.
6. `can send 123 01 02`. Then `can` should show `1 sent` and no errors.
   `last error: ack (nobody acknowledged)` means the other node isn't on the
   bus at 250 kbit/s, or CANH/CANL are swapped, or the bus isn't terminated.

### Clock

`hw_clock_init()` (called in USER CODE Init, before the generated SystemClock_Config) runs the chip from the 24 MHz
MEMS oscillator on PH0 (HSE bypass): SYSCLK 200 MHz, FDCAN 40 MHz, ADC 40 MHz.
If the oscillator doesn't start it falls back to HSI with the same frequencies,
and `info` shows which one is in use. On HSE the clock security system is on:
if the oscillator dies while running, the board goes to the safe state and the
watchdog reboots it.

### Checking a flash

`info` prints the build time stamp and a CRC-32 of the flashed image, and the
banner prints both at boot. Rebuild, flash, and check that the time stamp changed.
`reset` plus the reset cause (`SW`, `PIN`, `POR`, `IWDG`) shows that the board reboots cleanly.

## Building

Build and flash in one step (double-click or run from a terminal in the `STM` folder):

```
flash            build Debug, flash over the ST-Link, verify, run
flash release    same with the Release build
flash nobuild    re-flash the last Debug build
```

`flash.cmd` needs STM32CubeCLT. It finds it in `C:\ST\STM32CubeCLT*`, on PATH, or where the
`CUBECLT` environment variable points. Output: `build/Debug/SDL_PDB_Fall2026.elf`.

Build only:

```
cmake --preset Debug
cmake --build build/Debug
```

Unit tests (PC compiler, e.g. MinGW gcc or MSVC; no ARM toolchain needed):

```
cmake -S test -B build-test
cmake --build build-test
ctest --test-dir build-test --output-on-failure
```

## .ioc items to fix (the code works around these at runtime for now)

1. ~~PE6 IMD Fault Sense missing~~ (added in the .ioc). `hw_board_init()` still configures it, which is harmless.
2. **PC2_C (AMS Fault Sense)** is the analog-switch pad. The GPIO only sees it with the PC2 switch closed. `hw_board_init()` calls `HAL_SYSCFG_AnalogSwitchConfig(SYSCFG_SWITCH_PC2, CLOSE)`.
3. **ADC1:** the kernel clock is 96 MHz with the prescaler at /1, which is above the H723 ADC limit. Sampling is 1.5 cycles (too short for the 10k/2.2k dividers), and only INP9 has a rank. The test code re-inits with /4, DR mode and 64.5-cycle sampling, and polls one channel at a time. For the real firmware, set a 5-rank scan with DMA in CubeMX.
4. **TIM8 (AIR+):** PSC 0 / ARR 65535 gives about 3 kHz at 0 % duty. The code sets 10 kHz / 50 % at start. Suggest ARR 19999 and Pulse 10000 in the .ioc.
5. **NVIC:** USART3 and TIM2 interrupts are off in the .ioc, so their IRQ handlers live in `App/hw`. If you tick them in CubeMX, delete the handlers in `hw_uart.c` / `hw_board.c` or the link fails with duplicate symbols.
6. **IWDG** is not in the .ioc; it runs at register level from `hw_iwdg_start()`.
7. **FDCAN1** timing (prescaler 16, seg1 1, seg2 1) is not usable on a real bus. It isn't used here; fix it before CAN work.
8. **Clock:** set the .ioc to HSE bypass (see the CAN/clock section of the thread). The
   code switches to HSE at run time either way, but the PLL2 values in the .ioc must be
   DIVM2 3 / DIVN2 30 / DIVP2 6 or the ADC clock setup can fail before the code runs.

## Assumptions to confirm

- **Pump(Backup), PC12:** PWM output on TIM15_CH1 (changed in the .ioc). Default 1 kHz. Off means the pin is driven low; if the pump treats low as "run", tell the firmware owner.
- **Pre-CH Fault, PA7:** treated as an output (drives LED D22), as in the .ioc.
- **Temp, PB1:** shown as pin volts. There is no scaling yet because the sensor isn't known.
- Analog scaling assumes 10k over 2.2k (Vin = Vpin × 12.2/2.2) and VREF+ = 3.300 V.
