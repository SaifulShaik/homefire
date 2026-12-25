# Homefire

Homefire will be a private AI chat app that runs entirely on your own computer: open it, pick a model and start chatting. The engine that runs the model is being written from scratch in C++20, with no inference library underneath.

**Status: just started.** The engine program builds and prints its version. It can't load a model or chat yet.

## Build it on a Mac

1. Install the tools. You need Apple's command line tools and [Homebrew](https://brew.sh).

   ```bash
   xcode-select --install
   brew install cmake ninja
   ```

2. Build the engine and run it. The first time, this also downloads two small libraries it uses, nlohmann/json and GoogleTest.

   ```bash
   cmake -S engine -B build -G Ninja
   cmake --build build
   ./build/homefire --version
   ```

3. Run the tests.

   ```bash
   ctest --test-dir build --output-on-failure
   ```

## Models

Homefire is being built for three models from Hugging Face, all under the Apache 2.0 license: [SmolLM2-135M-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-135M-Instruct), [SmolLM2-360M-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-360M-Instruct) and [SmolLM2-1.7B-Instruct](https://huggingface.co/HuggingFaceTB/SmolLM2-1.7B-Instruct). Their files are never stored in this repository.

## More

- [How the project is organised](docs/architecture.md)
- [How the engine's answers are checked](scripts/README.md)
- [MIT license](LICENSE)
