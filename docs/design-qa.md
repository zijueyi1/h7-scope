# Design Q&A

Design choices in this firmware that look wrong at first glance or carry a real
trade-off, each backed by the file, line, byte count or check that settles it.
Nothing here is a generic question about CMake or FreeRTOS — every entry points
to a concrete line, linker symbol, or measured cost in this codebase.

Where a question cannot be answered without a runtime capture or high-water
measurement on target hardware, the entry says so explicitly and lists the
measurement under **Open questions / measurements owed** at the end.

Sizes below are read from `build/release/h7_scope.elf` with `arm-none-eabi-size`,
`-nm -S` and `-readelf -S` on the toolchain in `docs/BUILD-NOTES.md` §1. The current
image is `text 126 036 / data 344 / bss 81 224` (`FLASH 126 392 B / 6.03 %`,
`RAM_D1 89 416 B / 17.05 %` linker span, `81 568 B / 15.56 %` section sum) —
the row `docs/flash-budget.md` §1 calls the current tree.

---

## Q1. Why does the D-Cache fix live in four files, and why is 8 KB the number?

**Question.** The buffer is written by DMA and read by the CPU. The fix touches the
array's section attribute, a forked linker script, an MPU region and the order of two
lines in `main()`. Why does one cache-coherency problem need four files to agree, and
where does 8 KB come from?

**Decision.** Take the region out of the cache instead of maintaining it, and make the
four pieces agree on one address and one size.

**Why.**

1. **Region out of cache, not clean/invalidate.** `src/mem/mem_guard.c:5-19` states
   both options and the reason for the second: the buffer is written continuously and
   read once per chunk, so cache maintenance costs two operations per chunk on the hot
   path and both boundaries have to be exactly right on both sides — and a wrong
   boundary reintroduces the bug with no symptom other than wrong samples. The region
   is `MPU_ACCESS_NOT_CACHEABLE | MPU_ACCESS_SHAREABLE | MPU_ACCESS_BUFFERABLE`, TEX0,
   full access, execute-never (`mem_guard.c:38-52`). Device and buffer access is not
   `MPU_ACCESS_NOT_BUFFERABLE`, so posted writes still coalesce; the CPU loses the
   cache, not the write buffer.
2. **8 KB is forced, not chosen.** `kAdcBufferSize` is 4 096 samples
   (`src/include/scope_config.h:15`) and each sample is a `uint16_t`
   (`src/capture/acq_dma.c:24`), so the array is 8 192 B — confirmed in the ELF: symbol
   `adc_buf` is `0x2000` at `0x24002000`. An ARMv7-M MPU region must be a power of two
   of at least 32 B, >= the object it covers, with the base address aligned to the
   region size. The smallest legal region that covers 8 192 B is 8 192 B, and 8 192 B
   is the next power of two up from 4 KB — that is the whole arithmetic behind
   `MPU_REGION_SIZE_8KB` (`mem_guard.c:45`).
3. **The region size is what forces the alignment.** Base = `&_sadc_buffer`
   (`mem_guard.c:30,40`), so the *symbol* has to be 8 KB aligned. `aligned(32)` on the
   declaration (`acq_dma.c:23`) is a different requirement — 32 B is the cache line,
   and it would be satisfied by an address the MPU could not use as a region base.
   CubeMX's script put `. = ALIGN(8192)` inside the section body, so the section
   started at `0x24000160` and only its contents reached `0x24002000`: 7 840 B claimed
   by the section and owned by nothing, and a section-header address 7 840 B away from
   the symbol the MPU actually reads. Moving the alignment to the placement attribute
   (`ld/STM32H753ZITX_FLASH.ld:159-165`) makes one address out of two; `bss` drops from
   89 064 to 81 224 (§3 of the ledger), and `arm-none-eabi-readelf -S` now reports
   `.adc_buffer NOBITS 24002000 ... 002000 ... 8192`.
4. **The order is part of the fix.** `gen/app/core/src/main.c:109-113` calls
   `mem_guard_init()` and then `SCB_EnableICache()` / `SCB_EnableDCache()`. Configuring
   the region after the cache is on leaves the already-cached lines in place, and those
   are exactly the stale lines the region exists to prevent (`mem_guard.c:17-19`).
   Nothing in the compiler or the linker enforces that order, which is why it is written
   at the call site and in `docs/BUILD-NOTES.md` §3.

**What it costs.** Three things, all real. The 8 KB is never cached again, even though
a chunk is read 6 144 B at a time — 1 024 scalar loads in the window loop
(`src/dsp/dsp_fft.c:52-55`) plus one 4 096 B `memcpy` of the waveform
(`dsp_fft.c:75`) — so every one of those reads goes to AXI SRAM. The fix lives in a
*forked* linker script: `ld/STM32H753ZITX_FLASH.ld` is what the build links, `gen/app/`
keeps the CubeMX original, and a regeneration requires re-applying the one hunk by
hand (`tools/regenerate.sh`, `docs/generated-code.md:50-58`). And the regenerate path
that would test that hand step has never been run in this tree
(`docs/generated-code.md:44-48`), so the fork's cost is documented rather than
exercised.

**One-line answer.** "DMA and D-Cache are not coherent, so the buffer is 8 KB of
non-cacheable AXI SRAM; the MPU region size fixes the alignment, the alignment exposed
7 840 B of wasted section, and the fix lives in a forked linker script — four files,
one address."

---

## Q2. Why three lengths — 4 096, 2 048, 1 024 — for one signal?

**Question.** The DMA buffer holds 4 096 samples, a chunk is 2 048, the FFT is 1 024,
and the waveform is transmitted at 2 048. Four different numbers describe the same
acquisition. Why is the spectrum computed on half of the window that is sent?

**Decision.** Buffer = two chunks so the CPU can work on one half while DMA fills the
other; chunk = what one DMA event reports; FFT = 1 024 of that chunk, because the
transform's deadline is the chunk period and the transmitted trace keeps its full
resolution.

**Why.**

1. **4 096 is a ring, not a window.** The ADC runs in circular mode with both
   half-transfer and transfer-complete callbacks (`gen/app/core/src/main.c:354-359`),
   so the period between reports is `kWaveformSamples` = half the buffer
   (`scope_config.h:17-20`). Two halves is the minimum that lets the CPU read one while
   DMA writes the other; `src/include/acq_dma.h:24-25` states the corresponding
   obligation — the *other* half is being overwritten while it is read.
2. **2 048 is the transmitter's unit, and it is the expensive one.** The payload is
   `16 + 2048*2 + 512*4 = 6 160 B` (`scope_config.h:40-43`), which with the 7-byte
   overhead is the 6 167 B asserted at `tests/host/test_proto.c:66` and measured in the
   ELF (`tx_frame` is `0x1817` B in `.bss`). Halving the waveform would save 2 048 B
   per frame, 33 % of every frame, at 30 frames/s — a real number, and it was not taken
   because the trace is the product and 2 048 points is what makes a 1 024-point
   spectrum's window visible under it.
3. **1 024 is a deadline, not a resolution target.** `dsp_process` reads the first
   1 024 samples of a 2 048-sample chunk (`dsp_fft.c:52`), so the transform sees half
   the window. Doubling it to 2 048 would need `fft_input`/`fft_output` at 8 192 B each
   instead of the 4 096 B measured for each today, plus a longer transform, against a
   chunk period computed from the ADC registers: PLL2 M4/N10/P2 from HSI 64 MHz gives
   an 80 MHz ADC kernel clock (`gen/app/core/src/stm32h7xx_hal_msp.c:100-108`),
   `ADC_CLOCK_ASYNC_DIV2` halves it to 40 MHz, and 16-bit resolution plus the
   8.5-cycle sampling time (`gen/app/core/src/main.c:270,301`) is 17 ADC clocks per
   sample → ≈2.35 MSPS, so a 2 048-sample chunk arrives every ≈870 µs. That figure is
   arithmetic on register settings, not a measurement: the firmware never states it, it
   *measures* it (`app_tasks.c:85-95`) and puts it in the frame header.
4. **The mismatch is visible and deliberate.** The waveform in a frame covers
   `fs/2048` per point while the spectrum covers `fs/1024`, so a host that indexes both
   by bin is wrong by a factor of two unless it knows which is which. The comment at
   `scope_config.h:24-27` says why: the chunk is long so the *transmitted* waveform
   keeps its resolution while the *transform* stays inside the chunk budget.

**What it costs.** Half of every transmitted chunk is never transformed, so the
spectrum's noise floor is 3 dB worse than a 2 048-point transform of the same data
would give, and the frequency axis of the two halves of the payload disagree by 2×.
Nothing on the wire says which length is which — the payload header carries `tick`,
`sample_rate`, `peak_bin`, `peak_magnitude` (`scope_config.h:38-40`) and no transform
length, so the host has to know 1 024 from this repository.

**One-line answer.** "4 096 is the DMA ring, 2 048 is the transmit unit, 1 024 is what
fits the ≈870 µs chunk deadline — and the price is that the spectrum is computed on
half of the window that is sent."

---

## Q3. Why did thread naming cost 8 bytes here, when renames are supposed to be free?

**Question.** Changing the three task entry-point function names costs zero bytes, yet
`docs/flash-budget.md` §6 charges `+8 B` of `text` to naming the three FreeRTOS
threads. Renaming is supposed to cost nothing, because names live in the symbol table
and the symbol table is not in the image. Which is it?

**Decision.** Both, and the difference is where the name lives. A function name is a
symbol; an `osThreadAttr_t.name` is a payload string, and payload strings are in
`.rodata`.

**Why.**

1. **The strings are real objects.** `app_tasks.c:124-150` names the three threads
   `"scope_idle"`, `"scope_capture"`, `"scope_dsp"`; FreeRTOS copies the name into the
   TCB, so the literal must exist in memory at run time. `arm-none-eabi-strings -t x`
   finds them at file offsets `ca90`, `ca9a`, `caa8` inside `.rodata`
   (`0x0800b9f8`, 78 424 B) — and `.rodata` is counted in `text` by
   `arm-none-eabi-size` (`docs/flash-budget.md` §1).
2. **The string length delta is 6, the ledger step shows 8.** Compared with CubeMX's
   generic 26 characters across three thread names (`"defaultTask"` = 11, 7-char and
   8-char task names = 29 B with NUL terminators), `"scope_idle"` (10),
   `"scope_capture"` (13), `"scope_dsp"` (9) total 32 characters (35 B with NULs). Their
   offsets (`ca90`, `ca9a`, `caa8`) show they are packed 1-aligned, so the payload
   grew by `35 − 29 = +6 B`; the remaining 2 B in the ledger's `+8` row is section
   alignment or padding.
3. **The truncation is the trap.** `configMAX_TASK_NAME_LEN` is 16
   (`gen/app/core/inc/FreeRTOSConfig.h:73`), so the longest of the three fits with 3
   characters to spare. Renaming a thread to something like `"scope_spectrum"` gets a
   silently clipped name in the debugger — and, because the string literal lives in
   `.rodata`, moves `text` even when the code itself did not change.

**What it costs.** Thread renames are not byte-neutral (`docs/flash-budget.md` §6),
unlike function/file renames. Keeping generic boilerplate thread names would have
saved 6 bytes in `.rodata` at the cost of losing module identity in kernel debug
traces, so the 6 bytes were worth spending.

**One-line answer.** "Renaming a function is free because the name is a symbol;
naming a thread costs bytes because `osThreadAttr_t.name` is a string literal in
`.rodata` — +6 B of payload, rounded into a +8 B step row by alignment."

---

## Q4. Why does `frame.c` read the DSP module's arrays directly?

**Question.** `docs/modules.md` says each module owns the data that crosses one
boundary and that a change has one obvious place to land. Then
`src/proto/frame.c:26-29` includes `dsp_fft.h` and reads `wave_snapshot`,
`mag_snapshot` and `peak_snapshot` as `extern` globals. That is the layering claim
leaking.

**Decision.** The protocol module depends on the *shape* of the DSP module's output,
openly, and the include is the honest form of that dependency.

**Why.**

1. **The dependency is already in the wire format.** The frame's payload is defined as
   `kPayloadHeaderBytes + kWaveformSamples * 2 + kMagBins * 4`
   (`scope_config.h:42-43`) — two constants that describe what the DSP produces. An
   accessor would not remove the coupling; it would hide it behind a function whose
   signature still needs the same two array lengths.
2. **The alternative costs a copy or a call on the frame path.** `frame_build()`
   already `memcpy`s both arrays into the transmit buffer (`frame.c:57,61`); routing
   them through an accessor adds a 4 096-byte copy per frame at 30 frames/s or an
   indirect call in the one function that runs every frame, to buy information hiding
   that the layout macro already publishes.
3. **The cut is by data path, not by call graph** (`docs/modules.md:3-5`): capture owns
   the buffer, dsp owns the snapshots, proto owns the bytes, link owns the accept-or-drop
   decision. `frame.c` sits downstream of dsp by layout — the arrow in the module
   diagram is `wave_snapshot[] / mag_snapshot[]`, so the include is the arrow.

**What it costs.** The dependency is enforced by nothing. `src/include/` is flat
(`docs/modules.md:31-33`), so any module can include any header and there is no build
rule or test that would fail if `dsp_fft.c` started including `usb_tx.h`; the module
graph is a convention with a diagram, not a checked property. Concretely,
`tests/host/run.sh:35-69` keeps `test_proto.c` + `crc16.c` dependency-free, while
`test_frame.c` + `frame.c`, `test_usb_tx.c` + `usb_tx.c`, and `test_dsp.c` +
`dsp_fft.c` compile on the host against `tests/host/stubs/` (`FreeRTOS.h`,
`cmsis_os2.h`, `arm_math.h`, `usbd_cdc_if.h`) so `frame_build()`'s 6 167-byte wire
output and type+length+payload CRC-16 coverage are verified directly alongside the
constant assertions (`test_proto.c:61-66`).

**One-line answer.** "The frame layout is a function of what the DSP module produces,
so the include is the dependency stated out loud — what it costs is that nothing
enforces the direction at build time, and host tests supply minimal RTOS/DSP stubs
to exercise `frame_build()` directly."

---

## Q5. Which RAM numbers in this tree are derived, and which are inherited?

**Question.** `bss` is 81 224 B and holds a 32 768 B FreeRTOS heap, three thread
stacks of 1 024/1 024/4 096 B, and a 1 536 B `._user_heap_stack` reserve. Which of
those figures came from an argument, and which are a generator default that nobody has
questioned?

**Decision.** One of them is derived (`_Min_Heap_Size` is a link-time floor, not a
usage), one is argued (`dsp` = 4 096 B, inaccurately in the comment), and the largest
is inherited: 32 768 B is CubeMX's default heap, retained because it currently costs
nothing.

**Why.**

1. **The 1 536 B is bookkeeping, and it is routinely misread.** `_Min_Heap_Size = 0x200`
   and `_Min_Stack_Size = 0x400` (`ld/STM32H753ZITX_FLASH.ld:40-41`) exist so the link
   *fails* when RAM is overfull; `._user_heap_stack` reserves the sum and nothing
   writes there. The main stack is not 1 024 B: it is whatever fits below
   `_estack = ORIGIN(RAM_D1) + LENGTH(RAM_D1)` (`ld/STM32H753ZITX_FLASH.ld:38`). Measured:
   `._user_heap_stack` is 1 536 B at `0x24015748`, exactly `. = . + 0x200 + 0x400`.
2. **32 768 B is the generator's default, and the ledger says so indirectly.** `ucHeap`
   measures `0x8000` at `0x24006da0` — 40 % of `.bss`. The three requested stacks are
   6 144 B, 18.8 % of it; TCBs, the 8-deep `chunk_id_t` queue and the counting
   semaphore (`app_tasks.c:112-120`) come out of the same heap and are not symbols, so
   their sizes are not in the map file. `docs/flash-budget.md` §5 already names "the
   32 768 B FreeRTOS heap" as one of the three pressures that `size` cannot show; what
   it does not do is measure the high-water mark. Still unmeasured on hardware:
   `xPortGetMinimumEverFreeHeapSize()` after a minute of streaming would say whether
   two thirds of the heap is unused reserve.
3. **The 4 096 B DSP stack is argued, and the argument is wrong as written.**
   `app_tasks.c:144-145` says "the RFFT working set and its call chain live on this
   stack". They do not: `hann_window`, `fft_input`, `fft_output` are file-scope statics
   (`dsp_fft.c:24-28`) and measure 4 096 B each in `.bss`, not on the stack. What is
   actually on the stack is the call chain into `arm_rfft_fast_f32`,
   `arm_cmplx_mag_f32`, `cosf` and `memcpy` — real, but still unmeasured:
   `uxTaskGetStackHighWaterMark()` per task is needed to settle it.
4. **There is no canary to catch it if the number is low.**
   `configCHECK_FOR_STACK_OVERFLOW` is not defined anywhere in
   `FreeRTOSConfig.h` (default 0), and the hook that would fire is a `__WEAK` empty
   body (`third_party/freertos/Source/CMSIS_RTOS_V2/cmsis_os2.c:2919`). Overflow
   therefore corrupts whatever is adjacent — a TCB or the next task's stack — and
   presents as a hang, not a fault. `configASSERT` is a bare
   `taskDISABLE_INTERRUPTS(); for(;;)` (`FreeRTOSConfig.h:159`), i.e. the failure mode
   is indistinguishable from an idle hang.

**What it costs.** 26 KB of the heap is unaccounted for, and the one stack that is most
likely to be under-sized is the one whose justification does not hold. The trade taken
is deliberate in one direction only: `data + bss` fills 15.56 % of `RAM_D1` (17.05 %
linker span including the alignment gap, `docs/flash-budget.md` §1), so an over-sized
heap costs no Flash and no feature, while shrinking it needs runtime high-water marks.
That is a defensible place to leave a number — as long as it is written down as a
default rather than presented as derived.

**One-line answer.** "The 1 536 B is a link-time floor, the 4 096 B stack is argued but
the argument names the wrong storage, and the 32 768 B heap is CubeMX's default kept
because the part is >82 % empty — the high-water marks are owed."

---

## Q6. Why is the frame period a fixed 33 ms rather than driven by chunk arrival?

**Question.** `task_idle` does `osDelay(33)` and sends a frame every time round
(`app_tasks.c:71-105`). Chunks arrive at ≈1 149 Hz by the arithmetic in Q2. Why is one
of those rates time-driven and the other interrupt-driven, and what happens when the
two disagree?

**Decision.** The frame rate is a decimation constant owned by the link, not by the
acquisition. 33 ms is ≈30 fps, which is what a human viewer consumes and what the
6 167-byte frame costs on a full-speed bulk endpoint.

**Why.**

1. **The numbers say the link is the constraint, not the chunk.** 6 167 B every 33 ms
   is 186 879 B/s ≈ 1.5 Mbit/s. USB full speed is 12 Mbit/s of signalling and a bulk
   endpoint realistically carries around 1 MB/s, so the frame rate uses ~16 % of a
   rough 1.2 MB/s figure (estimated from the 12 Mbit/s line rate and 64-byte bulk
   packet size, not measured throughput on this board). Sending every chunk would be
   1 149 × 6 167 B ≈ 7 MB/s — six times the link — so decimation is mandatory, and
   33 ms is the period picked.
2. **The tick makes 33 mean 33.** `configTICK_RATE_HZ` is 1 000
   (`FreeRTOSConfig.h:67`), so `osDelay(33)` is 33 ms ±1 tick. On a 100 Hz tick the same
   line would be 330 ms, which is why the constant is not self-explanatory.
3. **The cost of time-driven framing is that 97 % of the data is never sent.** A frame
   carries 2 048 samples out of the ~38 chunks that arrived during its period, and the
   frame header carries no sequence number. The device's `measured_sample_rate`
   (`app_tasks.c:92`) is the only thing that tells a host how much time a 2 048-point
   trace covers.
4. **And there is a real aliasing window in the transmit buffer.**
   `frame_build()` writes into one static `tx_frame` (`src/proto/frame.c:31`) before
   `usb_tx_frame()` calls `CDC_Transmit_FS`, which checks `TxState` *after* the buffer
   has been rewritten (`gen/app/usb_device/app/usbd_cdc_if.c:281-293`) and, on success,
   hands the caller's pointer to the driver without copying it
   (`USBD_CDC_SetTxBuffer` → `hcdc->TxBuffer = Buf`). If a transfer is still in flight
   when the next frame is built, the tail of the in-flight frame is overwritten with
   the head of the next one; the host sees one CRC failure (`frame.c:45,64-68`) and the
   device counts the *new* frame as `drop` (`usb_tx.c:17-26`), which is the wrong frame
   to blame. Whether that window is reachable at 33 ms needs a target USB capture with
   a deliberately stalled host; the arithmetic says 97 bulk packets must be moved per
   frame, and a host that stops polling for one frame period opens it.

**What it costs.** Three things: a 38× decimation of the acquired data with no
decimation factor on the wire, a single transmit buffer whose corruption window is
covered by the CRC rather than by double buffering, and a frame rate that is a constant
in a task body rather than a property of the link. The mitigating design choice is that
the failure is *detectable* — CRC on both ends, `tx_stats` on one — leaving double
buffering as a clear future transport improvement rather than a silent failure.

**One-line answer.** "33 ms is the decimation that keeps a 6 167-byte frame inside a
full-speed bulk link; the price is that 97 % of the samples never leave the device and
one transmit buffer is reused under the driver's feet, with the CRC as the only guard."

---

## Q7. Why are `-u _printf_float` and `-flto` both left out, when each has a number attached?

**Question.** `-u _printf_float` is in the CubeIDE `.cproject` and costs roughly
10.8 KB of float-formatting code; `-flto` would recover the 136 B that the module
boundaries cost. One is an obvious saving to refuse, the other an obvious recovery to
refuse. Why refuse both?

**Decision.** Both are refused, for different reasons: one because there is nothing to
format, the other because the 136 B is the price of keeping per-object map attribution
for the other 136 B.

**Why.**

1. **`-u` is not "enable float printf", it is "keep this symbol".** `-u symbol` marks a
   symbol undefined so the linker pulls it in, which means `--gc-sections` can never
   remove it afterwards. Nothing in this tree formats a float: the frame carries binary
   `int16` samples and `float32_t` magnitudes copied by `memcpy` (`frame.c:51-62`),
   never through a formatter. `grep -rn printf_float` over `src/ gen/ cmake/ tests/`
   returns nothing but prose; the flag is absent from `target_link_options`
   (`CMakeLists.txt:85-93`), and `tests/host/check_config.sh` fails if it comes back
   without `docs/flash-budget.md` §4 being rewritten.
2. **`-flto` would work and would destroy the ledger.** `docs/flash-budget.md` §6.1
   names it as the alternative that "would recover them and destroy the per-object size
   attribution this table depends on". That is the trade in one sentence: the module
   deltas `+8 / +32 / +40 / +16 / +16 / +24` exist because `--gc-sections` plus
   per-object map sizes attribute each delta to a module boundary. LTO moves code
   across translation units, so the map no longer answers "which module cost these 32
   bytes". On a part that is 6.03 % full, spending 136 B to keep per-object
   attribution is the cheap direction.
3. **Neither lever is free of interaction with the third-party trees.** The CMSIS-DSP
   archive (5 331 020 B, one `.a`) carries no LTO IR, so an `-flto` build silently
   compiles the DSP calls through a non-LTO boundary — no error, just a mixed build.
   *This is a judgement; the basis is the archive's prebuilt provenance, not an LTO
   test build in this tree.*
4. **The honest part: `-flto` was never built here.** No preset in `CMakePresets.json`
   enables it, so "it recovers 136 B" is the ledger's estimate of what a single-TU
   build would look like, not a measured alternative.

**What it costs.** Refusing `-flto` leaves 136 B of module-boundary call overhead in
the image so every module keeps clean per-object map numbers in §6. Refusing
`-u _printf_float` means a debug path that ever prints `%.2f` will fail to link or
print unformatted output instead of silently pulling in float formatting
(`docs/flash-budget.md` §4 records the condition that would bring the flag back).

**One-line answer.** "`-u` is a promise to keep a symbol nobody calls; `-flto` would buy
back 136 bytes by destroying the per-object attribution those 136 bytes are recorded
with — on a part 94 % empty, the map clarity is worth more than the bytes."

---

## Q8. Why keep the full vendor driver tree, and why does build verification span four files?

**Question.** `hal_gen/` is 115 files and ~16 MB, of which only 22 HAL/LL modules are
compiled; `cmake/gen_app.cmake` lists every translation unit by hand; `ld/` is a forked
copy of a generator output; and `tests/host/check_config.sh` reconciles all of it
against a `.cproject` that is not in this repository. Why not trim the driver tree to
what links, and why is the build configuration spread over four files?

**Decision.** Keep the vendor driver tree byte-identical and gate compilation in the
manifest. A trim is a fork, and a fork turns every future CubeMX/HAL update into a
merge.

**Why.**

1. **The gap between shipped and compiled is five modules.** 27 HAL/LL `.c` files sit
   in `hal_gen/drivers/STM32H7xx_HAL_Driver/Src/`, 22 are listed in
   `GEN_APP_HAL_SOURCES` (`cmake/gen_app.cmake:57-82`); the five that are not are
   `i2c`, `i2c_ex`, `hsem`, `usart`, `usart_ex`. Nothing links them and
   `-ffunction-sections` + `--gc-sections` drops unused functions even from compiled
   modules, so their presence costs repository bytes (~16 MB, of which the DSP archive
   alone is 5 331 020 B) and costs the image nothing. Deleting them would make a
   `FW_H7` update a three-way merge instead of a replace, and the rule in
   `cmake/gen_app.cmake:18-21` exists to keep it a replace.
2. **The manifest is the gate, not the directory.** `gen_app.cmake:12-16` says why it
   is hand written: "a generated manifest would let a regeneration change the build
   silently". With 34 files under `gen/` and a `USER CODE` discipline, the only place a
   regeneration can surprise the build is a file appearing without a manifest entry —
   and that is a link error, which is the failure mode worth having
   (`docs/generated-code.md:24-29`).
3. **The fork is one hunk and it is deliberate.** `ld/STM32H753ZITX_FLASH.ld` differs
   from `gen/app/STM32H753ZITX_FLASH.ld` exactly in Q1's alignment fix, and keeping
   both means a regeneration produces a diff against a file that still exists
   (`CMakeLists.txt:72-77`). The cost is a hand step after every regeneration, which
   `tools/regenerate.sh` states at the top.
4. **The fourth file is a script, because prose decays.** `check_config.sh` asserts four
   target flags, fifteen include paths (14 in the manifest + CMSIS-DSP from
   `CMakeLists.txt:69`), the library search path, the archive, and the `ARM_CM4F` port
   trap, and it reports the two documented define deviations as `dev` rather than
   `FAIL` so a third, undocumented one cannot hide among them
   (`tests/host/check_config.sh:14-17,42-58`).

**What it costs — and one thing that is missing.** The `.cproject` baseline the script
checks against is **not in this tree** (`.cproject` is gitignored under the
"STM32CubeIDE project metadata" block in `.gitignore`), so a clone verifies that the
CMake build matches the script's encoded expectations without carrying IDE metadata
with another machine's absolute paths.

**One-line answer.** "Keep the vendor tree whole, gate compilation in the manifest, fork
one linker hunk, and assert the rest in a script that can fail — the price is a manual
linker diff check after any regeneration."

---

## Q9. If this started again, what would change?

**Question.** The tree is consistent now. What would be done differently in the design
and verification order, and which concurrency limits cannot be fixed by static layout
alone?

**Decision.** Three changes in how measurements and checks were ordered, and two
concurrency/transport limits left for a future double-buffered revision.

**Why.**

1. **Assert the ELF invariants before writing the size ledger.**
   The module map and size ledger were initially drafted before `tests/host/run.sh`
   checked `_sadc_buffer` against the section VMA, which let the 7 840 B CubeMX
   linker waste go unnoticed until a later pass caught it (`tests/host/run.sh:71-111`,
   asserting `NOBITS`, `0x24002000`, `0x24004000`). Running the placement test from
   the first green link makes the check part of the measurement.
2. **Account for alignment padding explicitly in the thread-name row.**
   The ledger's `+8` for thread-name strings (Q3) is 2 B larger than the 6-byte string
   length delta (`+6 strings, +2 alignment/padding`). Naming both halves avoids making
   a reader guess where 2 B went.
3. **Keep four practices as they stand**: normalising symbol names before separating
   translation units (so signature mismatches become compile errors rather than silent
   mis-bindings), isolating CubeMX edits to `USER CODE` blocks, tracking per-module
   size deltas against the initial link (`125 868 B` text) in `docs/flash-budget.md`,
   and ensuring pipeline priorities, wire assembly, USB transport drop behavior, and
   FFT window/bin-search bounds are backed by host tests (`app_tasks.c` equal
   `osPriorityNormal` + bounded queue put; `tests/host/test_frame.c`, `test_usb_tx.c`,
   and `test_dsp.c` covering `frame_build()`, `usb_tx_frame()`, Hann main-lobe ratios,
   and bins 1 through 511 while excluding bin 0 DC/Nyquist).
4. **Concurrency limits that remain by design.** The snapshot `frame_build()` reads is
   still a single-writer / lock-free pair that tolerates a torn read
   (`src/include/dsp_fft.h:23-26`), and `tx_frame` is still a single static buffer
   reused across `CDC_Transmit_FS` calls (Q6). Fixing both requires ping-pong snapshot
   and transmit buffers (`frame_build()` + `usbd_cdc_if.c` completion callback),
   which is transport/buffering work rather than static module layout.
5. **What this tree does not claim.** No target sample-accuracy capture or scope GUI
   screenshot is bundled (`docs/BUILD-NOTES.md` §7): every check in the repository is
   reproducible directly from the compiler, binutils, and host test executables.

**What it costs.** Putting the ELF placement check before the ledger would not have
reduced the code written, only avoided one round of ledger revision. Keeping
single-buffer snapshots and a single transmit buffer keeps static `.bss` simple while
relying on the CRC and `tx_stats.drop` to flag host-stall aliasing.

**One-line answer.** "Assert ELF invariants before recording numbers, attribute padding
to the byte, keep the pipeline and bin-1 DSP fixes under host tests, and leave
ping-pong snapshot/USB double buffering to a dedicated transport revision."

---

## Open questions / measurements owed

Each item is a question this document could not answer from the tree, with the
measurement that would settle it. None of them is a defect claim; they are the edges of
what has been checked.

1. **Heap high-water mark.** `xPortGetMinimumEverFreeHeapSize()` after a minute of
   streaming, against the 32 768 B in `FreeRTOSConfig.h:72` (Q5). Until then, the claim
   "26 KB of the heap is unaccounted for" is arithmetic, not observation.
2. **Stack high-water marks.** `uxTaskGetStackHighWaterMark()` for `scope_idle`,
   `scope_capture`, `scope_dsp` (Q5), especially the 4 096 B DSP stack whose stated
   justification names storage that is actually static.
3. **The transmit-buffer aliasing window.** Does a 6 167-byte transfer ever remain in
   flight when `frame_build()` rewrites `tx_frame` at 33 ms? Needs a USB capture with a
   host that stops polling for one period (Q6). A CRC-failure count at the host end is
   the cheap version of the same measurement.
4. **The actual sample rate.** `measured_sample_rate` is a runtime value and the only
   place it is visible is the frame header on a host this repository does not contain.
   The ≈2.35 MSPS in Q2 is arithmetic from the PLL2 and ADC register settings, not a
   measurement.
5. **The cost of the non-cacheable region.** 6 144 B of uncached reads per chunk
   (Q1). A cycle count of `dsp_process` with the region cacheable vs non-cacheable would
   say whether the choice costs anything inside the ≈870 µs chunk budget, or only
   bandwidth on paper.
6. **How much of `.rodata` is reachable.** `77 800` of `78 424 B` (**99.2 %**) is
   `twiddleCoef_*` (`64 256 B`) and `armBitRevIndexTable*` (`13 544 B`) across seven
   FFT lengths, of which this tree uses `1 024`. How much a `1 024`-only CMSIS-DSP build
   would drop is unmeasured, and measuring it means rebuilding the prebuilt archive —
   which the third-party replacement rule in `cmake/gen_app.cmake:18-21` forbids inside
   this tree.
7. **`-flto` as an actual build.** The 136 B recovery is an estimate (Q7); nobody has
   produced an LTO ELF here, so the number has never been tested against this tree's
   HAL and the prebuilt DSP archive.
