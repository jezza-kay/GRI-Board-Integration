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


# ── Log-line patterns (must match firmware's SerialManager.print format) ──
RE_TEMP = re.compile(
    r'\[Temp\]\s+NTC1\(reservoir\):([\d.]+)\s*C\s+'
    r'NTC2\(model\):([\d.]+)\s*C\s+Avg:([\d.]+)\s*C'
)
RE_PUMP = re.compile(
    r'\[Pump\]\s+BPM:(\d+)\s+Sys:(\d+)\s+mmHg\s+Dia:(\d+)\s+mmHg\s+running:(\w+)'
)
RE_FLOW = re.compile(r'\[Flow\]\s+([\d.]+)\s*mL/min')
RE_HEAT = re.compile(r'\[Heat\]\s+Target:([\d.]+)\s*C\s+State:(\w+)')


# ── Display ────────────────────────────────────────────────────────────────
def clear():
    os.system('cls' if os.name == 'nt' else 'clear')


def show(d, ts, csv_path):
    clear()
    print("=" * 60)
    print(f"  GRI Board Monitor                          {ts}")
    print("=" * 60)
    print(f"  {'BPM set':<22} {d.get('bpm', '---'):>6}")
    print(f"  {'Sys set':<22} {d.get('sys_set', '---'):>6}  mmHg")
    print(f"  {'Dia set':<22} {d.get('dia_set', '---'):>6}  mmHg")
    print("-" * 60)
    print(f"  {'NTC1 — reservoir':<22} {d.get('ntc1', '---'):>6}  °C")
    print(f"  {'NTC2 — model':<22} {d.get('ntc2', '---'):>6}  °C")
    print(f"  {'Average':<22} {d.get('avg_t', '---'):>6}  °C")
    print("-" * 60)
    heat_line = (f"Target {d.get('heat_target','---')} °C   "
                 f"State: {d.get('heat_state','---')}")
    print(f"  {'Heater':<22} {heat_line}")
    print(f"  {'Flow':<22} {d.get('flow','---'):>6}  mL/min   Pump: {d.get('running','---')}")
    print("=" * 60)
    print(f"  Log: {csv_path}")
    print()
    print("  → Note IntelliVue reading now (Sys / Dia mmHg)")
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
        'timestamp',
        'bpm_set', 'sys_set_mmhg', 'dia_set_mmhg',
        'ntc1_reservoir_c', 'ntc2_model_c', 'avg_temp_c',
        'heat_target_c', 'heat_state',
        'flow_mL_min', 'pump_running',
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
                        data['ntc1']  = m.group(1)
                        data['ntc2']  = m.group(2)
                        data['avg_t'] = m.group(3)

                    m = RE_PUMP.search(line)
                    if m:
                        data['bpm']     = m.group(1)
                        data['sys_set'] = m.group(2)
                        data['dia_set'] = m.group(3)
                        data['running'] = m.group(4)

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
                            ts,
                            data.get('bpm', ''),
                            data.get('sys_set', ''),
                            data.get('dia_set', ''),
                            data.get('ntc1', ''),
                            data.get('ntc2', ''),
                            data.get('avg_t', ''),
                            data.get('heat_target', ''),
                            data.get('heat_state', ''),
                            data.get('flow', ''),
                            data.get('running', ''),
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
