# Checking the engine's answers

This page is about whether the answers are right. How fast they come is measured by `python3 scripts/measure.py models/SmolLM2-135M-Instruct`, which needs nothing but Python, takes about a minute and writes [docs/results.md](../docs/results.md).

Homefire's engine is checked against Hugging Face's `transformers` library: the same prompts go through both, and the results have to match. These Python scripts make the known-correct half. You only need them to work on the engine, never to use the app.

## Set up once

Build the engine first, as the [main README](../README.md) describes. Then run these from the project's main folder. The last one downloads the smallest SmolLM2 model (271 MB), always the same version, so everyone compares against the same files.

```bash
python3 -m venv .venv
.venv/bin/pip install -r scripts/requirements.txt
./build/homefire download SmolLM2-135M-Instruct --folder models
```

## Make the answers

```bash
.venv/bin/python scripts/make_reference.py models/SmolLM2-135M-Instruct
```

This writes about 160 MB to `models/SmolLM2-135M-Instruct/reference/`. To confirm they are repeatable, make them all again and compare every byte with the saved ones:

```bash
.venv/bin/python scripts/make_reference.py models/SmolLM2-135M-Instruct --check
```

## The tiny models

`engine/tests/data/` holds two tiny models with random weights, together with their answers, so most tests run without any download. They only produce nonsense, but the math is the same. Both share a small tokenizer that follows the same rules as the real one.

| Model | Key/value heads | Output layer |
|---|---|---|
| `tiny-grouped-tied` | 2, shared by 4 query heads | Uses the embedding weights |
| `tiny-full-untied` | 4, one per query head | Has its own weights |

They only need remaking when a script changes:

```bash
.venv/bin/python scripts/make_tiny_models.py
.venv/bin/python scripts/make_reference.py engine/tests/data/tiny-grouped-tied
.venv/bin/python scripts/make_reference.py engine/tests/data/tiny-full-untied
```

## The character tables

`engine/src/tokenizer/character_ranges.cpp` lists which characters are letters, digits and spaces. It is made by a script too, and only needs remaking after a change of library version:

```bash
.venv/bin/python scripts/make_character_ranges.py
```

## What gets saved

`tokenizer.json` holds texts and chats with their tokens: hand-picked ones that are easy to get wrong, and random ones. The tokens come from the `tokenizers` library, which follows the model's `tokenizer.json` exactly. The `transformers` library doesn't. Version 5.27.1 loads this tokenizer without its rule for digits, which gives other tokens when several spaces or line breaks come before a number.

`manifest.json` holds the prompts and their token IDs, a checksum for every array, the name, shape and checksum of every weight, and the library versions used. Each prompt also has a safetensors file with these arrays, listed here in the order the model computes them:

| Array | What it is |
|---|---|
| `token_ids` | The prompt as numbers |
| `embeddings` | The vector for each token |
| `rope_cos`, `rope_sin` | The rotary position angles |
| `layer0.attention_norm` | First layer's input after RMSNorm |
| `layer0.query`, `layer0.key`, `layer0.value` | The three attention projections |
| `layer0.query_rotated`, `layer0.key_rotated` | The same, with positions applied |
| `layer0.attention_weights` | How much each token attends to each earlier one |
| `layer0.attention_mixed` | Values mixed by those weights |
| `layer0.attention_out` | Attention's final projection |
| `layer0.after_attention` | Layer input plus `attention_out` |
| `layer0.feed_forward_norm` | That sum after RMSNorm |
| `layer0.gate`, `layer0.up`, `layer0.gated` | Inside the feed-forward step |
| `layer0.feed_forward_out` | The feed-forward step's result |
| `layer0.output`, `layer1.output`, ... | The output of every layer |
| `final_norm`, `logits` | The last RMSNorm and the score of every possible next token |
| `exact.layer0.output`, ..., `exact.final_norm` | The same outputs, worked out in double precision |
| `greedy_tokens` | The likeliest token, chosen 50 times in a row |
| `greedy_gaps` | How far ahead of the runner-up each of those was |

The library rounds every step to float32. After ten layers that adds up to more than the engine is allowed to be off. So the script also works out every layer by hand in double precision, and the engine's layers are compared with these exact results. The script stops if the two ever differ by more than rounding can explain. The final scores are compared with the library's own.
