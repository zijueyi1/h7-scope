# Build notes

This file records what the build actually does on this tree, verified with the
toolchain rather than assumed. Numbers here come from `arm-none-eabi-size` and
`arm-none-eabi-objdump` on the release preset.

## 1. Toolchain

| item | value |
|---|---|
| compiler | `arm-none-eabi-gcc 14.2.1 20241119` (Arm GNU Toolchain 14.2.Rel1) |
| location | `~/opt/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin` |
| CMake | 4.4.5, Ninja 1.13.2 |
| target | `-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard` |

**newlib is required.** The Homebrew `arm-none-eabi-gcc` (16.2.0) ships without
newlib and fails on the first `<stdint.h>`. Put the toolchain above on `PATH`.

```sh
export PATH="$HOME/opt/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$PATH"
cmake --preset release
cmake --build --preset release
```

## 2. Compile and link decisions

| decision | value | why |
|---|---|---|
| CPU/FPU | `cortex-m7`, `fpv5-d16`, `hard` | STM32H753ZI has the double precision FPU. Mismatching this vs. the prebuilt CMSIS-DSP archive (`libarm_cortexM7lfdp_math.a`) links the wrong variant of every DSP object. |
| optimisation | `-Os -DNDEBUG` (`MinSizeRel`) | The shipped preset. `release` maps to `MinSizeRel` so the name in the presets file and the flags agree. |
| dead code | `-ffunction-sections -fdata-sections` + `-Wl,--gc-sections` | The HAL is compiled per module, not per function; without this the unused parts of every enabled module stay in Flash. |
| libc | `--specs=nano.specs` | newlib-nano. |
| syscalls | `--specs=nosys.specs` **and** the tree's own `syscalls.c`/`sysmem.c` | The generated files provide strong `_write`, `_sbrk`, `_close`, `_fstat` and friends; libnosys provides the weak fallbacks for the rest. Linking only nosys would drop the heap wiring `_sbrk` does against `_end`. |
| linker script | `ld/STM32H753ZITX_FLASH.ld` | Our copy of the CubeMX script, with one hunk changed so `.adc_buffer` is placed at an 8 KB boundary instead of merely aligned inside its own body. §3 explains why that is worth a fork and `docs/flash-budget.md` §3 quantifies it (7 840 B). A `LINK_DEPENDS` entry, so editing it relinks. |
| map file | `build/<preset>/h7_scope.map` | Per-object sizes for the budget file. |
| output | `build/<preset>/h7_scope.elf` + `.hex` + `.bin` | Flat in the preset directory; `arm-none-eabi-size build/release/h7_scope.elf`. |

`--print-memory-usage` is on, so every link prints the region usage the linker
script enforces. That is the number to watch; `arm-none-eabi-size` is what the
ledger records.

## 3. `.adc_buffer`: the part that must not break

This is the technical core of the project and the one thing a memory-layout edit
is most likely to break. The mechanism has three cooperating pieces:

1. `src/capture/acq_dma.c` declares the DMA target with an explicit section
   and alignment:

   ```c
   __attribute__((section(".adc_buffer"), aligned(32)))
   static uint16_t adc_buf[kAdcBufferSize];
   ```

2. `ld/STM32H753ZITX_FLASH.ld` gives that section its own output section,
   marked `NOLOAD`, aligned to 8 KB at placement, and exports `_sadc_buffer` /
   `_eadc_buffer`:

   ```
   .adc_buffer (NOLOAD) : ALIGN(8192)
   {
     _sadc_buffer = .;
     KEEP(*(.adc_buffer))
     . = ALIGN(8192);
     _eadc_buffer = .;
   } >RAM_D1
   ```

3. `mem_guard_init()` (`src/mem/mem_guard.c`) configures MPU region 0 over
   `[_sadc_buffer, +8 KB)` as **non-cacheable, shareable, bufferable**, before
   `SCB_EnableDCache()` runs in `main()`.

`NOLOAD` is what makes this correct rather than merely plausible: the array is
never initialised, so no startup code memcpy's zeros into it, and it occupies no
Flash. `ALIGN(8192)` is not about the 32-byte cache line (that is what
`aligned(32)` on the declaration is for); it is so the whole 8 KB buffer sits on
an 8 KB boundary and therefore inside a single MPU region that no other object
shares.

### How to verify it, from the ELF

```sh
export PATH="$HOME/opt/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin:$PATH"

# 1. the section exists, is NOBITS, is 8192 B, and starts where _sadc_buffer does
arm-none-eabi-readelf -S build/release/h7_scope.elf | grep adc_buffer

# 2. the two exported symbols and the array, and that their span is the buffer size
arm-none-eabi-nm build/release/h7_scope.elf | grep adc_buf

# 3. no Flash cost: .bin is the size of the loadable image
ls -l build/release/h7_scope.bin
```

Measured on the current tree:

```
$ arm-none-eabi-readelf -S build/release/h7_scope.elf | grep adc_buffer
  [ 8] .adc_buffer       NOBITS          24002000 022000 002000 00  WA  0   0 8192

$ arm-none-eabi-nm build/release/h7_scope.elf | grep adc_buf
24004000 B _eadc_buffer
24002000 B _sadc_buffer
24002000 b adc_buf
```

Read three things out of that:

1. **`NOBITS`** — no Flash cost, no startup `memcpy`, contents indeterminate at
   reset by design. The `.bin` is 126 392 B — the linker's FLASH figure, which is
   `text + data` (`126 036 + 344 = 126 380 B`) plus 12 B of inter-section
   alignment — so the buffer is not in it.
2. **`002000` = 8 192 B** — the section is exactly the buffer.
   `_eadc_buffer - _sadc_buffer = 0x2000 = kAdcBufferSize (4096) × 2`.
3. **Section VMA `24002000` equals `_sadc_buffer`** — one address, not two.

Point 3 is the fix described in `docs/flash-budget.md` §3. With the CubeMX script
as delivered, the section started at `0x24000160` while the buffer started at
`0x24002000`, and the 7 840 B between them was claimed by `.adc_buffer` and usable
by nothing. Reading the section header and configuring the MPU region from it put
the region 7 840 B away from the buffer — the easiest way to lose an afternoon on
this chip. The fix moves `ALIGN(8192)` from inside the section body to the
section's placement attribute, so the two addresses are the same address and that
mistake is no longer available.

### The forked linker script

`ld/STM32H753ZITX_FLASH.ld` is the script the build links.
`gen/app/STM32H753ZITX_FLASH.ld` is untouched CubeMX output. They differ in one
hunk:

```diff
-  .adc_buffer (NOLOAD) :
+  .adc_buffer (NOLOAD) : ALIGN(8192)
   {
-    . = ALIGN(8192);
     _sadc_buffer = .;
```

Keeping both means a regeneration produces a diff against a file that still
exists, instead of silently overwriting a hand edit. `tools/regenerate.sh` says so
at the top and its post-run checklist starts by diffing the two.

If an edit ever moves `.adc_buffer` into a plain `.bss`, drops the `NOLOAD`,
or loses the placement alignment, the symptom is silent: the build links, `size`
looks reasonable, and DMA writes land in memory the core reads through a stale
cache line. `tests/host/run.sh` asserts the placement for that reason; re-run it
whenever either linker script changes.

## 4. What is generated and what is not

| tree | provenance | editing rule |
|---|---|---|
| `gen/app/` | STM32CubeMX 6.17.0 output | hand edits only inside `USER CODE` blocks. The one exception is the linker script, which is not edited here but forked into `ld/` — see §3 |
| `ld/` | forked from `gen/app/STM32H753ZITX_FLASH.ld` | hand maintained; one hunk differs, and `tools/regenerate.sh` says to re-apply it after a regeneration |
| `hal_gen/drivers/` | STM32Cube FW_H7 V1.13.0 | byte-identical to STM32Cube FW_H7 V1.13.0, never edited |
| `third_party/freertos/` | FreeRTOS as shipped in FW_H7 V1.13.0 | byte-identical to STM32Cube FW_H7 V1.13.0, never edited |
| `src/` | hand written | free |

`tools/regenerate.sh` documents the CubeMX version and refuses to run against a
different one; see that script for why a version bump is a driver update wearing
a no-op costume.

## 5. Verified build facts

Recorded so a future reader does not have to trust the prose:

- `cmake --preset release && cmake --build --preset release` produces
  `build/release/h7_scope.elf` (`text = 126 036`, `data = 344`, `bss = 81 224`;
  `FLASH 126 392 B / 6.03 %`, `RAM_D1 89 416 B / 17.05 %`) with no warnings from
  the hand-written sources.
- `sh tests/host/run.sh` builds and passes 145 host checks across four executables
  — 10 CRC/layout checks (`tests/host/test_proto.c`), 29 `frame_build()` golden
  6 167-byte frame and CRC-coverage checks (`tests/host/test_frame.c`), 80
  `usb_tx_frame()` accept/drop counter checks (`tests/host/test_usb_tx.c`), and
  26 DSP Hann-window and peak-bin regression checks (`tests/host/test_dsp.c`) —
  plus the ELF `.adc_buffer` `NOBITS` placement checks.
- The FreeRTOS port is `portable/GCC/ARM_CM4F`, not an M7-specific port. That is
  what CubeMX generates for STM32H7 and it is correct on Cortex-M7: the M4F port
  is the FPU-aware port, and ST ships it for M7 as well.
- The CMSIS-DSP archive is linked from `hal_gen/drivers/CMSIS_DSP/Lib` as a
  prebuilt object; the `arm_math.h` in `Inc/` is the matching header version.
  Mixing header and archive versions across CMSIS-DSP releases breaks
  `arm_rfft_fast_instance_f32` layout, which fails at runtime, not at link time.

## 6. Reconciliation against CubeIDE `.cproject`

The CubeIDE project configuration (`.cproject`, excluded by `.gitignore`) is the
baseline for how the generated peripherals and vendor trees compile. Every value
below was parsed out of that XML configuration, and the CMake build is asserted
against it by `tests/host/check_config.sh`.

This section exists because a reconciliation that lives only in prose gets read
once and then quietly stops being true.

### 6.1 Target and optimisation — match

| `.cproject` setting | value | where it lives now |
|---|---|---|
| Floating-point unit | `fpv5-d16` | `-mfpu=fpv5-d16`, toolchain file |
| Floating-point ABI | `hard` | `-mfloat-abi=hard`, toolchain file |
| Core | Cortex-M7 | `-mcpu=cortex-m7 -mthumb`, toolchain file |
| Optimisation | `-Os` | `CMAKE_C_FLAGS_MINSIZEREL`, toolchain file |
| Configurations | Release, Debug | presets `release` (MinSizeRel), `debug` |

### 6.2 Preprocessor defines — two match, two documented deviations

`.cproject` holds six `definedsymbols` blocks: two tools times three
configurations. Per configuration:

| define | Release | Debug | this tree |
|---|---|---|---|
| `USE_HAL_DRIVER` | yes | yes | **yes**, unconditional |
| `STM32H753xx` | yes | yes | **yes**, unconditional |
| `DEBUG` | no | yes | **yes**, `$<$<CONFIG:Debug>:DEBUG>` |
| `USE_PWR_LDO_SUPPLY` | yes | yes | **absent** — §6.2.1 |
| `ARM_MATH_CM7` | no | yes | **absent** — §6.2.2 |

#### 6.2.1 `USE_PWR_LDO_SUPPLY` — absent, and what that costs

It gates `ExitRun0Mode()` in `gen/app/core/src/system_stm32h7xx.c`, whose body
enables the LDO and spins on `PWR_CSR1_ACTVOSRDY` before the core leaves a
low-power run mode. Without the define the function compiles to a 2-byte stub;
with it, 24 bytes. Measured on this tree: **+16 B of text**, nothing else.

Nothing in the shipped code path calls `ExitRun0Mode`, so the omission does not
change today's image — that is also why it is recorded rather than treated as an
emergency. It becomes real the moment anything calls it: a low-power mode, or
`HAL_PWREx_EnterSTOPMode` handling, and the symptom would be a core that resumes
without the voltage regulator ready, which reads as a power or clock problem and
not as a missing `-D`.

Status: **known deviation.** Adding it is a one-line change plus a 16 B baseline
shift, deliberately omitted to keep the CMake defines explicit and minimal.

#### 6.2.2 `ARM_MATH_CM7` — absent, and inert

Nothing in `hal_gen/drivers/CMSIS_DSP/Inc/` reads this macro in the CMSIS-DSP
release bundled here, and defining it changes the image by **0 bytes** —
measured, not assumed. CubeIDE kept it in the Debug configuration only, which is
itself a sign it was vestigial.

Status: **known deviation, zero cost.** Either state is defensible; leaving it out
matches the configuration that produces the shipped Release build.

### 6.3 Include paths — all 15 match

`.cproject` lists **15** include paths, not 16. The sixteenth-looking entry,
`../Drivers/CMSIS_DSP/Lib`, is a *library search path* (`-L`), handled separately
below.

| `.cproject` | this tree |
|---|---|
| `../Core/Inc` | `gen/app/core/inc` |
| `../Drivers/BSP/STM32H7xx_Nucleo` | `hal_gen/drivers/BSP/STM32H7xx_Nucleo` |
| `../Drivers/CMSIS_DSP/Inc` | `hal_gen/drivers/CMSIS_DSP/Inc` |
| `../Drivers/CMSIS/Device/ST/STM32H7xx/Include` | same, under `hal_gen/drivers/` |
| `../Drivers/CMSIS/Include` | same, under `hal_gen/drivers/` |
| `../Drivers/CMSIS/RTOS2/Include` | same, under `hal_gen/drivers/` |
| `../Drivers/STM32H7xx_HAL_Driver/Inc` | same, under `hal_gen/drivers/` |
| `../Drivers/STM32H7xx_HAL_Driver/Inc/Legacy` | same, under `hal_gen/drivers/` |
| `../Middlewares/ST/.../Class/CDC/Inc` | `gen/app/middlewares_st/.../Class/CDC/Inc` |
| `../Middlewares/ST/.../Core/Inc` | `gen/app/middlewares_st/.../Core/Inc` |
| `../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2` | `third_party/freertos/Source/CMSIS_RTOS_V2` |
| `../Middlewares/Third_Party/FreeRTOS/Source/include` | `third_party/freertos/Source/include` |
| `../Middlewares/.../Source/portable/GCC/ARM_CM4F` | same, under `third_party/freertos/` |
| `../USB_DEVICE/App` | `gen/app/usb_device/app` |
| `../USB_DEVICE/Target` | `gen/app/usb_device/target` |

Library search path: `../Drivers/CMSIS_DSP/Lib` → `hal_gen/drivers/CMSIS_DSP/Lib`,
linked as `arm_cortexM7lfdp_math`. The `lfdp` suffix is little endian, fpv5,
double precision — the variant that matches `-mfpu=fpv5-d16`, which is why the FPU
flags are not a free choice.

Two things worth stating because they are the mistakes this table prevents:

**The FreeRTOS port is `ARM_CM4F`, not `ARM_CM7`.** CubeMX has always generated the
M4F port for H7 parts, and it is correct there: the M4F port is the FPU-aware one,
and this FreeRTOS release has no separate M7 port. Changing it to `ARM_CM7` to
"match the core" breaks the build, and that is the intuitive-looking move.

**`CMSIS/RTOS2/Include` has to be present separately.** `cmsis_os2.h` is reachable
through the FreeRTOS `CMSIS_RTOS_V2` directory for the wrapper's own includes, but
`main.c` includes it directly, and the copy under
`Drivers/CMSIS/RTOS2/Include` is the one CubeMX configures against. Missing this
path was the first failure this build hit, and it is in the list above because of
that.

### 6.4 Link option `-u _printf_float` — deliberately not carried

`.cproject` carries it. This tree does not. The reasoning is in
`docs/flash-budget.md` §4; the short version is that nothing here formats a
float, and `-u` is an explicit request to keep a symbol that `--gc-sections`
would otherwise be free to drop.

### 6.5 The check

```sh
./tests/host/check_config.sh
```

Asserts the four flags, the fifteen include paths, the library search path and the
archive, and the M4F port trap. It reports the two documented deviations as
deviations rather than failing on them, and it fails if the build drifts anywhere
else — including if `-u _printf_float` reappears without `docs/flash-budget.md` §4
being rewritten.

That is the evidence that this build matches the CubeIDE configuration
deterministically: the expected values live in a script that can fail.

## 7. Host verification without bundled figures

This repository builds the firmware image and runs host-side verification scripts
(`tests/host/run.sh`, `tests/host/check_config.sh`), with no desktop viewer or
pre-captured waveform screenshots in `docs/`. Every claim in this tree is verified
directly from the CMake build, `arm-none-eabi-size`, `arm-none-eabi-readelf`, and
the host test binaries.
