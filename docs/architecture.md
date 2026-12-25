# Architecture

Homefire is one program made of three parts.

| Part | Written in | Job |
|---|---|---|
| Engine | C++20 | Loads a language model and generates text |
| Server | C++20, inside the engine program | Lets the app talk to the engine, on this computer only |
| App | React and TypeScript | Chat window, saved chats, settings and a live dashboard |

So far the engine can download a model, read it and answer a question in the terminal. A set of [known-correct answers](../scripts/README.md) is ready to check everything that follows.

## From Hugging Face to memory

1. **Download.** `homefire download` fetches four files. The exact version, size and SHA-256 checksum of each one are part of the program, in [`catalog.cpp`](../engine/src/loader/catalog.cpp), so everyone gets the same files and a damaged one is always noticed. A file is saved with `.part` at the end of its name, which is also what lets a later run continue it. It gets its real name only once its checksum is right.
2. **Settings.** Every size comes from the model's `config.json`. A model that the engine would run wrongly is refused, and the message says why.
3. **Weights.** `model.safetensors` is memory-mapped: the system reads a part of the file when it is first used, so opening even a large model is instant. Before anything is used, every position and size in the file's header is checked against the file's real length, so a damaged file gives an error and not a crash.

## From text to tokens

1. **Split.** Text is cut into pieces: words with the space in front of them, runs of punctuation, runs of spaces, and every digit on its own. These are the rules in the model's `tokenizer.json`. What counts as a letter, digit or space is taken from the Python library by [a script](../scripts/make_character_ranges.py), so both cut in the same places.
2. **Merge.** Each piece starts out as single bytes. Neighbours are then joined by the model's 48,900 merge rules, always the earliest rule first, until no rule fits. What is left are the tokens.
3. **Chat.** A conversation is written the way the model was trained: a marker, the role, the message, and another marker. A message can't fake these markers. Text such as `<|im_end|>` inside a message stays ordinary text, so a pasted document can't pose as an instruction from the system. The Python library doesn't make that distinction.

A tokenizer or chat format with rules that Homefire doesn't know is refused.

## From tokens to scores

1. **Embeddings.** Every token starts as a row of numbers from a table that the model learned.
2. **Layers.** The rows go through all layers in turn, 30 of them in the smallest model.
3. **Scores.** The last rows are scaled to a common size once more and multiplied by the output weights. Smaller models use the embedding table for this a second time. The result is a score for each of the 49,152 tokens, and the highest one belongs to the likeliest next token.

The tests compare every step with Python. For SmolLM2-135M-Instruct, the scores are at most 0.0003 away from those of the `transformers` library, while they themselves reach 25. The likeliest next token is the same at all 414 positions of the nine test prompts.

## Inside one layer

A layer reads the rows and adds what it finds to them, in two steps:

1. **Attention** lets a token gather information from itself and the tokens before it. Each token gets a query, a key and a value. Its query is compared with the keys, and the better one fits, the more of that token's value is taken over. Queries and keys are first rotated by angles that depend on their position, which is how the model knows the order of the words. Several query heads can share one key/value head.
2. **Feed-forward** then works on each token by itself. It blows the row up to a longer one, lets a gate decide how much of each number gets through, and shrinks it again.

Before each step, a copy of the rows is scaled to a common size (RMSNorm). The math is in [`cpu/`](../engine/src/cpu), and the order of the steps is in [`model/forward.cpp`](../engine/src/model/forward.cpp). An observer can look at the result of every step, which is how the tests find the exact place where something goes wrong.

## Writing an answer

One run of the model only gives scores for the next token. An answer takes many runs:

1. **Reading.** The question goes through the model in parts of 32 tokens. The keys and values of every token are kept in a cache, so each new token only needs its own work, not another run of the whole text. The result is the same down to the last bit.
2. **Picking.** The scores become chances, and one token is picked at random. A low temperature favours the likely ones, and top-k and top-p leave the unlikely ones out. At temperature 0 the likeliest token always wins. The same seed gives the same answer.
3. **Showing.** Each token turns into text right away. A token can hold only a part of a character, such as a quarter of an emoji, so its bytes are held back until the character is complete. Text that could be the start of a stop string is held back too.
4. **Ending.** The answer ends when the model says so with a special token, at a stop string, at the limit that was set, or when the text is as long as the model can handle.

[`Generation`](../engine/src/sched/generation.cpp) does this in small steps, so it can be stopped after any of them.

The tests compare the first 50 tokens at temperature 0 with those of the `transformers` library. They are the same for all nine prompts, with the cache and without it.

## The server

`homefire serve` answers web requests, in the form that [the API](api.md) describes. Many of them can arrive at the same time, but only one thread ever touches the model: the engine thread.

1. A web request runs on a thread of its own. It checks the question and puts it into a line. Up to 32 questions can wait there.
2. The engine thread takes the first one and writes the answer in small steps. After every step it puts the news into a queue that belongs to this answer: it has started, there is new text, it is finished, or it failed.
3. The web request takes the news out of that queue and sends it on.

If the connection breaks, the web request cancels the answer. The engine looks for that before every step, so it stops almost at once and frees the memory. A question that is still waiting just leaves the line.

The server only listens on 127.0.0.1, an address that other computers can't reach. But every website runs in a browser on this computer, so it could still try. The server therefore looks at what the browser says about who is asking, and refuses everything but its own app. Programs that aren't browsers don't say anything, and are let in.

The line and the engine thread are in [`sched/engine.cpp`](../engine/src/sched/engine.cpp), and everything about web requests is in [`server/`](../engine/src/server).

The server also does three things that don't need the engine thread:

- **Saved chats.** Every chat is a file that only you can read. To save one, the server writes a temporary file, waits until it has really reached the disk, and then gives it the right name. That last part happens in a single step, so after a crash there is either the old chat or the new one. Killing the program 30 times in the middle of saving damaged none.
- **Downloads.** They run on a thread of their own, one at a time, and go on when the app is closed as long as the server runs.
- **Numbers.** The engine writes down what every step did and how long it took, and remembers the latest 10,000. The dashboard's numbers are worked out from these when somebody asks, so they cost the engine almost nothing.

Before a model is loaded, its size is compared with the computer's memory. A quarter has to stay free, because a computer without free memory comes to a standstill.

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
| `sched/` | The engine thread, and running several requests together |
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
| `docs/` | This page, the API, and later measured results |
