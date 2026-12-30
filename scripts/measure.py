"""Measures how fast the engine is on this computer and writes docs/results.md.

    python3 scripts/measure.py models/SmolLM2-135M-Instruct models/SmolLM2-1.7B-Instruct

The first model is measured with all settings, the others only with the usual ones. Takes about two
minutes for a small model, and about eight more for the 1.7B model. Close other programs first, because they slow it down too.
"""

import argparse
import datetime
import json
import os
import platform
import re
import statistics
import subprocess
import threading
import time
import urllib.request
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
    """The number of threads, the instructions and the bits the engine takes by itself."""
    help_text = " ".join(output_of(ENGINE, "measure", "--help").split())
    return (int(re.search(r"cores to use\. Usually (\d+)", help_text)[1]),
            re.search(r"for the math\. Usually (\w+)", help_text)[1],
            int(re.search(r"less exact\. Usually (\d+)", help_text)[1]))


def measure(model, setting, rounds, device="cpu"):
    threads, instructions, bits = setting
    options = ["--device", device, "--threads", str(threads), "--instructions", instructions, "--bits", str(bits), "--rounds", str(rounds), "--json"]
    return json.loads(output_of(ENGINE, "measure", "--model", model, *options))


def compare(model):
    return json.loads(output_of(ENGINE, "compare", "--model", model, "--text", PROJECT / "docs" / "architecture.md", "--json"))


class Server:
    """The engine as other programs use it, with one model loaded."""

    def __init__(self, model, device):
        self.program = subprocess.Popen([ENGINE, "serve", "--port", "0", "--device", device, "--model", model], stdout=subprocess.PIPE, text=True)
        self.address = re.search(r"http://[\d.:]+", self.program.stdout.readline())[0].rstrip(".")
        while json.load(urllib.request.urlopen(self.address + "/health"))["status"] == "loading":
            time.sleep(0.1)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.program.terminate()
        self.program.wait()

    def ask(self, messages, max_tokens):
        body = {"messages": messages, "temperature": 0, "max_tokens": max_tokens}
        request = urllib.request.Request(self.address + "/v1/chat/completions", json.dumps(body).encode(), {"Content-Type": "application/json"})
        return json.load(urllib.request.urlopen(request))


QUESTIONS = ["Tell me about the history of bread.", "How does a volcano work?", "Write a story about a lighthouse.",
             "Explain how a bicycle stays upright.", "What should I see in Iceland?", "Describe how rain forms.",
             "Why do cats purr?", "How is glass made?"]


def measure_together(server):
    """How many tokens per second come out if the same questions are asked one after the other, and all at once."""
    results, answers = {}, {}
    # Afterwards the cache knows the questions, so both ways only have to write.
    for question in QUESTIONS:
        server.ask([{"role": "user", "content": question}], 1)
    for way in ("one after the other", "all at once"):
        def ask(i):
            answers[way, i] = server.ask([{"role": "user", "content": QUESTIONS[i]}], 100)

        threads = [threading.Thread(target=ask, args=(i,)) for i in range(len(QUESTIONS))]
        start = time.perf_counter()
        for thread in threads:
            thread.start()
            if way == "one after the other":
                thread.join()
        for thread in threads:
            thread.join()
        written = sum(answers[way, i]["usage"]["completion_tokens"] for i in range(len(QUESTIONS)))
        results[way] = written / (time.perf_counter() - start)
    texts = [[answers[way, i]["choices"][0]["message"]["content"] for i in range(len(QUESTIONS))] for way in results]
    return results, sum(a == b for a, b in zip(*texts))


def measure_follow_up(server):
    """How long the first word of a second question takes, if the chat so far is still in the cache and if it isn't."""
    text = (PROJECT / "docs" / "architecture.md").read_text()[:4000]
    times = {True: [], False: []}
    for i in range(3):
        for known in (True, False):
            chat = [{"role": "user", "content": f"Text {i} {known}: {text}"}]
            if known:
                chat.append({"role": "assistant", "content": server.ask(chat, 20)["choices"][0]["message"]["content"]})
            else:
                chat.append({"role": "assistant", "content": "I have read it."})
            answer = server.ask([*chat, {"role": "user", "content": "What is it about?"}], 5)
            times[known].append(answer["timings"]["first_token_seconds"])
            tokens = answer["usage"]["prompt_tokens"]
    return statistics.median(times[True]), statistics.median(times[False]), tokens


def table(header, rows):
    lines = [header, ["---"] + ["---:"] * (len(header) - 1), *rows]
    return "\n".join("| " + " | ".join(line) + " |" for line in lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("models", type=Path, nargs="+", help="the folders of the models")
    parser.add_argument("--rounds", type=int, default=3)
    arguments = parser.parse_args()
    main_model, *others = arguments.models

    usual = threads, instructions, bits = usual_choices()
    first = (1, "plain", 32)
    # Each row changes one thing.
    settings = [first, (threads, "plain", 32), (threads, instructions, 32), usual, (threads, instructions, 4),
                (1, instructions, bits), (os.cpu_count(), instructions, bits)]
    settings = list(dict.fromkeys(settings))  # without repeating any, if the plain instructions are all there is
    jobs = [(main_model, setting) for setting in settings]
    jobs += [(model, (threads, instructions, fewer)) for model in others for fewer in (8, 4)]
    found = {job: [] for job in jobs}
    # Once up and once down, so that a computer that gets warm or busy doesn't favour one of them.
    for job in jobs + jobs[::-1]:
        print("{}: {} threads, {} instructions, {} bits".format(job[0].name, *job[1]), flush=True)
        found[job].append(measure(*job, arguments.rounds))
    devices = ["cpu"]
    on_gpu = {}
    try:
        for job in [(model, (threads, instructions, fewer)) for model in arguments.models for fewer in (8, 4)] * 2:
            print("{}: graphics chip, {} bits".format(job[0].name, job[1][2]), flush=True)
            on_gpu.setdefault(job, []).append(measure(*job, arguments.rounds, "gpu"))
        devices.append("gpu")
    except subprocess.CalledProcessError as error:
        print(error.stderr)  # says why there is none

    print("Comparing the answers", flush=True)
    losses = {model: compare(model) for model in arguments.models}

    print("Asking several questions at once, and follow-up questions", flush=True)
    chats = {}
    for model in arguments.models:
        for device in devices:
            with Server(model, device) as server:
                chats[model, device] = *measure_together(server), measure_follow_up(server)

    names = {"cpu": "processor", "gpu": "graphics chip"}

    def chat_row(model, device):
        together, same, (known, unknown, tokens) = chats[model, device]
        alone, at_once = together.values()
        return [f"{model.name}, {names[device]}", f"{alone:.0f}", f"{at_once:.0f} ({at_once / alone:.1f}x)", f"{same} of {len(QUESTIONS)}",
                f"{unknown:.2f} s", f"{known:.2f} s"]

    def speed(job, what):
        return statistics.median(value for run in found[job] for value in run[what])

    def gpu_row(job):
        model, (_, _, fewer) = job
        line = [f"{model.name}, {fewer} bits"]
        for what in ("reading", "writing"):
            chip = statistics.median(value for run in on_gpu[job] for value in run[what])
            line += [f"{speed(job, what):.0f}", f"{chip:.0f} ({chip / speed(job, what):.1f}x)"]
        return line

    gpu_part = f"""## Processor and graphics chip

The same models on both, in tokens per second. The graphics chip is this computer's {next(iter(on_gpu.values()))[0]["gpu"]}, used through Metal. The engine takes it by itself for models of at least 1 GB that it can run. `--device cpu` and `--device gpu` choose one or the other.

{table(["Model", "Reading, processor", "Reading, graphics chip", "Writing, processor", "Writing, graphics chip"], [gpu_row(job) for job in on_gpu])}

Both use the same memory, and writing a single answer needs all weights from there for every token. So the graphics chip has no advantage there, and with a small model, starting it for every token costs more than it saves. When reading, 32 tokens share these weights, and then it can show how much faster it calculates. The rows of the processor are measured first, and a computer that gets warm becomes slower.

""" if len(devices) > 1 else ""

    def row(setting):
        job = (main_model, setting)
        name = "{}, {}, {} bits".format(*setting) + (" (the usual choice here)" if setting == usual else "")
        return [name] + [f"{speed(job, what):.0f} ({speed(job, what) / speed((main_model, first), what):.1f}x)" for what in ("reading", "writing")]

    def share(setting, what, part):
        return f"{100 * statistics.mean(run[what][part] for run in found[main_model, setting]):.0f}%"

    def spread(job, what):
        values = [value for run in found[job] for value in run[what]]
        return (max(values) - min(values)) / statistics.median(values)

    widest = max(spread(job, what) for job in jobs for what in ("reading", "writing"))
    memory = max(run["memory_bytes_per_second"] for runs in found.values() for run in runs)

    def loss_rows(model):
        rows = []
        for loss in losses[model]:
            job = (model, (threads, instructions, loss["bits"]))
            size = found[job][0]["bytes_per_token"]
            rows.append([f"{model.name}, {loss['bits']} bits", f"{loss['gigabytes']:.2f} GB", f"{speed(job, 'reading'):.0f}",
                         f"{speed(job, 'writing'):.0f}", f"{memory / size:.0f}",
                         f"{100 * loss['same_likeliest_token']:.1f}%" + ("" if loss["compared_with"] == 32 else " of 8 bits"),
                         f"{100 * loss['chance']:.2f}%"])
        return rows

    test = found[main_model, usual][0]
    conditions = {
        **computer(),
        "Engine": output_of(ENGINE, "--version"),
        "Test": f"Read {test['read_tokens']} tokens, then write {test['written_tokens']}. Middle of {2 * arguments.rounds} rounds",
        "Date": datetime.date.today().isoformat(),
    }
    parts = list(test["reading_parts"])
    parts.sort(key=lambda part: -found[main_model, first][0]["writing_parts"][part])
    columns = [(what, setting) for what in ("Reading", "Writing") for setting in (first, usual)]

    text = f"""# Measured results

One script makes this whole page, so anybody can repeat it:

```bash
python3 scripts/measure.py {" ".join("models/" + model.name for model in arguments.models)}
```

{table(["", ""], [[name, value] for name, value in conditions.items()]).replace("---:", "---")}

## Models and bits

The original weights are 16-bit numbers. The engine can calculate with them as 32-bit numbers, which loses nothing, or pack them into 8 or 4 bits. {bits} is the usual choice. All speeds here are those of the processor, with {threads} threads and {instructions} instructions. They are in tokens per second.

{table(["Model", "Memory", "Reading", "Writing", "Writing at most", "Same likeliest token", "Chance of the right one"], [line for model in arguments.models for line in loss_rows(model)])}

- **Reading** is what the model does with a question before the first word appears. **Writing** is the answer itself.
- **Writing at most** is what the memory allows. Every token needs the whole model once, and the memory of this computer delivers at most {memory / 1e9:.0f} GB per second to all cores together.
- **Same likeliest token** says how often the token the model would pick is the same as with 32 bits, over {losses[main_model][0]["tokens"]} tokens of [architecture.md](architecture.md).{" A model that doesn't fit into the memory with 32 bits is compared with 8 bits instead." if any(model_losses[0]["bits"] != 32 for model_losses in losses.values()) else ""}
- **Chance of the right one** is how likely the model thought the token that really comes next in this text (geometric mean). It shows whether a different choice is also a worse one.
- The last two columns come from the chip that the engine takes by itself.

{gpu_part}## The processor, one change at a time

With {main_model.name}, in tokens per second.

{table(["Threads, instructions, bits", "Reading", "Writing"], [row(setting) for setting in settings])}

Single rounds of the same row were up to {100 * widest:.0f}% apart, because other programs use the computer too. So small differences between two rows mean nothing.

"Plain" is code without any special instructions, for processors that have none of those the engine knows. The compiler still finds some use for vector instructions in it by itself.

With every number of threads, the answers are the same down to the last bit. Between the instructions there are tiny rounding differences. With 32 bits, a test compares each of them with the original model in Python, with the same limit for all.

## Several questions and follow-up questions

Measured through the web server with the usual settings, in tokens per second for all answers together. Up to 100 tokens per answer.

{table(["Model", "8 questions, one after the other", "All at once", "Same answer both ways", "First word of a follow-up, chat not in the cache", "Chat still in the cache"], [chat_row(model, device) for model in arguments.models for device in devices])}

One trip through the model can write a token for every answer, so the weights come from the memory once for all of them. Each answer by itself is slower then, but all together are done sooner. The follow-up question comes after a chat of about {chats[main_model, "cpu"][2][2]} tokens. What the cache still knows of it isn't read again.

## Where the processor's time goes

{table([""] + ["{}: {}, {}, {} bits".format(what, *setting) for what, setting in columns], [[part] + [share(setting, what.lower() + "_parts", part) for what, setting in columns] for part in parts])}

When reading, up to 32 tokens share one trip through the model, so there the processor is what counts: its cores, and how much each of them does at once.
"""
    (PROJECT / "docs" / "results.md").write_text(text, encoding="utf-8")
    print("Written to docs/results.md")


if __name__ == "__main__":
    main()
