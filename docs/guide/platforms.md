# Platforms

CI builds every example for seven boards: Arduino Uno (AVR), ESP32, ESP8266, Arduino MKR Zero (SAMD), Raspberry Pi Pico (RP2040), STM32 Blue Pill (F103) and a generic STM32F411RC. The other targets below use the same code paths and should work, but CI does not build them.

## AVR (Arduino Uno, Nano, Mega and similar)

The `PulseHSMCritical` guard saves and restores `SREG` (`cli()`, then restore), which is safe to nest. A compiler barrier before the restore keeps the queue writes inside the guarded section. It works correctly when `sendEvent()` is called from a timer ISR while the main loop is inside `update()`.

- Timeouts use `millis()`, as on any Arduino.
- The core defines `LED_BUILTIN`.
- No CMSIS or platform-specific headers are needed.

## ESP32

The guard takes a `portMUX_TYPE` spinlock with `portENTER_CRITICAL_SAFE()` and `portEXIT_CRITICAL_SAFE()`. That keeps out the other core as well as interrupts on this one, works from tasks and from ISRs, and is safe to nest. So `sendEvent()` can be called from any ISR, any FreeRTOS task and either core. `sendEvent()` itself is placed in IRAM.

Mark ISR callbacks with `PULSEHSM_ISR_ATTR` (it is `IRAM_ATTR` here):

```cpp
void PULSEHSM_ISR_ATTR buttonISR() { fsm.sendEvent(EVT_PRESS); }
```

## ESP8266

The guard raises the interrupt level with `xt_rsil(15)` and restores the previous level with `xt_wsr_ps()`, so it is safe to nest and leaves interrupts as it found them when called from an ISR. `sendEvent()` is placed in IRAM, which the ESP8266 requires for anything an ISR calls. Mark ISRs with `PULSEHSM_ISR_ATTR`.

## RP2040 (Arduino-Pico / earlephilhower core)

The guard takes a Pico SDK hardware spinlock with `spin_lock_blocking()` and releases it with `spin_unlock()`. Taking it masks interrupts on this core and makes the other core wait, and releasing it restores the saved interrupt state, so it is safe to nest. `sendEvent()` can be called from ISRs and from either core (`loop()` or `loop1()`).

If a core lacks the Pico SDK's `hardware/sync.h`, the guard falls back to `save_and_disable_interrupts()` and `restore_interrupts()`, which protect this core only.

```cpp
// Mark ISR with the right attribute for arduino-pico:
void __isr buttonISR() { fsm.sendEvent(EVT_PRESS); }
```

## SAMD (Arduino MKR Zero, Zero, M0 and similar)

The guard uses `__get_PRIMASK()`, `__disable_irq()` and `__enable_irq()` from the ARM CMSIS headers, which the arduino:samd core includes.

`LED_BUILTIN` is defined and `millis()` works normally.

## STM32 (STM32duino core)

This uses the same CMSIS guard as SAMD, and the stm32duino core provides the CMSIS headers.

With STM32CubeIDE or another non-Arduino toolchain, include the CMSIS headers yourself and provide a `millis()` shim. Alternatively, replace the `millis()` calls in `PulseHSM.cpp` with `HAL_GetTick()`.

## Teensy (TEENSYDUINO)

Detected through the `TEENSYDUINO` macro. It takes the CMSIS guard path, since Teensy cores include the ARM CMSIS headers.

## Other Arduino-compatible targets

Any target the guards above don't match falls through to:

```cpp
PulseHSMCritical() { noInterrupts(); }
~PulseHSMCritical() { interrupts(); }
```

`interrupts()` switches interrupts on unconditionally, so on these targets call `sendEvent()` from `loop()` only, not from an ISR. Open an issue for your board and it can get a proper guard.

## Host and desktop (test builds)

The test suite in `test/` builds natively with `g++`, so you don't need a board. A `test/Arduino.h` shim supplies `millis()` (backed by a controllable test clock), `noInterrupts()`, `interrupts()` and `cli()` stubs, so the library compiles without any board-specific headers.

```bash
bash test/run_tests.sh
```
