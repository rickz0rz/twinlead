#!/usr/bin/env python3
"""Summarize the channel change times in a twinlead log.

The app writes one "Tune N: ..." line for each channel change. This script counts the results
and gives the median and the maximum of each interval for the successful changes. The intervals:

  queue        selection to the start of the worker task
  open         worker start to the stream from the backend (includes the tuner lock and the stop
               of the old stream)
  first frame  stream from the backend to the first playback restart of mpv (an estimate)
  total        selection to the first frame

For Channels DVR, "open" is almost 0. The server tunes when mpv requests the stream, so the tuner
time is in "first frame".

Usage: python3 scripts/tune-timing.py <log file> [<log file> ...]
"""

import re
import statistics
import sys

LINE = re.compile(
    r"Tune (\d+): (\w+)\. Queue (\S+) ms, open (\S+) ms, first frame (\S+) ms, total (\S+) ms\. "
    r"Server (\S+), format (\S+)"
)
INTERVALS = ["queue", "open", "first frame", "total"]


def main(paths):
    results = {}
    values = {name: [] for name in INTERVALS}
    setups = set()
    for path in paths:
        with open(path, "rb") as f:
            for raw in f:
                match = LINE.search(raw.decode("utf-8", "replace"))
                if not match:
                    continue
                result = match.group(2)
                results[result] = results.get(result, 0) + 1
                setups.add(f"server {match.group(7)}, format {match.group(8)}")
                if result != "ok":
                    continue
                for name, text in zip(INTERVALS, match.group(3, 4, 5, 6)):
                    if text != "-":
                        values[name].append(int(text))
    if not results:
        print("No channel changes in the log.")
        return 1
    attempts = sum(results.values())
    print(f"Channel changes: {attempts}. " + ", ".join(f"{k} {v}" for k, v in sorted(results.items())))
    print("Setup: " + "; ".join(sorted(setups)))
    print(f"{'Interval':<12} {'Median ms':>10} {'Maximum ms':>11}")
    for name in INTERVALS:
        if values[name]:
            print(f"{name:<12} {statistics.median(values[name]):>10.0f} {max(values[name]):>11}")
    return 0


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1:]))
