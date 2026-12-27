#!/usr/bin/env python3
"""Runs the run-time benchmark and counts instructions with callgrind.

  count_instructions.py cista-bench-runtime [arguments ...]

For machines without hardware counters, such as the virtual machines of most CI
services. Prints what the benchmark prints, with the instruction counts of
callgrind. The times are those of a run without callgrind.

The counts are not exactly those of perf_event_open, so only compare files that
were counted in the same way.
"""

import glob
import os
import re
import subprocess
import sys
import tempfile


def read_dumps(prefix):
    counts = {}
    for path in glob.glob(glob.escape(prefix) + ".*"):
        with open(path) as f:
            text = f.read()
        label = re.search(r"^desc: Trigger: Client Request: (\S+) (\S+) (\d+)$",
                          text, re.M)
        total = re.search(r"^(?:totals|summary): (\d+)", text, re.M)
        if label and total:
            workload, op, n = label.groups()
            counts[(workload, op)] = int(total.group(1)) // int(n)
    return counts


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    program = [os.path.abspath(sys.argv[1])] + sys.argv[2:]
    with tempfile.TemporaryDirectory() as tmp:
        prefix = os.path.join(tmp, "callgrind")
        # Side by side, each in a directory of its own: the benchmark writes a
        # file.
        for d in ("counted", "timed"):
            os.mkdir(os.path.join(tmp, d))
        counted = subprocess.Popen(
            ["valgrind", "--tool=callgrind", "--collect-atstart=no", "-q",
             f"--callgrind-out-file={prefix}"] + program,
            cwd=os.path.join(tmp, "counted"), stdout=subprocess.DEVNULL)
        output = subprocess.run(program, cwd=os.path.join(tmp, "timed"),
                                check=True, stdout=subprocess.PIPE,
                                text=True).stdout
        if counted.wait() != 0:
            sys.exit("valgrind failed")
        counts = read_dumps(prefix)

    for line in output.splitlines():
        if line == "# instruction counter not available":
            line = "# instructions counted with callgrind"
        elif line and not line.startswith("#"):
            w, op, ns, _, size, fnv = line.split()
            if (w, op) not in counts:
                sys.exit(f"no count for {w} {op}: was the benchmark built with "
                         "valgrind/callgrind.h?")
            line = f"{w} {op} {ns} {counts[(w, op)]} {size} {fnv}"
        print(line)


if __name__ == "__main__":
    main()
