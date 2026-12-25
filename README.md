# Homefire

Homefire will be a private AI chat app that runs entirely on your own computer: open it, pick a model and start chatting. The engine that runs the model is being written from scratch in C++20, with no inference library underneath.

**Status: early.** It can download a model and answer a question in the terminal. The app with its chat window comes later.

## Build it on a Mac

1. Install the tools. You need Apple's command line tools and [Homebrew](https://brew.sh).

   ```bash
   xcode-select --install
   brew install cmake ninja
   ```

2. Build the engine and run it. The first time, this also downloads the small libraries it uses: nlohmann/json and CLI11, plus GoogleTest and cpp-httplib for the tests.

   ```bash
   cmake -S engine -B build -G Ninja
   cmake --build build
   ./build/homefire --version
   ```

3. Run the tests.

   ```bash
   ctest --test-dir build --output-on-failure
   ```

## Download a model

```bash
./build/homefire download SmolLM2-135M-Instruct
```

The model goes into `~/Library/Application Support/Homefire/models`. You can stop at any time with Ctrl-C, and the same command continues from there.

| Model | Download | Meant for |
|---|---|---|
| [SmolLM2-135M-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-135M-Instruct) | 271 MB | Development and tests. Fast, but its answers are poor |
| [SmolLM2-360M-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-360M-Instruct) | 726 MB | Computers with little memory |
| [SmolLM2-1.7B-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-1.7B-Instruct) | 3.42 GB | Real chatting |

All three come from Hugging Face under the Apache 2.0 license. Their files are never stored in this repository.

## Ask a question

```bash
./build/homefire chat --model SmolLM2-135M-Instruct "What is the capital of France?"
```

The answer appears word by word. This is one of them, on a MacBook with an M2 chip:

```text
The capital of France is Paris. It is a city known for its historical landmarks, culture, and cultural institutions. Paris is a major global city, and it is the political, economic, and cultural center of France.

44 tokens at 86.0 per second, the first one after 0.30 s. The prompt has 37 tokens. --seed 7 gives this answer again.
```

This is the smallest model, so expect wrong and odd answers. `./build/homefire chat --help` lists the settings, such as the temperature and the longest answer.

The engine keeps every weight as a 32-bit number for now. The 1.7B model would need about 7 GB of free memory for that, so it has to wait until the engine can use smaller numbers.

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

- [How the project is organised](docs/architecture.md)
- [How the engine's answers are checked](scripts/README.md)
- [MIT license](LICENSE)
