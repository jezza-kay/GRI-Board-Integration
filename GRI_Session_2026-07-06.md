# GRI Board Integration — Session Log 2026-07-06

## Platform

- **MCU:** STM32 Nucleo F439ZI (mbed OS)
- **Device under test:** Philips IntelliVue X304 cardiovascular flow simulator
- **Model:** 2D endovascular cardiovascular model
- **Firmware project:** `C:\Users\jeremy\Documents\PlatformIO\Projects\GRI Board Integration`

---

## Circuit Topology

```
Reservoir → [Micropump (6V, permanent position)]
          → Heater (D1 relay)
          → Main Pump (D6 MOSFET gate)
          → IntelliVue X304
          → Flow sensor (D4, SEN-HZ06K)
          → NTC1 aortic arch (A4)
          → CV model
          → NTC2 iliac artery (A5)
          → Reservoir
```

**NTC assignments (fixed across all sessions):**
- NTC1 (A4) = aortic arch — model entry, immediately post-heater outlet; responds fast to heater pulses
- NTC2 (A5) = iliac artery — model exit; rises slowly as whole circuit volume warms
- Heater control uses average: `0.5 × (NTC1 + NTC2)`
- PumpService viscosity compensation uses NTC2 only

**Temperature setpoint:** 35.1 °C (pot A3 trimmer, fixed throughout all sessions)

---

## Firmware Mode Summary

| Mode | Description | Micropump | Heater Cycle | TFT LED | Board LED1 |
|------|-------------|-----------|--------------|---------|------------|
| 0 | OFF | Off | 24000/49000 (on revert) | Solid red | Off |
| 1 | Pulsatile, single pump | Off | 1000/24000/49000 = 4%/2% | Pulsing green (~800ms) | Solid green |
| 2 | Pulsatile + micropump @ 6V | On (6V) | 1000/8000/16000 = 11%/6% | Pulsing blue (~800ms) | Solid green |
| 3 | Constant flow (BPM pot → duty 0.3–0.9) | Off | 24000/49000 | Solid blue | Blinking green (400ms) |

**Mode cycle (short press):** 1 → 2 → 3 → 0 → (repeat)  
**Long press (≥800ms) from any running mode:** → OFF immediately

---

## Calibration Constants (src/PumpService.h)

### Mode 0 / Mode 1 — micropump off

Anchored at BPM=100 (no BPM correction applied there).

| Constant | Value | Target |
|---|---|---|
| `SYS_DUTY_FLOOR` | 0.281 | BPM=100 → 80 mmHg SYS |
| `SYS_DUTY_CEIL` | 0.409 | BPM=100 → 160 mmHg SYS |
| `DIA_DUTY_FLOOR` | 0.158 | BPM=100 → 50 mmHg DIA |
| `DIA_DUTY_CEIL` | 0.218 | BPM=100 → 100 mmHg DIA |

Settled readings at calibration (2026-07-03): MIN 72.3/44.0 mmHg, MAX 144.3/93.3 mmHg

### Mode 2 — micropump at 6V

Micropump adds ~44–51 mmHg DC offset. 9V is not viable (DIA FLOOR goes negative).

| Constant | Value | Target |
|---|---|---|
| `MICROPUMP_SYS_DUTY_FLOOR` | 0.161 | BPM=100 → 80 mmHg SYS |
| `MICROPUMP_SYS_DUTY_CEIL` | 0.279 | BPM=100 → 160 mmHg SYS |
| `MICROPUMP_DIA_DUTY_FLOOR` | 0.066 | BPM=100 → 50 mmHg DIA |
| `MICROPUMP_DIA_DUTY_CEIL` | 0.123 | BPM=100 → 100 mmHg DIA |

Settled readings at calibration (2026-07-03): MIN 124.3/96.7 mmHg, MAX 210.7/148.7 mmHg

---

## Heater Service — Mode-Dependent Duty Cycles

### Mode 1 (single pump, no micropump)

```
FAR  state (>1.5°C below setpoint): 1000ms ON / 24000ms OFF =  4% duty, ~25s cycle
NEAR state (≤1.5°C below setpoint): 1000ms ON / 49000ms OFF =  2% duty, ~50s cycle
```

- Initialized as default in `src/globals.cpp`
- Expected cold-start time to HOLD: ~10–12 min

### Mode 2 (dual pump, micropump at 6V)

```
FAR  state (>1.5°C below setpoint): 1000ms ON /  8000ms OFF = 11% duty,  ~9s cycle
NEAR state (≤1.5°C below setpoint): 1000ms ON / 16000ms OFF =  6% duty, ~17s cycle
```

- Applied at runtime: `heaterService.setDutyCycle(8000, 16000)` when `enterMode(2)` is called
- Expected cold-start time to HOLD: ~4:59 (299s) — validated 2026-07-03
- Tightened ~3× from Mode 1 to compensate for micropump cold-water inrush from the reservoir side

---

## Changes Made This Session (2026-07-06)

### 1. Mode-dependent heater switching

**Problem:** A single heater duty cycle was used for all modes. Mode 1 (no micropump) does not need the aggressive 11%/6% cycle — it was designed for the additional thermal load of the micropump. Running Mode 1 with the tightened cycle risks overshoot.

**Solution:**
- Added `HeaterService::setDutyCycle(int off_ms, int near_off_ms)` method (thread-safe write)
- `globals.cpp`: initialized heaterService with Mode 1 defaults (24000/49000)
- `enterMode()` in `main.cpp`: switches cycle on every mode transition

```cpp
// HeaterService.h — new method
void setDutyCycle(int off_ms, int near_off_ms);

// HeaterService.cpp — implementation
void HeaterService::setDutyCycle(int off_ms, int near_off_ms) {
    _off_ms      = off_ms;
    _near_off_ms = near_off_ms;
}

// main.cpp — enterMode() switch cases
case 1: heaterService.setDutyCycle(24000, 49000); break;  // 4%/2%
case 2: heaterService.setDutyCycle(8000,  16000); break;  // 11%/6%
case 3: heaterService.setDutyCycle(24000, 49000); break;  // no micropump
// Mode 0 (OFF) also reverts to 24000/49000
```

### 2. TFT pump LED — mode-aware color and pulsation

**Problem:** Pump LED was binary (green = running, red = off). With three operating modes the LED gave no information about which mode was active.

**Solution:** `Screen::updateLEDs()` now takes `int pumpMode` and implements color + pulse logic.

| Mode | LED behaviour |
|------|--------------|
| 0 (OFF) | Solid red |
| 1 (single pump) | Pulsing green — ~800ms period (2× 200ms on, 2× 200ms off) |
| 2 (dual pump) | Pulsing blue — same period |
| 3 (constant flow) | Solid blue |

```cpp
// screen.cpp — updateLEDs
static int blinkTick = 0;
++blinkTick;
const bool blinkOn = ((blinkTick >> 1) & 1) == 0;

uint16_t newColor;
switch (pumpMode) {
case 1:  newColor = blinkOn ? GREEN : DARKGREY; break;
case 2:  newColor = blinkOn ? BLUE  : DARKGREY; break;
case 3:  newColor = BLUE;                        break;
default: newColor = RED;                         break;
}

if (newColor != _d_pumpColor) {
    _tft.fillCircle(240, 10, 6, newColor);
    _d_pumpColor = newColor;
}
```

**Signature changes:** `updateVitals` and `updateLEDs` in `screen.h`/`screen.cpp` changed `bool pumpRunning` → `int pumpMode`. `main.cpp` call updated to pass `(int)pumpMode`.

---

## Files Modified This Session

| File | Change |
|------|--------|
| `src/HeaterService.h` | Added `setDutyCycle(int, int)` declaration |
| `src/HeaterService.cpp` | Implemented `setDutyCycle` |
| `src/globals.cpp` | Changed heaterService init to 24000/49000 (Mode 1 default) |
| `src/main.cpp` | `enterMode()` calls `setDutyCycle` per mode; `updateVitals` passes `(int)pumpMode` |
| `src/screen.h` | `updateVitals`/`updateLEDs` signatures: `bool pumpRunning` → `int pumpMode`; cache `_d_pumpRunning` → `_d_pumpColor` (uint16_t) |
| `src/screen.cpp` | `updateLEDs` implements mode-aware color + blink logic |

---

## Pending Items

- [ ] **Verify Mode 1 cold-start HOLD time** with current firmware (micropump physically in circuit, unpowered) — no raw serial log for this configuration yet
- [ ] **Verify Mode 2 calibration** — BPM=100, MIN/MAX sweep to confirm 6V constants still hit targets after reflash
- [ ] **Flow-rate safety interlock** — suppress heater if flow <10 mL/min for >10s (HeaterService not yet wired to FlowSensor)
- [ ] **Re-crimp pump wiring** (D6 gate, D4 signal, ground) — false flow readings observed
- [ ] **X304 "SyncAus Fehler"** — no ECG sync, low priority
- [ ] **Overlay chart** — "before pump addition" serial log (`C:\Users\jeremy\Documents\before pump addition.txt`) vs Mode 2 data; NTC labels in old log are stale (use NTC1=aortic arch, NTC2=iliac); old log used original heater (4%/2%)

---

## Session Context Notes

- The "before pump addition" serial log (`before pump addition.txt`) uses **stale NTC print labels** (`NTC1(reservoir)`, `NTC2(model)`) — these are old firmware strings only. Physical sensor placement is the same throughout all sessions: NTC1=aortic arch (A4), NTC2=iliac (A5).
- The old log used the **original heater cycle** (24000/49000), not the tightened cycle. Direct warmup-time comparison with Mode 2 (8000/16000) is not valid — only steady-state temperature behavior is comparable.
- The 136s HOLD figure (from a previous graph) was with: tightened heater + micropump physically in circuit before the heater (but unpowered). This is NOT equivalent to Mode 1 in the current firmware (it had a different hydraulic configuration before the micropump was wired into the power circuit).
