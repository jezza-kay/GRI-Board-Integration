# Copilot Instructions

- Project type: PlatformIO firmware for an STM32 Nucleo F439ZI board using the Mbed framework.
- Primary entry point: `src/main.cpp`.
- Build configuration: `platformio.ini` defines a single environment `nucleo_f439zi`.

## What this repo does

- Reads an analog potentiometer on `A0` to compute a heartbeat BPM value from 40 to 120.
- Drives a digital output on `D5` with a heartbeat pattern based on fixed timing ratios.
- Uses `DigitalOut`, `AnalogIn`, `printf`, and `ThisThread::sleep_for()` in a simple main loop.

## Important patterns

- Hardware pins are declared as global objects at the top of `src/main.cpp`.
- Timing is managed with integer milliseconds and `ThisThread::sleep_for()`.
- The heartbeat pattern is computed once per loop from `bpmKnob.read()` and then emitted as:
  - `lub`, `gap`, `dub`, and `rest` intervals.
- No external libraries are currently used beyond Mbed and PlatformIO default support.

## Build and upload workflow

- Build: `platformio run -e nucleo_f439zi`
- Upload: `platformio run --target upload -e nucleo_f439zi`
- The project currently has no active unit tests; `test/` is just the PlatformIO test directory placeholder.

## Project-specific conventions

- Keep firmware logic simple and deterministic; avoid complex dynamic allocation in this embedded demo.
- If adding code, prefer keeping hardware mapping and timing logic in `src/main.cpp` unless a new reusable module is needed.
- `lib/` exists for future custom libraries, and `include/` is available for shared headers.

## When editing

- Preserve the existing board environment in `platformio.ini` unless adding support for a different board.
- Update `src/main.cpp` incrementally and verify with `platformio run` before upload.
- Do not assume test coverage exists; any new features should include a note if tests are added under `test/`.
