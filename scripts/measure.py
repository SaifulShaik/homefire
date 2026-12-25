"""Measures how fast the engine is on this computer and writes docs/results.md.

    python3 scripts/measure.py models/SmolLM2-135M-Instruct

Takes about a minute. Close other programs first, because they slow it down too.
"""

import argparse
import datetime
import json
import os
import platform
import re
import statistics
import subprocess
from pathlib import Path

PROJECT = Path(__file__).resolve().parent.parent
ENGINE = PROJECT / "build" / "homefire"


def output_of(*command):
    return subprocess.run(command, capture_output=True, text=True, check=True).stdout.strip()


def computer():
    """What matters for the speed. Nothing that says whose computer it is."""
    if platform.system() == "Darwin":
        power = "battery" if "Battery Power" in output_of("pmset", "-g", "batt") else "mains"
        fast = output_of("sysctl", "-n", "hw.perflevel0.physicalcpu")
        slow = os.cpu_count() - int(fast)
        cores = f"{fast} fast cores and {slow} slow ones" if slow else f"{fast} cores"
        return {
            "Processor": f"{output_of('sysctl', '-n', 'machdep.cpu.brand_string')}, {cores}",
            "Memory": f"{int(output_of('sysctl', '-n', 'hw.memsize')) / 2**30:.0f} GB",
            "System": f"macOS {platform.mac_ver()[0]}",
            "Power": power,
        }
    model = re.search(r"model name\s*:\s*(.*)", Path("/proc/cpuinfo").read_text())
    return {
        "Processor": f"{model[1] if model else platform.machine()}, {os.cpu_count()} threads",
        "Memory": f"{os.sysconf('SC_PHYS_PAGES') * os.sysconf('SC_PAGE_SIZE') / 2**30:.0f} GB",
        "System": f"{platform.system()} {platform.release()}",
    }


def measure(model, threads, rounds):
    options = ["--threads", str(threads), "--rounds", str(rounds), "--json"]
    return json.loads(output_of(ENGINE, "measure", "--model", model, *options))


def table(header, rows):
    lines = [header, ["---"] + ["---:"] * (len(header) - 1), *rows]
    return "\n".join("| " + " | ".join(line) + " |" for line in lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("model", type=Path, help="the folder of the model")
    parser.add_argument("--rounds", type=int, default=3)
    arguments = parser.parse_args()

    usual = int(re.search(r"Usually (\d+) on this computer", output_of(ENGINE, "measure", "--help").replace("\n", " "))[1])
    counts = sorted({1, 2, usual, os.cpu_count()})
    found = {count: [] for count in counts}
    # Once up and once down, so that a computer that gets warm or busy doesn't favour one of them.
    for count in counts + counts[::-1]:
        print(f"{count} threads", flush=True)
        found[count].append(measure(arguments.model, count, arguments.rounds))

    def speed(count, what):
        return statistics.median(value for run in found[count] for value in run[what])

    def speed_cell(count, what):
        return f"{speed(count, what):.0f} ({speed(count, what) / speed(1, what):.1f}x)"

    def share(count, what, part):
        return f"{100 * statistics.mean(run[what][part] for run in found[count]):.0f}%"

    first = found[usual][0]
    memory = max(run["memory_bytes_per_second"] for runs in found.values() for run in runs)
    limit = memory / first["bytes_per_token"]
    settings = {
        "Model": f"{arguments.model.name}, float32",
        **computer(),
        "Engine": output_of(ENGINE, "--version"),
        "Test": f"Read {first['read_tokens']} tokens, then write {first['written_tokens']}. Middle of {2 * arguments.rounds} rounds",
        "Date": datetime.date.today().isoformat(),
    }
    parts = list(first["reading_parts"])
    parts.sort(key=lambda part: -found[1][0]["writing_parts"][part])

    text = f"""# Measured results

One script makes this whole page, so anybody can repeat it:

```bash
python3 scripts/measure.py models/{arguments.model.name}
```

{table(["", ""], [[name, value] for name, value in settings.items()]).replace("---:", "---")}

## Speed

In tokens per second. Reading is what the model does with a question before the first word appears. Writing is the answer itself.

{table(["Threads", "Reading", "Writing"], [[f"{count}, the usual number here" if count == usual else str(count), speed_cell(count, "reading"), speed_cell(count, "writing")] for count in counts])}

The answers are exactly the same with every number of threads. A test compares them down to the last bit.

## Where the time goes

{table(["", "Reading, 1 thread", f"Reading, {usual} threads", "Writing, 1 thread", f"Writing, {usual} threads"], [[part] + [share(count, what, part) for what in ("reading_parts", "writing_parts") for count in (1, usual)] for part in parts])}

## Why writing gains less

For every token it writes, the engine needs all {first["bytes_per_token"] / 1e9:.2f} GB of the model once. The memory of this computer delivers at most {memory / 1e9:.0f} GB per second, to all cores together. That makes {limit:.0f} tokens per second the most that is possible, and the engine reaches {speed(usual, "writing"):.0f}, which is {100 * speed(usual, "writing") / limit:.0f}% of it. Only smaller numbers in the model can raise this limit.

When reading, up to 32 tokens share one trip through the model, so there the cores are what counts.
"""
    (PROJECT / "docs" / "results.md").write_text(text, encoding="utf-8")
    print("Written to docs/results.md")


if __name__ == "__main__":
    main()
