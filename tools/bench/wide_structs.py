#!/usr/bin/env python3
"""Compile-time benchmark for wide structs.

Generates N structs with many members and one operation per struct, compiles
the file once, and prints CPU seconds, peak memory and the size of the text
section. The compiler's exit code is checked: a failed compile is reported as
a failure, never as a time.

Examples:
  wide_structs.py --cxx g++-16 --std c++17                       # legacy
  wide_structs.py --cxx g++-16 --std c++26                       # packs
  wide_structs.py --cxx g++-16 --std c++26 --flags=-freflection  # engine
  wide_structs.py --op type_hash --opt -O0
"""

import argparse
import os
import random
import resource
import subprocess
import sys
import tempfile

OPS = {
    "serialize": "{{ auto b = cista::serialize(v); (void)b; }}",
    "serialize+deserialize": (
        "{{ auto b = cista::serialize(v);"
        " auto const* p = cista::deserialize<{t}>(b); (void)p; }}"
    ),
    "hashing": "{{ auto h = cista::hashing<{t}>{{}}(v); (void)h; }}",
    "type_hash": "{{ auto h = cista::type_hash<{t}>(); (void)h; }}",
    "static_type_hash": (
        "{{ constexpr auto h = cista::static_type_hash<{t}>(); (void)h; }}"
    ),
    "equal_to": "{{ auto e = cista::equal_to<{t}>{{}}(v, v); (void)e; }}",
    "headers": "",
}


def generate(structs, mmin, mmax, op, seed):
    rnd = random.Random(seed)
    out = [
        "#include <cstdint>",
        '#include "cista/serialization.h"',
        '#include "cista/hashing.h"',
        '#include "cista/equal_to.h"',
        "namespace data = cista::offset;",
        "struct nested_t { std::uint32_t a; std::uint32_t b; double c; };",
    ]
    names = []
    for i in range(structs):
        n = rnd.randint(mmin, mmax)
        members = []
        for k in range(n):
            r = rnd.random()
            if r < 0.76:
                t = rnd.choice(
                    ["std::uint8_t", "std::uint16_t", "std::uint32_t",
                     "std::uint64_t", "std::int32_t", "double", "float"])
            elif r < 0.84:
                t = "data::string"
            elif r < 0.90:
                t = "data::vector<std::uint32_t>"
            elif r < 0.96:
                t = "nested_t"
            else:
                t = "data::vector<nested_t>"
            members.append(f"  {t} m{k};")
        name = f"wide{i}"
        names.append(name)
        out.append(f"struct {name} {{\n" + "\n".join(members) + "\n};")
    out.append("int main() {")
    for name in names:
        if OPS[op]:
            out.append(f"  {{ {name} v{{}}; " + OPS[op].format(t=name) + " }")
    out.append("}")
    return "\n".join(out) + "\n"


def text_size(obj):
    try:
        res = subprocess.run(["size", "-A", obj], capture_output=True,
                             text=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return -1
    total = 0
    for line in res.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0].startswith(".text"):
            total += int(parts[1])
    return total


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--cxx", default=os.environ.get("CXX", "g++"))
    ap.add_argument("--std", default="c++17")
    ap.add_argument("--flags", default="", help="extra compiler flags")
    ap.add_argument("--opt", default="-O0")
    ap.add_argument("--op", default="serialize+deserialize", choices=OPS)
    ap.add_argument("--structs", type=int, default=30)
    ap.add_argument("--members-min", type=int, default=50)
    ap.add_argument("--members-max", type=int, default=80)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--include", default=os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "..", "include"))
    ap.add_argument("--keep", action="store_true", help="keep the source")
    ap.add_argument("--perf", action="store_true",
                    help="also count the compiler's instructions (perf stat);"
                         " unlike CPU time this does not depend on the load"
                         " of the machine")
    args = ap.parse_args()

    src = generate(args.structs, args.members_min, args.members_max, args.op,
                   args.seed)
    with tempfile.TemporaryDirectory() as d:
        cc = os.path.join(d, "wide.cc")
        obj = os.path.join(d, "wide.o")
        with open(cc, "w") as f:
            f.write(src)
        if args.keep:
            with open("wide_structs_generated.cc", "w") as f:
                f.write(src)
        cmd = [args.cxx, f"-std={args.std}", args.opt, "-c", cc, "-o", obj,
               "-I", args.include] + args.flags.split()
        perf_out = os.path.join(d, "perf.txt")
        if args.perf:
            cmd = ["perf", "stat", "-x", ",", "-e", "instructions:u", "-o",
                   perf_out] + cmd
        before = resource.getrusage(resource.RUSAGE_CHILDREN)
        res = subprocess.run(cmd, capture_output=True, text=True)
        after = resource.getrusage(resource.RUSAGE_CHILDREN)
        cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime -
                                                    before.ru_stime)
        if res.returncode != 0:
            sys.stderr.write(res.stderr[-4000:])
            print(f"FAILED op={args.op} std={args.std} flags='{args.flags}' "
                  f"opt={args.opt} exit={res.returncode}")
            return 1
        mem_mb = after.ru_maxrss / 1024.0  # Linux: KiB
        size = text_size(obj)
        instr = ""
        if args.perf:
            with open(perf_out) as f:
                for line in f:
                    if "instructions" in line:
                        instr = f" compiler_instructions={line.split(',')[0]}"
        print(f"op={args.op} std={args.std} flags='{args.flags}' "
              f"opt={args.opt} cpu_s={cpu:.2f} peak_mb={mem_mb:.0f} "
              f"text_bytes={size}{instr}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
