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


def usual_choices():
    """The number of threads and the instructions the engine takes by itself."""
    help_text = " ".join(output_of(ENGINE, "measure", "--help").split())
    return int(re.search(r"cores to use\. Usually (\d+)", help_text)[1]), re.search(r"for the math\. Usually (\w+)", help_text)[1]


def measure(model, threads, instructions, rounds):
    options = ["--threads", str(threads), "--instructions", instructions, "--rounds", str(rounds), "--json"]
    return json.loads(output_of(ENGINE, "measure", "--model", model, *options))


def table(header, rows):
    lines = [header, ["---"] + ["---:"] * (len(header) - 1), *rows]
    return "\n".join("| " + " | ".join(line) + " |" for line in lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("model", type=Path, help="the folder of the model")
    parser.add_argument("--rounds", type=int, default=3)
    arguments = parser.parse_args()

    threads, instructions = usual_choices()
    first, usual = (1, "plain"), (threads, instructions)
    settings = [first, (threads, "plain"), *((count, instructions) for count in sorted({1, threads, os.cpu_count()}))]
    settings = list(dict.fromkeys(settings))  # without repeating any, if the plain instructions are all there is
    found = {setting: [] for setting in settings}
    # Once up and once down, so that a computer that gets warm or busy doesn't favour one of them.
    for setting in settings + settings[::-1]:
        print("{} threads, {} instructions".format(*setting), flush=True)
        found[setting].append(measure(arguments.model, *setting, arguments.rounds))

    def speed(setting, what):
        return statistics.median(value for run in found[setting] for value in run[what])

    def row(setting):
        name = f"{setting[0]}, {setting[1]}" + (" (the usual choice here)" if setting == usual else "")
        return [name] + [f"{speed(setting, what):.0f} ({speed(setting, what) / speed(first, what):.1f}x)" for what in ("reading", "writing")]

    def share(setting, what, part):
        return f"{100 * statistics.mean(run[what][part] for run in found[setting]):.0f}%"

    def spread(setting, what):
        values = [value for run in found[setting] for value in run[what]]
        return (max(values) - min(values)) / statistics.median(values)

    widest = max(spread(setting, what) for setting in settings for what in ("reading", "writing"))
    test = found[usual][0]
    memory = max(run["memory_bytes_per_second"] for runs in found.values() for run in runs)
    limit = memory / test["bytes_per_token"]
    conditions = {
        "Model": f"{arguments.model.name}, float32",
        **computer(),
        "Engine": output_of(ENGINE, "--version"),
        "Test": f"Read {test['read_tokens']} tokens, then write {test['written_tokens']}. Middle of {2 * arguments.rounds} rounds",
        "Date": datetime.date.today().isoformat(),
    }
    parts = list(test["reading_parts"])
    parts.sort(key=lambda part: -found[first][0]["writing_parts"][part])
    columns = [(what, setting) for what in ("Reading", "Writing") for setting in (first, usual)]

    text = f"""# Measured results

One script makes this whole page, so anybody can repeat it:

```bash
python3 scripts/measure.py models/{arguments.model.name}
```

{table(["", ""], [[name, value] for name, value in conditions.items()]).replace("---:", "---")}

## Speed

In tokens per second. Reading is what the model does with a question before the first word appears. Writing is the answer itself.

{table(["Threads and instructions", "Reading", "Writing"], [row(setting) for setting in settings])}

Single rounds of the same row were up to {100 * widest:.0f}% apart, because other programs use the computer too. So small differences between two rows mean nothing.

"Plain" is code without any special instructions, for processors that have none of those the engine knows. The compiler still finds some use for vector instructions in it by itself.

With every number of threads, the answers are the same down to the last bit. Between the instructions there are tiny rounding differences. A test compares each of them with the original model in Python, with the same limit for all.

## Where the time goes

{table([""] + [f"{what}: {setting[0]}, {setting[1]}" for what, setting in columns], [[part] + [share(setting, what.lower() + "_parts", part) for what, setting in columns] for part in parts])}

## Why writing gains less

For every token it writes, the engine needs all {test["bytes_per_token"] / 1e9:.2f} GB of the model once. The memory of this computer delivers at most {memory / 1e9:.0f} GB per second, to all cores together. That makes {limit:.0f} tokens per second the most that is possible, and the engine reaches {speed(usual, "writing"):.0f}, which is {100 * speed(usual, "writing") / limit:.0f}% of it. Only smaller numbers in the model can raise this limit.

When reading, up to 32 tokens share one trip through the model, so there the processor is what counts: its cores, and how much each of them does at once.
"""
    (PROJECT / "docs" / "results.md").write_text(text, encoding="utf-8")
    print("Written to docs/results.md")


if __name__ == "__main__":
    main()
