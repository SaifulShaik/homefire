# Architecture

Homefire is one program made of three parts.

| Part | Written in | Job |
|---|---|---|
| Engine | C++20 | Loads a language model and generates text |
| Server | C++20, inside the engine program | Lets the app talk to the engine, on this computer only |
| App | React and TypeScript | Chat window, saved chats, settings and a live dashboard |

You can chat with a model in the app, or ask it a question in the terminal. The engine's math is checked against [known-correct answers](../scripts/README.md).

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

## Several cores at once

Nearly all of the time goes into multiplying with the weights. Each number of a result depends on one row of the weights only, so different processor cores can work on different rows without getting in each other's way. The [workers](../engine/src/core/workers.cpp) are threads that do this together. They cut the work into small ranges, and each thread takes the next one as soon as it is free. That way a core that is slower, or busy with another program, doesn't hold up the others for long.

A single token needs hundreds of such pieces of work, each only a few millionths of a second long. Waking a sleeping thread would take longer than that, so the threads stay awake for a moment after each piece. When nobody is asking anything, they sleep and use no time at all.

Every number is still worked out by one thread, in the same order as before. So the results are the same down to the last bit, no matter how many threads there are, and a test makes sure of that.

## Several numbers at once

Each core can also do more in the same time. Processors have vector instructions, which add or multiply several numbers in one go. Which ones there are depends on the processor, so the innermost loops exist in three versions:

| Name | For |
| --- | --- |
| `neon` | 64-bit ARM processors, such as Apple's |
| `avx2` | Most Intel and AMD processors since about 2013, on macOS and Linux |
| `plain` | Every other processor. Simple code without any special instructions |

When the program starts, it asks the processor what it can do, and takes the fastest version. `--instructions plain` overrules that for `chat`, `serve` and `measure`.

Only a few loops have such versions: multiplying with the weights and comparing tokens (both are dot products), mixing the values of earlier tokens, turning scores into shares, and the activation function. `neon` and `avx2` share [the same code](../engine/include/cpu/vectors.h). [`neon.cpp`](../engine/src/cpu/neon.cpp) and [`avx2.cpp`](../engine/src/cpu/avx2.cpp) only say what eight numbers side by side are on their processor, and how to add or multiply them.

The largest part of the gain comes from working on several rows at a time. While reading, four rows of weights meet two tokens at once. So each number that is fetched from memory is used more than once, and the processor always has something to add while earlier additions are still on their way.

The versions round a little differently, so their results differ in the last digits. The tests compare each of them with Python, at every step and with the same limits. Within one version, a number comes out the same down to the last bit, no matter how the work was cut into pieces.

`avx2` hasn't run on a real Intel or AMD processor yet. It compiles for them, and it passed the tests on a Mac with its instructions imitated one by one. The loops for 8 and 4 bits have only been compiled for it, not run.

## Smaller numbers

The files of the models hold 16 bits for every weight. The engine usually packs them into 8 while it loads a model, and `--bits` chooses 4 or 32 instead. Every token that is written needs the whole model from memory once, so a smaller model is also a faster one.

[Packed weights](../engine/src/cpu/weights.cpp) come in blocks of 32 numbers. A block has one scale, stored with 32 bits, and its numbers are small whole numbers that say how many times the scale they are. With 8 bits, the scale is chosen so that the largest number of the block becomes 127. With 4 bits there are only 16 steps, so the engine tries 17 scales for each block and keeps the one with the smallest error. The embeddings, which also score every next token, always keep at least 8 bits.

Before a multiplication, the inputs are packed into 8 bits in the same way. Then the processor only has to multiply small whole numbers, which its vector instructions do 16 or 32 at a time. The products of a block are added up exactly, and only their sum becomes an ordinary number again. The cache of earlier tokens stays at 32 bits.

Such a model no longer gives exactly the numbers of the original, so the comparisons with Python use 32 bits. What the others lose is measured instead: `homefire compare` lets a model read a text with 32, 8 and 4 bits, and shows how often the likeliest next token is the same.

`homefire measure` shows how fast a model runs and where the time goes. [Measured results](results.md) has the numbers.

## The graphics chip

On a Mac with a chip made by Apple, the [whole model can run on its graphics part](../engine/src/gpu/runner.cpp), through Apple's Metal. The engine does that by itself if the model takes up at least 1 GB, fits, and has 8 or 4 bits. Smaller models write faster on the processor, because starting the graphics chip for every token takes longer than their math. `--device cpu` and `--device gpu` choose one or the other. Everything else about the engine stays the same.

- **Shared memory.** Both parts of the chip use the same memory. So the packed weights and the cache are there only once, and nothing gets copied.
- **One go.** Starting the graphics chip takes time. All steps of all layers go to it as one list, and the processor only looks up the embeddings before and picks the next token afterwards.
- **Reading.** [Its programs](../engine/src/gpu/kernels.metal) multiply tables of 8 x 8 numbers in one step, for 8 to 32 tokens at a time. This is where it is much faster than the processor.
- **Writing.** For a single token, each row of weights is cut into 8 pieces that different threads add up. With a large model, the memory is the limit here for both, and the processor is even a little faster.
- **The same answers.** Both programs add in the same order, so a result doesn't depend on what else is worked out at the same time. The inputs aren't packed into 8 bits like on the processor. So the two chips differ a little with packed weights, and an answer can take another turn. With 32 bits, a test compares the graphics chip with the original model in Python, with the same limit as for the processor.

If the graphics chip can't run a model, the engine takes the processor. If its memory runs out in the middle of an answer, the answer ends with a message that says so.

## Several answers at once

The [engine](../engine/src/sched/engine.cpp) works on up to 8 answers at the same time. Each trip through the model takes a token of every answer that is being written, and up to 32 tokens of the questions that are still being read. New questions join between two trips, and nobody has to wait until another answer is complete. The weights come from the memory once per trip, no matter how many answers use them, so all answers together are done much sooner. They don't influence each other: with greedy decoding, each one is the same as if it had been written alone, and a test makes sure of that.

The [cache](../engine/src/kv/cache.cpp) that remembers earlier tokens is handed out in blocks of 16 tokens, as the conversations grow. The model and the cache together never take more than three quarters of the computer's memory. If the blocks run out, the newest answer is paused and gives its blocks back. Later it reads its own text again and goes on as if nothing had happened.

When an answer ends, its full blocks stay for a while, up to an eighth of the computer's memory. A block has the tokens in it and the block before it as its name. If a later text begins with the same tokens, it takes these blocks and only reads the rest. That is what happens with every follow-up question, because it contains the whole chat so far. Those that weren't used for the longest time make room for new ones.

## The server

`homefire serve` answers web requests, in the form that [the API](api.md) describes. Many of them can arrive at the same time, but only one thread ever touches the model: the engine thread. The workers only help it with the math, and only when it asks.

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

## The app

The app is a web page that the server sends, so it comes from the same address as everything else and needs no internet. It is built with React, TypeScript, Vite and Tailwind CSS. There is no other library in it.

- **State.** [`chats.ts`](../app/src/chat/chats.ts) holds all chats and does everything that can happen to them. The page only draws what is in there. A question is saved before the model gets it, and an answer when it ends. If saving fails, the app says so and keeps the text until it works.
- **The engine.** The page asks `/health` every few seconds. When the engine stops, it says so, and when the engine is back, it goes on by itself: it loads the model that was used last and saves what couldn't be saved.
- **Models.** The page for them asks `/api/models` what is there, and more often while a download runs. The first start shows the same list, so there is only one way to get a model.
- **Settings.** The browser keeps them, not the chats. They are sent with every question, so a change counts from the next answer on, in old chats too. Only a chat that has instructions of its own keeps those. What the browser remembers is checked before it is used, and anything that makes no sense is replaced by the usual value.
- **Dashboard.** It listens to `/api/steps` and asks `/metrics` and `/api/cache` twice a second, only while the page is open. As soon as the connection breaks, all numbers disappear, and it tries again every second, so old numbers never look live. How likely each token was comes with every answer. The window remembers that for the latest 12 answers, and it isn't saved with the chats.
- **Answers as text.** A model can write anything, also HTML that tries to run a program in the page. So [`markdown.ts`](../app/src/chat/markdown.ts) turns an answer into plain data such as "a heading with this text", and the page draws that. Nothing a model writes ever becomes HTML. Links only work if they lead to a website or an email address, and pictures become links, because loading one would tell its website that you are reading this. As a second lock, the server tells the browser to run only the app's own files.
- **Long chats.** The app lets the engine leave out the oldest messages, and draws a line where the model's view of the chat begins.

The look is called "One sky". Every message is a star and every chat a constellation. Chats about the same subject are linked, and the prompt box stands on a planet's horizon, which glows while the engine works. Nothing in the sky is made up: each star, link and light stands for something in the chats. The models are stars too, and a larger file is a larger star.

- [`world.ts`](../app/src/sky/world.ts) decides what the sky looks like: the shape of each constellation, which chats share a subject, and where everything goes. The links come from comparing the words of the chats in the page itself, without asking the model, so they can miss something or link too much.
- [`painter.ts`](../app/src/sky/painter.ts) draws it on a canvas. It draws often only while something flies, and rarely otherwise, so that the computer's time goes to the engine.
- [`Sky.tsx`](../app/src/sky/Sky.tsx) puts the names on top as ordinary links and handles dragging and zooming. The list of chats leads to the same places, so nobody needs the sky to get around.

For people who have asked their computer for less motion, the sky stands still.

The app's tests use it like a person would: they start the real engine with a tiny model, open the page in the Chrome on this computer, and type, click and press keys. A small server in between can slow the engine down or cut an answer off, to see what the app does then. Another one stands in for Hugging Face, so that downloads can be slow, paused or refused without the internet. They also measure the contrast of every text, by day and by night, in a wide and a narrow window. For that they take a picture of the page without its letters and compare each text with what is really behind it, stars included.

## Engine folders

`engine/include/` holds the headers and `engine/src/` holds the code behind them, in matching folders.

| Folder | What belongs there |
|---|---|
| `core/` | Settings, tensors, checksums, errors and threads |
| `loader/` | Downloading models and reading their files |
| `tokenizer/` | Turning text into tokens and back, and the chat format |
| `cpu/` | Math on the CPU |
| `gpu/` | Math on the graphics chip of a Mac |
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
| `app/src/` | Chat, sky, sidebar, models, dashboard, settings and what they share |
| `app/tests/` | The app's tests, with the real engine and a real browser |
| `app/src-tauri/` | The desktop window |
| `scripts/` | Python checks against the `transformers` library, and benchmarks |
| `docs/` | This page, the API, and measured results |
