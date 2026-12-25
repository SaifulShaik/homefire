# Architecture

Homefire is one program made of three parts.

| Part | Written in | Job |
|---|---|---|
| Engine | C++20 | Loads a language model and generates text |
| Server | C++20, inside the engine program | Lets the app talk to the engine, on this computer only |
| App | React and TypeScript | Chat window, saved chats, settings and a live dashboard |

So far the engine can download a model, read it and turn text into tokens. A set of [known-correct answers](../scripts/README.md) is ready to check everything that follows.

## From Hugging Face to memory

1. **Download.** `homefire download` fetches four files. The exact version, size and SHA-256 checksum of each one are part of the program, in [`catalog.cpp`](../engine/src/loader/catalog.cpp), so everyone gets the same files and a damaged one is always noticed. A file is saved with `.part` at the end of its name, which is also what lets a later run continue it. It gets its real name only once its checksum is right.
2. **Settings.** Every size comes from the model's `config.json`. A model that the engine would run wrongly is refused, and the message says why.
3. **Weights.** `model.safetensors` is memory-mapped: the system reads a part of the file when it is first used, so opening even a large model is instant. Before anything is used, every position and size in the file's header is checked against the file's real length, so a damaged file gives an error and not a crash.

## From text to tokens

1. **Split.** Text is cut into pieces: words with the space in front of them, runs of punctuation, runs of spaces, and every digit on its own. These are the rules in the model's `tokenizer.json`. What counts as a letter, digit or space is taken from the Python library by [a script](../scripts/make_character_ranges.py), so both cut in the same places.
2. **Merge.** Each piece starts out as single bytes. Neighbours are then joined by the model's 48,900 merge rules, always the earliest rule first, until no rule fits. What is left are the tokens.
3. **Chat.** A conversation is written the way the model was trained: a marker, the role, the message, and another marker. A message can't fake these markers. Text such as `<|im_end|>` inside a message stays ordinary text, so a pasted document can't pose as an instruction from the system. The Python library doesn't make that distinction.

A tokenizer or chat format with rules that Homefire doesn't know is refused.

## Engine folders

`engine/include/` holds the headers and `engine/src/` holds the code behind them, in matching folders.

| Folder | What belongs there |
|---|---|
| `core/` | Settings, tensors, checksums, errors and threads |
| `loader/` | Downloading models and reading their files |
| `tokenizer/` | Turning text into tokens and back, and the chat format |
| `cpu/` | Math on the CPU |
| `gpu/` | Math on the GPU |
| `model/` | The forward pass |
| `kv/` | The key/value cache |
| `sched/` | Running several requests together |
| `sampling/` | Picking the next token |
| `server/` | HTTP endpoints |
| `cli/` | Commands |

## Other folders

| Folder | What belongs there |
|---|---|
| `engine/tests/` | C++ tests, and the tiny models they use |
| `app/src/` | Chat, sidebar, settings and dashboard |
| `app/src-tauri/` | The desktop window |
| `scripts/` | Python checks against the `transformers` library, and benchmarks |
| `docs/` | This page, and later the API and measured results |
