# Architecture

Homefire is one program made of three parts.

| Part | Written in | Job |
|---|---|---|
| Engine | C++20 | Loads a language model and generates text |
| Server | C++20, inside the engine program | Lets the app talk to the engine, on this computer only |
| App | React and TypeScript | Chat window, saved chats, settings and a live dashboard |

So far there is the program, which prints its version, and a set of [known-correct answers](../scripts/README.md) to check the engine against. The rest of this page says where each part will go.

## Engine folders

`engine/include/` holds the headers and `engine/src/` holds the code behind them, in matching folders.

| Folder | What belongs there |
|---|---|
| `core/` | Settings, tensors, errors and threads |
| `loader/` | Reading safetensors model files |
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
