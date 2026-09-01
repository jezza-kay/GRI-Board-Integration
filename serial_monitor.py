#!/usr/bin/env python3
"""
GRI Board Serial Monitor
Parses the structured 5-second log output from the STM32 firmware and
displays it in a clean table. Also writes a timestamped CSV so you can
cross-reference against manually noted IntelliVue readings.

Usage:
    python serial_monitor.py            # auto-prompts for port
    python serial_monitor.py COM4       # pass port directly
"""

import sys
import os
import re
import csv
import time
import serial
import serial.tools.list_ports
from datetime import datetime


# ── Port selection ─────────────────────────────────────────────────────────
def pick_port():
    if len(sys.argv) > 1:
        return sys.argv[1]

    ports = list(serial.tools.list_ports.comports())
    if not ports:
        print("No serial ports found. Is the board plugged in?")
        sys.exit(1)

    if len(ports) == 1:
        print(f"Using only available port: {ports[0].device} — {ports[0].description}")
        return ports[0].device

    print("\nAvailable serial ports:")
    for i, p in enumerate(ports):
        print(f"  [{i}]  {p.device:<10}  {p.description}")
    while True:
        try:
            idx = int(input("\nSelect port number: "))
            if 0 <= idx < len(ports):
                return ports[idx].device
        except (ValueError, KeyboardInterrupt):
            print("Invalid selection, try again.")


# ── Log-line patterns (must match SerialManager.print calls in src/main.cpp) ─
# [Temp]   t=123s  FLUID:35.02 C  ELEMENT:24.10 C
RE_TEMP = re.compile(
    r'\[Temp\]\s+t=(\d+)s\s+FLUID:([\d.\-]+)\s*C\s+ELEMENT:([\d.\-]+)\s*C'
)
# [Pump]   BPM:100  Sys:160 mmHg (duty 0.307)  Dia:100 mmHg (duty 0.171)  Mode:1(pulsatile)
RE_PUMP = re.compile(
    r'\[Pump\]\s+BPM:(\d+)\s+Sys:(\d+)\s+mmHg\s+\(duty\s+([\d.]+)\)\s+'
    r'Dia:(\d+)\s+mmHg\s+\(duty\s+([\d.]+)\)\s+Mode:(\d+)\((\S+)\)'
)
# [Pump]   BPM:100  ConstDuty:0.900  Mode:3(const-flow)
RE_PUMP_CONST = re.compile(
    r'\[Pump\]\s+BPM:(\d+)\s+ConstDuty:([\d.]+)\s+Mode:(\d+)\((\S+)\)'
)
RE_FLOW = re.compile(r'\[Flow\]\s+([\d.\-]+)\s*mL/min')
# [Heat]   Target:35.0 C  State:ON
RE_HEAT = re.compile(r'\[Heat\]\s+Target:([\d.\-]+)\s*C\s+State:(\w+)')


# ── Display ────────────────────────────────────────────────────────────────
def clear():
    os.system('cls' if os.name == 'nt' else 'clear')


def show(d, ts, csv_path):
    clear()
    print("=" * 64)
    print(f"  GRI Board Monitor                              {ts}")
    print("=" * 64)
    print(f"  {'BPM set':<24} {d.get('bpm', '---'):>6}")
    print(f"  {'Pump mode':<24} {d.get('mode', '---'):>6}")
    if d.get('const_duty') is not None:
        print(f"  {'Constant duty':<24} {d.get('const_duty', '---'):>6}")
    else:
        print(f"  {'Sys set':<24} {d.get('sys_set', '---'):>6}  mmHg  (duty {d.get('sys_duty','---')})")
        print(f"  {'Dia set':<24} {d.get('dia_set', '---'):>6}  mmHg  (duty {d.get('dia_duty','---')})")
    print("-" * 64)
    print(f"  {'FLUID (control)':<24} {d.get('fluid', '---'):>6}  °C   <- shown on TFT")
    print(f"  {'ELEMENT (safety-only)':<24} {d.get('element', '---'):>6}  °C")
    print("-" * 64)
    heat_line = (f"Target {d.get('heat_target','---')} °C   "
                 f"State: {d.get('heat_state','---')}")
    print(f"  {'Heater':<24} {heat_line}")
    print(f"  {'Flow':<24} {d.get('flow','---'):>6}  mL/min")
    print("=" * 64)
    print(f"  Log: {csv_path}")
    print()
    print("  → FLUID (A4) is the control probe shown on the TFT; ELEMENT (A5)")
    print("    is safety-only. FLUID should track the circulating loop;")
    print("    ELEMENT should track the thermoblock only.")
    print("    Ctrl-C to stop.")
    print()


# ── Main loop ──────────────────────────────────────────────────────────────
def main():
    port = pick_port()
    baud = 115200

    csv_path = f"gri_log_{datetime.now().strftime('%Y%m%d_%H%M%S')}.csv"
    csv_file = open(csv_path, 'w', newline='')
    writer = csv.writer(csv_file)
    writer.writerow([
        'timestamp', 'pump_sec',
        'bpm_set', 'mode',
        'sys_set_mmhg', 'sys_duty', 'dia_set_mmhg', 'dia_duty', 'const_duty',
        'fluid_c', 'element_c',
        'heat_target_c', 'heat_state',
        'flow_mL_min',
    ])
    csv_file.flush()

    print(f"\nOpening {port} at {baud} baud …")
    print(f"CSV log → {csv_path}\n")

    data = {}

    while True:
        try:
            with serial.Serial(port, baud, timeout=2.0) as ser:
                print("Connected. Waiting for first batch (~5 s) …\n")
                while True:
                    raw = ser.readline()
                    if not raw:
                        continue
                    line = raw.decode('utf-8', errors='replace').strip()

                    m = RE_TEMP.search(line)
                    if m:
                        data['pump_sec'] = m.group(1)
                        data['fluid']    = m.group(2)
                        data['element']  = m.group(3)

                    m = RE_PUMP.search(line)
                    if m:
                        data['bpm']         = m.group(1)
                        data['sys_set']     = m.group(2)
                        data['sys_duty']    = m.group(3)
                        data['dia_set']     = m.group(4)
                        data['dia_duty']    = m.group(5)
                        data['mode']        = f"{m.group(6)}({m.group(7)})"
                        data['const_duty']  = None
                    else:
                        m = RE_PUMP_CONST.search(line)
                        if m:
                            data['bpm']        = m.group(1)
                            data['const_duty'] = m.group(2)
                            data['mode']       = f"{m.group(3)}({m.group(4)})"
                            data['sys_set'] = data['sys_duty'] = None
                            data['dia_set'] = data['dia_duty'] = None

                    m = RE_FLOW.search(line)
                    if m:
                        data['flow'] = m.group(1)

                    m = RE_HEAT.search(line)
                    if m:
                        data['heat_target'] = m.group(1)
                        data['heat_state']  = m.group(2)

                        # Heat line is always last in the 5-second batch
                        ts = datetime.now().strftime('%H:%M:%S')
                        show(data, ts, csv_path)

                        writer.writerow([
                            ts, data.get('pump_sec', ''),
                            data.get('bpm', ''), data.get('mode', ''),
                            data.get('sys_set', ''), data.get('sys_duty', ''),
                            data.get('dia_set', ''), data.get('dia_duty', ''),
                            data.get('const_duty', ''),
                            data.get('fluid', ''), data.get('element', ''),
                            data.get('heat_target', ''), data.get('heat_state', ''),
                            data.get('flow', ''),
                        ])
                        csv_file.flush()

        except serial.SerialException as e:
            print(f"\nSerial error: {e}")
            print("Reconnecting in 3 s …")
            time.sleep(3)

        except KeyboardInterrupt:
            print("\nStopped.")
            csv_file.close()
            print(f"Log saved to {csv_path}")
            break


if __name__ == '__main__':
    main()
