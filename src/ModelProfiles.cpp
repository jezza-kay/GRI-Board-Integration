#include "ModelProfiles.h"

// Values below are calibration snapshots recorded per model. The Circle of
// Willis (cow) entry mirrors whatever is currently live in PumpService's
// defaults / main.cpp as of 2026-07-09 (the model actively being tuned on
// the bench); the other two are the last bench-validated snapshots on file
// and may need re-validation before trusting them again.
const ModelProfile MODEL_PROFILES[MODEL_COUNT] = {
    // ── MODEL_ENDOVASCULAR_2D ──────────────────────────────────────────────
    // Both NTCs genuinely in-circuit (~5°C apart) — heater uses the average,
    // pump viscosity comp uses NTC2 (iliac / model exit).
    // NEAR gap shortened 49000→30000 (2026-07-27): warm-up spent 12.5 of
    // 18 min covering the last 1.5°C at the 2% NEAR duty; overshoot headroom
    // exists (+0.4°C observed at 49000). Revert to 49000 if overshoot grows.
    // FAR gap history: 24000 (4%, pre-element-NTC caution) → 4000 (20%,
    // 2026-07-28 experiment: block peak 50.3 °C = thermally safe, but single
    // arch-probe control limit-cycled on hot block-outlet slugs, false HOLD
    // at 1:11) → 8000 (11%, current: halves the slug amplitude and pairs
    // with the 30 s FAR-phase control filter in HeaterService). NEAR phase
    // unchanged throughout to preserve the +0.5 °C landing.
    // 12 V recalibration 2026-07-31 (replacement pump, pressure-fed layout,
    // cold 21.5 °C). Two-pass: pass 1 extrapolated from the 9 V anchors
    // (MIN 129/80.3, MAX 247.3/153.7); pass 2 verification measured MIN
    // +6.3/+6.3 high (mild low-duty nonlinearity — pump over-delivers below
    // the old window) and MAX +1.7/+2.0. Anchors below are pass-2 corrected
    // using the locally measured slopes 879 (sys) / 1235 (dia) mmHg per
    // duty, with the active BPM corrections (sweeps ran at BPM 97-99)
    // backed out so the anchors are true BPM=100 values.
    {
    // Pass-3 floors-only nudge (2026-07-31 late morning): MIN re-check read
    // +2.7/+4.3 (clean data) → floors down 0.004/0.003. MAX re-check was
    // CONTAMINATED: perfect 160-163/101-103 for 150 s, then a −7 mmHg step
    // with commanded side constant (bubble/compliance shift suspected) —
    // ceilings deliberately held pending a clean MAX re-run.
        "2D Endovascular", "ENDOVASCULAR 2D",
        0.210f, 0.307f, 0.123f, 0.171f,
        8000,  30000, 1.5f, 1000,
        false
    },

    // ── MODEL_CATHPOD ───────────────────────────────────────────────────────
    // Same NTC architecture as 2D endovascular. Historically ran the same
    // pump anchors as 2D endo, so the 12 V recal (2026-08-04) is adopted
    // from that model verbatim — spot-check with a MIN/MAX sweep on the
    // cathpod circuit before trusting it hard.
    {
        "Cathpod", "CATHPOD",
        0.210f, 0.307f, 0.123f, 0.171f,
        24000, 49000, 1.5f, 1000,
        false
    },

    // ── MODEL_CIRCLE_OF_WILLIS ──────────────────────────────────────────────
    // NTC2 sits in a passive, unheated reservoir on this model — control uses
    // NTC1 (in-model probe) alone for both heater and pump viscosity comp.
    // NEAR pulse width widened 300->500ms (2026-07-07) so NEAR-zone net heat
    // input can keep up with heat loss on this circuit.
    // 12 V recalibration 2026-08-04 (replacement pump, pressure-fed layout,
    // cold, BPM=100 exactly both legs): at the 9 V anchors MIN delivered
    // 138/86, MAX 257/156 (pot 159/100) → slopes 893 (sys) / 1148 (dia)
    // mmHg per duty. Anchors extrapolated to 80/50 and 160/100; the 80 mmHg
    // floor sits ~58 mmHg below the measured window — expect a high MIN on
    // first verification (low-duty flattening seen on 2D endo) and a
    // floors-only nudge pass.
    // Pass-2 (2026-08-04): verification read uniformly LOW (−5.3/−3.3 MIN,
    // −3.7/−4.0 MAX) — pass-1 anchors were fitted to crept-up readings
    // (circuit stiffens a few mmHg over a long run), so a fresh run
    // under-delivers. All four anchors shifted up via measured local slopes
    // 921 (sys) / 1172 (dia).
    {
        "Circle of Willis", "CIRCLE OF WILLIS",
        0.220f, 0.307f, 0.128f, 0.171f,
        24000, 49000, 1.5f, 500,
        true
    },
};
