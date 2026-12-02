# Generated code, and where the line is

This tree is half generated. The rule for keeping that from becoming a mess is
one sentence: **`gen/app/` may be edited only inside `USER CODE` blocks, and
`hal_gen/` and `third_party/` are never edited at all.**

| tree | produced by | may be edited |
|---|---|---|
| `gen/app/core/{inc,src}/` | STM32CubeMX 6.17.0 | only between `/* USER CODE BEGIN x */` and `/* USER CODE END x */` |
| `gen/app/usb_device/` | STM32CubeMX 6.17.0 | same |
| `gen/app/startup_*.s`, `*.ld` | STM32CubeMX 6.17.0 | not edited; if the clock tree or memory map changes, regenerate |
| `gen/app/middlewares_st/` | STM32Cube FW_H7 V1.13.0 | never |
| `gen/app/h7_scope.ioc` | STM32CubeMX 6.17.0, edited by hand for project identity | rarely, and the change is always recorded |
| `hal_gen/drivers/` | STM32Cube FW_H7 V1.13.0 | never |
| `third_party/freertos/` | STM32Cube FW_H7 V1.13.0 | never |
| `src/` | this project | freely |

## Why the generated tree is in version control

Because it has to build on a machine without STM32CubeMX, which includes every
CI runner and most reviewers. A repository that needs a vendor GUI to compile
cannot be verified by the person reading the pull request.

The cost is that `gen/` looks like source and invites hand edits. Two things keep
that honest: the `USER CODE` block discipline above, and
`cmake/gen_app.cmake`, which lists every generated translation unit by hand
instead of globbing the directory. A regeneration that adds a peripheral module
therefore cannot quietly add a `.c` to the build; somebody has to edit the
manifest, and that edit shows up in review as its own diff.

## Regenerating

```sh
./tools/regenerate.sh --check    # verify the version pin, change nothing
./tools/regenerate.sh            # regenerate into build/regen/ and move it over
```

The pin is `6.17.0` / `STM32Cube FW_H7 V1.13.0`, taken from the `.ioc` header. A
different CubeMX regenerates the same peripherals against a different HAL release
— the init code still looks correct, the diff is small, and the driver underneath
moved. That is the failure this pin exists to prevent, which is why the script
refuses to run against a mismatch rather than warning about it.

**This script has not been run.** STM32CubeMX is not installed in the headless
build environment that verifies this repository, so the regenerate path is
documented but unexercised, and `gen/app/` carries the committed CubeMX
generation directly. That is stated rather than implied: a script nobody has run
is a claim, not a capability.

## What a regeneration costs

Three generated files hold decisions this project depends on, and all three are
outside `USER CODE` blocks:

1. **`STM32H753ZITX_FLASH.ld`** — the `.adc_buffer (NOLOAD)` output section with
   `ALIGN(8192)` and the `_sadc_buffer`/`_eadc_buffer` symbols. See
   `docs/BUILD-NOTES.md` §3. A regeneration rewrites this script, and a rewritten
   script that drops the section turns the D-Cache bug back on with no compile
   error.
2. **`stm32h7xx_hal_conf.h`** — which HAL modules are enabled. The manifest in
   `cmake/gen_app.cmake` is kept in sync by hand, so a module appearing here
   without a manifest entry is a link error (the failure mode worth having).
3. **`FreeRTOSConfig.h`** — heap size, tick rate, priority ceiling, newlib
   reentrancy. Changing any of these changes what the application can do, so a
   regeneration that touches this file is a behaviour change and belongs in its
   own commit with its own numbers.

The linker script is the one to check first after a regeneration, because its
failure is the only one that is silent.
