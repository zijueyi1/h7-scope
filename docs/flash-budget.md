# Flash and RAM budget

This is the size ledger for `h7_scope.elf`. The initial baseline was taken once
the CMake build first linked against the unpatched CubeMX linker script; every
number below comes from `build/release/h7_scope.elf` on the Arm GNU Toolchain
14.2.1 release preset (`docs/BUILD-NOTES.md` §1).

## 1. Baseline

| | text | data | bss | dec | source |
|---|---|---|---|---|---|
| initial CMake link | 125 868 | 344 | 89 080 | 215 292 | unpatched CubeMX linker script |
| after module split & `.ld` fix | 126 004 | 344 | 81 224 | 207 572 | `ld/STM32H753ZITX_FLASH.ld` |
| **current tree** | **126 036** | **344** | **81 224** | **207 604** | `osPriorityNormal` + bin-1 FFT peak fix |

The `text` change (`125 868 -> 126 036`, `+168 B`) comes from module extraction
(`+136 B`) and the pipeline backpressure and FFT bin-1 peak fix (`+32 B`),
itemised step by step in §6. The `bss` reduction (`−7 856 B` net: `−16 B` from
thread attributes/handles and `−7 840 B` from `.adc_buffer` alignment) is the
linker script fix in §3.

Current, from the release build (`cmake --preset release && cmake --build --preset release`):

```
arm-none-eabi-size build/release/h7_scope.elf
   text	   data	    bss	    dec	    hex
 126036	    344	  81224	 207604	  32af4
```

| item | bytes | note |
|---|---|---|
| `text` | 126 036 | `.isr_vector` + `.text` + `.rodata` + `.ARM*` + `.init_array` + `.fini_array` |
| `data` | 344 | initialised globals, LMA in Flash, VMA in `RAM_D1` |
| `bss` | 81 224 | **includes the 8 192 B `.adc_buffer` and the 1 536 B heap/stack reserve** — see §3 |
| FLASH used | 126 392 | linker `--print-memory-usage` and `h7_scope.bin` (`text + data = 126 380 B` + 12 B inter-section alignment) |
| RAM_D1 used (linker span) | 89 416 | linker `--print-memory-usage` span `0x24000000..0x24015d48` (`data + bss = 81 568 B` + 7 848 B gap before `.adc_buffer`) |
| FLASH region | 2 MB (`0x08000000`) | **6.03 %** (`126 392 / 2 097 152`) |
| RAM_D1 region | 512 KB (`0x24000000`) | **17.05 %** linker span (`89 416 / 524 288`); **15.56 %** section sum (`81 568 / 524 288`) |

## 2. Per-section detail

```
arm-none-eabi-size -A build/release/h7_scope.elf
section               size        addr
.isr_vector            664   0x08000000
.text                46932   0x080002a0
.rodata              78424   0x0800b9f8
.ARM                     8   0x0801ec50
.init_array              4   0x0801ec58
.fini_array              4   0x0801ec5c
.data                  344   0x24000000
.adc_buffer           8192   0x24002000
.bss                 71496   0x24004000
._user_heap_stack     1536   0x24015748
```

`.rodata` is the largest section at 78 424 B and it is nearly all CMSIS-DSP
twiddle and bit-reversal tables (`77 800 B`: `64 256 B` in `twiddleCoef_*` and
`13 544 B` in `armBitRevIndexTable*`) plus the `arm_rfft_fast` constant structs.
That is expected and it is not reclaimable without replacing the prebuilt
CMSIS-DSP archive.

`.adc_buffer` is now exactly 8 192 B and starts at `0x24002000`, which is the same
address `_sadc_buffer` exports. That agreement is the fix described in §3.

## 3. The 7 840 bytes the CubeMX linker script wasted, and the fix

The CubeMX script places the DMA section like this:

```ld
.adc_buffer (NOLOAD) :
{
  . = ALIGN(8192);      /* alignment *inside* the section */
  _sadc_buffer = .;
  KEEP(*(.adc_buffer))
  . = ALIGN(8192);
  _eadc_buffer = .;
} >RAM_D1
```

An output section with no address attribute is placed immediately after the
previous one. `.data` ends at `0x24000158` and aligns to `0x24000160`, so that is
where the section *starts* — and only then does the body align to 8 KB. The
result:

| | address | bytes |
|---|---|---|
| section start (header VMA) | `0x24000160` | — |
| `_sadc_buffer`, buffer actually starts | `0x24002000` | — |
| gap between them | | **7 840** |
| buffer | `0x24002000` … `0x24004000` | 8 192 |
| padding after the buffer | — | **0** |
| section size as reported | | **16 032** |

Two corrections worth stating plainly, because both are easy to misread from
the map file:

1. **The internal waste is entirely at the front: 7 840 B. There is no trailing
   padding.** `_eadc_buffer` already lands on an 8 KB boundary, so the closing
   `ALIGN(8192)` has nothing to do. `16 032 − 8 192 = 7 840`, and all of it is
   before the buffer.

2. **The 7 840 B is reclaimable from `.adc_buffer` (`bss`), though the 8 KB alignment
   gap in `RAM_D1` remains unless `.data` moves after `.adc_buffer`.** Moving the
   alignment out of the section body into its placement attribute:

   ```ld
   .adc_buffer (NOLOAD) : ALIGN(8192)
   {
     _sadc_buffer = .;
     KEEP(*(.adc_buffer))
     . = ALIGN(8192);
     _eadc_buffer = .;
   } >RAM_D1
   ```

   measured on this tree:

   | | before | after |
   |---|---|---|
   | section size | 16 032 | **8 192** |
   | section VMA | `0x24000160` | `0x24002000` |
   | `_sadc_buffer` | `0x24002000` | `0x24002000` |
   | `bss` (`arm-none-eabi-size`) | 89 064 | **81 224** |

   `bss` drops by exactly 7 840 B (`89 064 -> 81 224`). Note that `RAM_D1`
   address space between `.data` (`0x24000158`) and `.adc_buffer` (`0x24002000`)
   is still skipped by the linker (`7 848 B`), which is why `--print-memory-usage`
   reports `89 416 B` (`0x24015d48 - 0x24000000`) while `arm-none-eabi-size` reports
   `data + bss = 81 568 B`.

The second reason matters more than the bytes. With the original script, the
section header's address and the buffer's address differ by 7 840 B, and
`mem_guard_init()` reads `_sadc_buffer` — anyone auditing an MPU region from the
ELF section header instead of the linker symbol would be 7 840 B off. After the
fix there is one address, so that mistake is not available.

The fixed script lives at `ld/STM32H753ZITX_FLASH.ld` and is what the build links.
`gen/app/STM32H753ZITX_FLASH.ld` is left exactly as CubeMX wrote it, so a
regeneration produces a diff against a file that still exists rather than silently
overwriting a hand edit. `tools/regenerate.sh` re-applies the patch and says so;
`docs/BUILD-NOTES.md` §3 records the same thing.

### 3.1 `NOBITS` is unchanged and still load bearing

```
$ arm-none-eabi-readelf -S build/release/h7_scope.elf | grep adc_buffer
  [ 8] .adc_buffer       NOBITS          24002000 022000 002000 00  WA  0   0 8192

$ arm-none-eabi-nm build/release/h7_scope.elf | grep adc_buf
24004000 B _eadc_buffer
24002000 B _sadc_buffer
24002000 b adc_buf
```

The array is never initialised, so it occupies **no Flash** and the startup code
copies nothing into it; its contents at reset are indeterminate by design. The
span is `0x2000` = 8 192 B = `kAdcBufferSize` (4096) × `sizeof(uint16_t)` (2), and
section VMA now equals `_sadc_buffer`.

## 4. Why `-u _printf_float` is not carried

The CubeIDE `.cproject` carries `-u _printf_float`. This tree does not.

Nothing here formats a float: the frame protocol sends binary `int16` samples, and
the `float32_t` magnitudes and peak value are copied by `memcpy` into the frame
payload, so no translation unit reaches a float formatter. Carrying the flag would
link newlib-nano's floating-point `printf` support against nothing — and `-u` is
an explicit request to keep a symbol, so `--gc-sections` cannot remove it
afterwards.

In Cortex-M firmware that genuinely prints `%.2f`, `-u _printf_float` adds roughly
**10.8 KB** of formatting code (`~10 840 B`), whereas reading the `.cproject`
and dropping it keeps that code out of Flash. If a debug path ever prints a float
— raising `USBD_DEBUG_LEVEL` above `0U` with a `%f` in the format string, for
instance — the flag becomes necessary and has to return with its measured delta.

## 5. Budget constraints

- **Keep module boundaries byte-accounted.** Re-measuring `arm-none-eabi-size`
  on the `release` preset keeps Flash and RAM deltas explicit when editing code or
  linker placement (§6).
- **Keep total Flash well within headroom.** At `126 392 B` (**6.03 %** of 2 MB
  Flash), code space is not the scarce resource, so keeping per-object attribution
  (`-ffunction-sections` + `--gc-sections` without `-flto`) is cheap.

The realistic runtime pressures are not total static size — 6.03 % of Flash and
17.05 % of `RAM_D1` linker span (15.56 % in `data + bss`). They are (a)
interrupt latency in the DMA callbacks, (b) the 32 768 B FreeRTOS heap, and (c)
how many frames per second the USB CDC link carries. None of those appear in
`arm-none-eabi-size`.

## 6. Per-step size record

Size progression across the structural and bug-fix steps, each measured with a
clean `release` build (`arm-none-eabi-size build/release/h7_scope.elf`):

| step | text | Δ | data | bss | Δ bss | what moved it |
|---|---|---|---|---|---|---|
| CMake skeleton | — | — | — | — | — | build description only, no sources |
| vendor HAL / RTOS drop | — | — | — | — | — | HAL/CMSIS/FreeRTOS sources added |
| initial CMake link | 125 868 | — | 344 | 89 080 | — | first green link against CubeMX layout |
| CubeMX regen script | 125 868 | 0 | 344 | 89 080 | 0 | `tools/regenerate.sh`; no source change |
| thread-name alignment | 125 876 | +8 | 344 | 89 080 | 0 | three FreeRTOS thread name strings, 26 → 32 chars |
| `.ioc` declaration fix | 125 876 | 0 | 344 | 89 080 | 0 | `.ioc` idle task declaration; no code change |
| symbol normalisation | 125 876 | 0 | 344 | 89 080 | 0 | module symbol names only |
| capture extracted | 125 908 | +32 | 344 | 89 080 | 0 | `acq_dma.c`: 3 static functions became external, 2 ISR hooks became calls |
| spectrum extracted | 125 948 | +40 | 344 | 89 080 | 0 | `dsp_fft.c`: `task_dsp` and `main` shed 280 B, `dsp_process`+`dsp_init` add 316 B, alignment |
| protocol + transport extracted | 125 964 | +16 | 344 | 89 080 | 0 | `frame.c`, `crc16.c`, `usb_tx.c`: call boundaries replace inlined code |
| memory guard extracted | 125 980 | +16 | 344 | 89 080 | 0 | `mem_guard.c`; addresses linker symbol `_sadc_buffer` |
| tasks & boot extracted | 126 004 | +24 | 344 | 89 064 | −16 | `app_tasks.c`: 3 attribute tables moved to `.rodata`, 3 unused handles dropped |
| `.ld` 8 KB placement fix | 126 004 | 0 | 344 | 81 224 | **−7 840** | `ld/STM32H753ZITX_FLASH.ld`: `ALIGN(8192)` moved to placement (§3) |
| config reconciliation check | 126 004 | 0 | 344 | 81 224 | 0 | `tests/host/check_config.sh`; no firmware source change |
| pipeline & FFT fix (HEAD) | **126 036** | **+32** | 344 | 81 224 | 0 | equal `osPriorityNormal`, bounded `osMessageQueuePut`, NULL checks, bin-1 FFT search |

### 6.1 Where the +168 B over the initial link went

The initial green link was 125 868 B of `text` and the current image is 126 036 B.
The difference is **+168 B**:

```
 +8    thread name strings (32 chars instead of 26)
+32    capture module boundary
+40    spectrum module boundary
+16    protocol and transport module boundaries
+16    memory guard module boundary
+24    task module boundary (offset by attribute tables → .rodata)
+32    pipeline backpressure, primitive NULL checks, bin-1 FFT peak fix
----
+168
```

The first `+136 B` is boundary overhead rather than new behaviour: `-ffunction-sections`
gives each function its own section, but a helper that was inlined into its caller
becomes a real call once it crosses a translation unit — that is where the
prologues and the call sites come from. The alternative, `-flto`, would recover
them and destroy the per-object size attribution this table depends on, which is
a poor trade for 136 B on a part with 94 % of its Flash free.

The final `+32 B` adds the `kCapturePutTimeoutTicks` bounded wait in
`task_capture()`, `Error_Handler()` guards on `osSemaphoreNew`/`osMessageQueueNew`,
and the `1 .. kMagBins - 1` peak loop initialisation in `dsp_process()`.

The `bss` change of −16 B when extracting `app_tasks.c` is the three `osThreadId_t`
handles removed plus the three `osThreadAttr_t` tables moving from `.bss` to
`.rodata`.

## 7. Summary

| item | status |
|---|---|
| `text` / `data` / `bss` | `126 036` / `344` / `81 224` (`dec 207 604`) |
| `FLASH` used (linker / `.bin`) | `126 392 B` (**6.03 %** of 2 MB) |
| `RAM_D1` used (linker span / section sum) | `89 416 B` (**17.05 %**) / `81 568 B` (**15.56 %**) of 512 KB |
| `.bss` reclaimed by linker placement fix | `7 840 B` (§3) |
| `-u _printf_float` omitted | not carried (§4) |
| Flash headroom (`2 097 152 - 126 392`) | `1 970 760 B` of 2 MB |
| `RAM_D1` headroom (`524 288 - 89 416` linker span) | `434 872 B` of 512 KB (`442 720 B` vs `data + bss`) |
