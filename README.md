# Homefire

Homefire is a private AI chat app that runs entirely on your own computer. The engine that runs the model is written from scratch in C++20, with no inference library underneath.

**Status: early.** You can chat in the app or in the terminal, and watch the engine at work.

## Build it on a Mac

1. Install the tools. You need Apple's command line tools and [Homebrew](https://brew.sh).

   ```bash
   xcode-select --install
   brew install cmake ninja node
   ```

2. Build the engine and run it. The first time, this also downloads the small libraries it uses: nlohmann/json, cpp-httplib and CLI11, plus GoogleTest for the tests.

   ```bash
   cmake -S engine -B build -G Ninja
   cmake --build build
   ./build/homefire --version
   ```

3. Build the app. This downloads React, TypeScript, Vite and Tailwind CSS.

   ```bash
   npm --prefix app ci
   npm --prefix app run build
   ```

4. Run the tests, if you like. The app's tests need Google Chrome, and skip a few if it isn't there.

   ```bash
   ctest --test-dir build --output-on-failure
   npm --prefix app test
   ```

## Chat in the app

```bash
./build/homefire serve --open
```

This starts the engine and opens the app in your browser, at `http://127.0.0.1:4663`. Press Ctrl-C in the terminal to stop it.

The first time, the app offers you a model to download. After that it loads the model you used last, or the largest one that fits into your memory. A model is downloaded once, and then no internet is needed.

| Model | Download | Memory | Meant for |
|---|---|---|---|
| [SmolLM2-135M-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-135M-Instruct) | 271 MB | 0.1 GB | Development and tests. Fast, but its answers are poor |
| [SmolLM2-360M-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-360M-Instruct) | 726 MB | 0.4 GB | Computers with little memory |
| [SmolLM2-1.7B-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-1.7B-Instruct) | 3.42 GB | 1.8 GB | Real chatting |

All three come from Hugging Face under the Apache 2.0 license. Their files are never stored in this repository. On your computer they are in `~/Library/Application Support/Homefire/models`.

Every chat is a constellation, and every message in it is a star. Chats about the same subject are linked. On the start page you can drag and zoom this sky, and click a constellation to open its chat. The list on the left leads to the same chats.

Your chats are saved on this computer, in `~/Library/Application Support/Homefire/chats`, and nowhere else. If a chat gets too long for the model, the app leaves out the oldest messages and tells you.

At the bottom left are three more pages:

- **Models** shows what each model needs and whether it fits your computer. You can download, use and delete them there. A download can be paused, and goes on from the same place.
- **Settings** has your own instructions for the model, how adventurous its answers are, how long they can get, and day or night. Each setting explains itself, and all of them can be reset.
- **Dashboard** shows the engine live: how fast it reads and writes, how long each step takes, and which parts of the memory belong to which conversation. A button asks eight questions at once, so you can watch them being answered together. Pick an answer to see how sure the model was of each word.

Before the first word appears, the model has to read the whole chat. A MacBook with an M2 chip and 8 GB of memory reads about 1,100 tokens per second with the smallest model and writes about 240, on its processor. With the largest one, Homefire uses the graphics chip. It reads about 210 and writes about 20 there, while the processor reads about 80 and writes about 24. `--device cpu` and `--device gpu` choose one of them yourself. [Measured results](docs/results.md) has all numbers, and shows where the time goes.

## Ask a question in the terminal

```bash
./build/homefire chat --model SmolLM2-135M-Instruct "What is the capital of France?"
```

The answer appears word by word. This is one of them, on a MacBook with an M2 chip:

```text
The capital of France is Paris.

7 tokens at 293.8 per second, the first one after 0.03 s. The prompt has 37 tokens. --seed 7 gives this answer again.
```

This is the smallest model, so expect wrong and odd answers. If it isn't on your computer yet, `./build/homefire download SmolLM2-135M-Instruct` gets it. `./build/homefire chat --help` lists the settings, such as the temperature and the longest answer.

The engine packs the weights of a model into 8 bits each. `--bits 4` makes them smaller and faster, but the answers get worse. `--bits 32` keeps them exact, and then the 1.7B model takes up 6.4 GB of memory, which is too much for a computer with 8 GB, so Homefire refuses to load it there. [Measured results](docs/results.md) shows what each choice costs.

## Let other programs use it

```bash
./build/homefire serve --model SmolLM2-135M-Instruct
```

The address that the app uses is open to other programs on this computer too. Try it from a second terminal window:

```bash
curl -N http://127.0.0.1:4663/v1/chat/completions -H "Content-Type: application/json" -d '{"messages": [{"role": "user", "content": "What is the capital of France?"}], "stream": true}'
```

The answer arrives in small pieces while it is being written. If you stop `curl` with Ctrl-C, the engine stops working on it too.

The format is the one that OpenAI uses, so many existing tools work with it. The same address can also download, load and delete models, keep saved chats, and show what the engine is doing. [The API](docs/api.md) lists everything. Only programs on this computer can reach the server, and it refuses requests that come from a website.

## See how a model reads text

A model doesn't see letters or words. It sees tokens, which are numbers that stand for common pieces of text.

```bash
./build/homefire tokens --model SmolLM2-135M-Instruct "Hello there! It's 2026"
```

```text
  19556  "Hello"
    665  " there"
     17  "!"
    657  " It"
    506  "'s"
    216  " "
     34  "2"
     32  "0"
     34  "2"
     38  "6"
10 tokens
```

## More

- [The API](docs/api.md)
- [How the project is organised](docs/architecture.md)
- [Measured results](docs/results.md)
- [How the engine's answers are checked](scripts/README.md)
- [MIT license](LICENSE)

## Thanks

- To the makers of [SmolLM2](https://huggingface.co/collections/HuggingFaceTB/smollm2-6723884218bcda64b34d7db9) for the models.
- To the makers of [nlohmann/json](https://github.com/nlohmann/json), [cpp-httplib](https://github.com/yhirose/cpp-httplib), [CLI11](https://github.com/CLIUtils/CLI11), [GoogleTest](https://github.com/google/googletest) and [curl](https://curl.se/libcurl/), which do the work around the engine.
- To the makers of [React](https://react.dev), [TypeScript](https://www.typescriptlang.org), [Vite](https://vite.dev) and [Tailwind CSS](https://tailwindcss.com), which the app is built with.
- To [LLM-Inference-Engine](https://github.com/joezhuo2/LLM-Inference-Engine), a project with the same goal for NVIDIA GPUs. The idea to let only a limited number of questions wait, and to tell everybody else to try again, comes from there.
