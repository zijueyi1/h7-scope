# h7_scope

[![CI](https://github.com/zijueyi1/h7-scope/actions/workflows/ci.yml/badge.svg)](https://github.com/zijueyi1/h7-scope/actions/workflows/ci.yml)

A single-channel digital oscilloscope on an STM32H753ZI: a 16-bit ADC sampling
through DMA into AXI SRAM, a 1024-point real FFT over CMSIS-DSP, and a fixed
length binary frame stream out of USB CDC. 15 hand-written source files (`7` `.c`
and `8` `.h`, 728 lines in `src/`), plus host protocol, frame, USB TX, and DSP
tests, built with CMake against an `arm-none-eabi` toolchain.

```
FLASH used   126 392 B  (6.03 % of 2 MB; text + data = 126 380 B + 12 B alignment)
RAM_D1 used   89 416 B  (17.05 % of 512 KB linker span; data + bss = 81 568 B / 15.56 %)
.text         46 932 B
.rodata       78 424 B  (nearly all CMSIS-DSP twiddle and bit-reversal tables)
```

## Why this exists

The interesting part is not the oscilloscope. It is the STM32H7 trap the
oscilloscope happens to need:

**DMA writes to AXI SRAM and the Cortex-M7 D-Cache are not coherent.**

A naive capture pipeline reads stale samples and shows a waveform that is a copy
of the past. Nothing complains: not the build, not the linker output, not the
debugger. The fix is a section attribute (`src/capture/acq_dma.c`), a forked
linker script (`ld/STM32H753ZITX_FLASH.ld`), and an MPU region configured before
`SCB_EnableDCache()` (`src/mem/mem_guard.c`) that all have to agree — and none
of the three can see the other two (`docs/modules.md`, `docs/BUILD-NOTES.md` §3).

The task pipeline (`src/tasks/app_tasks.c`) runs `task_capture`, `task_dsp`, and
`task_idle` at equal `osPriorityNormal` with a bounded `osMessageQueuePut()`
timeout (`kCapturePutTimeoutTicks = 10U`) so rapid DMA wakeups yield to DSP
under backpressure instead of starving snapshot updates.

## Build and host tests

```sh
export PATH="$HOME/opt/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$PATH"
cmake --preset release
cmake --build --preset release
arm-none-eabi-size build/release/h7_scope.elf
```

`release` is `-Os -DNDEBUG`. Every size number in this repository is measured on
that preset, and `docs/flash-budget.md` records the raw `arm-none-eabi-size` and
linker output behind each one. The toolchain must ship newlib — Homebrew's
bare `arm-none-eabi-gcc` fails on `<stdint.h>` (`docs/BUILD-NOTES.md` §1).

STM32CubeMX is not needed to build: the generated tree is committed, so a fresh
clone configures and links without the vendor GUI. `tools/regenerate.sh` pins the
CubeMX version (`6.17.0` / `STM32Cube FW_H7 V1.13.0`) for regenerating from
`gen/app/h7_scope.ioc`.

Host-side verification runs without target hardware:

```sh
sh tests/host/run.sh          # 10 proto + 29 frame + 80 USB TX + 26 DSP checks + ELF placement
./tests/host/check_config.sh  # target flags, defines, link options, 15 include paths, ARM_CM4F port
```

`tests/host/run.sh` compiles `tests/host/test_proto.c` with `src/proto/crc16.c`
(no stubs), `tests/host/test_frame.c` with `src/proto/frame.c` and
`src/proto/crc16.c`, `tests/host/test_usb_tx.c` with `src/link/usb_tx.c`, and
`tests/host/test_dsp.c` with `src/dsp/dsp_fft.c` (using minimal stubs in
`tests/host/stubs/`), then inspects `build/release/h7_scope.elf` to assert that
`.adc_buffer` is `NOBITS` spanning `0x24002000..0x24004000`.

## Layout

```
CMakeLists.txt              one firmware image, one configure tree
CMakePresets.json           debug (O0 -g3) and release (Os -DNDEBUG)
cmake/
  toolchain-arm-none-eabi.cmake   cortex-m7, fpv5-d16, hard float
  gen_app.cmake                   hand-maintained manifest of generated and app sources
ld/
  STM32H753ZITX_FLASH.ld          forked linker script placing .adc_buffer on 8 KB
src/                        hand written: capture, dsp, proto, link, tasks, mem
  capture/acq_dma.c           owns the DMA buffer and its .adc_buffer section
  dsp/dsp_fft.c               owns Hann window, RFFT, bin-1..511 peak, snapshots
  proto/frame.c, crc16.c      owns the 6 167 B wire format and CRC-16/CCITT-FALSE
  link/usb_tx.c               owns the non-blocking accept-or-drop USB transmit path
  mem/mem_guard.c             owns MPU region 0 over [_sadc_buffer, +8 KB)
  tasks/app_tasks.c           the three osPriorityNormal tasks, queue, semaphore
  include/                    eight flat module and protocol headers
gen/app/                    STM32CubeMX output (.ioc, startup, clock tree, USB CDC)
hal_gen/drivers/            CMSIS, STM32H7 HAL, Nucleo BSP, prebuilt CMSIS-DSP archive
third_party/freertos/       FreeRTOS + CMSIS-RTOS2 wrapper
tests/host/                 host protocol, frame, USB TX, and DSP tests, ELF placement, config checks
docs/                       build notes, size budget, module map, design Q&A
tools/                      CubeMX regeneration script
```

The cut follows the data path, not the call graph: each module owns exactly the
data that crosses one hardware or protocol boundary (`docs/modules.md`).

## Design notes worth reading

- **8 KB, not 4 KB.** The ADC buffer is 4 096 16-bit samples and must start on
  an 8 KB boundary; moving `ALIGN(8192)` to the section placement attribute
  reclaimed 7 840 B of `.bss` (`docs/flash-budget.md` §3).
- **Three lengths for one signal** — 4 096 / 2 048 / 1 024 (`docs/design-qa.md` Q2).
- **Bin 0 vs bin 1 in the FFT peak search.** `arm_rfft_fast_f32` packs DC and
  Nyquist into bin 0 (`mag[0]`), while bin 1 is the lowest AC bin (`fs / 1024`);
  `dsp_process()` searches `1 .. kMagBins - 1` under a Hann window (`tests/host/test_dsp.c`).
- **The frame period is a fixed 33 ms**, not driven by chunk arrival
  (`docs/design-qa.md` Q6).
- **`-u _printf_float` and `-flto` are both left out**, each with a measured
  rationale (`docs/design-qa.md` Q7, `docs/flash-budget.md` §4).

## Documentation

- `docs/BUILD-NOTES.md` — toolchain, compiler/linker flags, `.adc_buffer` ELF checks, CubeIDE `.cproject` reconciliation.
- `docs/flash-budget.md` — `arm-none-eabi-size` breakdown, linker section map, 7 840 B `.adc_buffer` alignment fix, per-step size record.
- `docs/modules.md` — module boundaries along the data path and generated `main.c` boundary.
- `docs/generated-code.md` — editing rules for `gen/app/`, `hal_gen/`, `third_party/`, and `tools/regenerate.sh`.
- `docs/design-qa.md` — nine design trade-offs verified against the source and ELF, plus open measurements.

## What is not here

No trigger modes beyond free-run, no second channel, and no desktop viewer or
pre-captured waveform screenshots (`docs/BUILD-NOTES.md` §7). The wire format is
defined in `src/include/frame.h` and `src/include/scope_config.h`.

## License

MIT for the hand-written sources in `src/`, the build description, and the
documentation; see `LICENSE`. Third-party components under `gen/`, `hal_gen/`, and
`third_party/` keep their own terms, listed in `NOTICE`.
