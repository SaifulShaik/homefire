# Measured results

One script makes this whole page, so anybody can repeat it:

```bash
python3 scripts/measure.py models/SmolLM2-135M-Instruct models/SmolLM2-1.7B-Instruct
```

|  |  |
| --- | --- |
| Processor | Apple M2, 4 fast cores and 4 slow ones |
| Memory | 8 GB |
| System | macOS 27.0 |
| Power | battery |
| Engine | homefire 0.1.0 |
| Test | Read 256 tokens, then write 64. Middle of 6 rounds |
| Date | 2026-12-29 |

## Models and bits

The original weights are 16-bit numbers. The engine can calculate with them as 32-bit numbers, which loses nothing, or pack them into 8 or 4 bits. 8 is the usual choice. All speeds here are those of the processor, with 4 threads and neon instructions. They are in tokens per second.

| Model | Memory | Reading | Writing | Writing at most | Same likeliest token | Chance of the right one |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| SmolLM2-135M-Instruct, 32 bits | 0.54 GB | 794 | 98 | 123 | 100.0% | 2.71% |
| SmolLM2-135M-Instruct, 8 bits | 0.15 GB | 1116 | 237 | 438 | 97.5% | 2.70% |
| SmolLM2-135M-Instruct, 4 bits | 0.10 GB | 1132 | 310 | 675 | 74.7% | 2.33% |
| SmolLM2-1.7B-Instruct, 8 bits | 1.93 GB | 82 | 24 | 34 | 100.0% of 8 bits | 4.46% |
| SmolLM2-1.7B-Instruct, 4 bits | 1.12 GB | 84 | 38 | 59 | 81.2% of 8 bits | 3.92% |

- **Reading** is what the model does with a question before the first word appears. **Writing** is the answer itself.
- **Writing at most** is what the memory allows. Every token needs the whole model once, and the memory of this computer delivers at most 66 GB per second to all cores together.
- **Same likeliest token** says how often the token the model would pick is the same as with 32 bits, over 2048 tokens of [architecture.md](architecture.md). A model that doesn't fit into the memory with 32 bits is compared with 8 bits instead.
- **Chance of the right one** is how likely the model thought the token that really comes next in this text (geometric mean). It shows whether a different choice is also a worse one.
- The last two columns come from the graphics chip for 8 and 4 bits, and from the processor for 32 bits.

## Processor and graphics chip

The same models on both, in tokens per second. The graphics chip is this computer's Apple M2, used through Metal. The engine takes it by itself for models of at least 1 GB that it can run. `--device cpu` and `--device gpu` choose one or the other.

| Model | Reading, processor | Reading, graphics chip | Writing, processor | Writing, graphics chip |
| --- | ---: | ---: | ---: | ---: |
| SmolLM2-135M-Instruct, 8 bits | 1116 | 1443 (1.3x) | 237 | 111 (0.5x) |
| SmolLM2-135M-Instruct, 4 bits | 1132 | 1365 (1.2x) | 310 | 106 (0.3x) |
| SmolLM2-1.7B-Instruct, 8 bits | 82 | 211 (2.6x) | 24 | 21 (0.9x) |
| SmolLM2-1.7B-Instruct, 4 bits | 84 | 214 (2.6x) | 38 | 29 (0.8x) |

Both use the same memory, and writing a single answer needs all weights from there for every token. So the graphics chip has no advantage there, and with a small model, starting it for every token costs more than it saves. When reading, 32 tokens share these weights, and then it can show how much faster it calculates. The rows of the processor are measured first, and a computer that gets warm becomes slower.

## The processor, one change at a time

With SmolLM2-135M-Instruct, in tokens per second.

| Threads, instructions, bits | Reading | Writing |
| --- | ---: | ---: |
| 1, plain, 32 bits | 124 (1.0x) | 75 (1.0x) |
| 4, plain, 32 bits | 321 (2.6x) | 86 (1.2x) |
| 4, neon, 32 bits | 794 (6.4x) | 98 (1.3x) |
| 4, neon, 8 bits (the usual choice here) | 1116 (9.0x) | 237 (3.2x) |
| 4, neon, 4 bits | 1132 (9.1x) | 310 (4.1x) |
| 1, neon, 8 bits | 442 (3.6x) | 192 (2.6x) |
| 8, neon, 8 bits | 1274 (10.3x) | 188 (2.5x) |

Single rounds of the same row were up to 56% apart, because other programs use the computer too. So small differences between two rows mean nothing.

"Plain" is code without any special instructions, for processors that have none of those the engine knows. The compiler still finds some use for vector instructions in it by itself.

With every number of threads, the answers are the same down to the last bit. Between the instructions there are tiny rounding differences. With 32 bits, a test compares each of them with the original model in Python, with the same limit for all.

## Several questions and follow-up questions

Measured through the web server with the usual settings, in tokens per second for all answers together. Up to 100 tokens per answer.

| Model | 8 questions, one after the other | All at once | Same answer both ways | First word of a follow-up, chat not in the cache | Chat still in the cache |
| --- | ---: | ---: | ---: | ---: | ---: |
| SmolLM2-135M-Instruct, processor | 262 | 565 (2.2x) | 8 of 8 | 1.49 s | 0.05 s |
| SmolLM2-135M-Instruct, graphics chip | 101 | 517 (5.1x) | 8 of 8 | 1.30 s | 0.06 s |
| SmolLM2-1.7B-Instruct, processor | 25 | 16 (0.7x) | 8 of 8 | 28.85 s | 0.59 s |
| SmolLM2-1.7B-Instruct, graphics chip | 15 | 99 (6.4x) | 8 of 8 | 10.54 s | 0.49 s |

One trip through the model can write a token for every answer, so the weights come from the memory once for all of them. Each answer by itself is slower then, but all together are done sooner. The follow-up question comes after a chat of about 1084 tokens. What the cache still knows of it isn't read again.

**About this run:** the 16 tokens per second of the large model on the processor are not normal. On 2026-12-26 the same test gave 50 (1.7x), and the follow-up took 15.57 s instead of 28.85 s. This time the computer ran on battery, was warm after ten minutes of measuring, and its memory was nearly full. So this row makes the graphics chip look better than it is.

## Where the processor's time goes

|  | Reading: 1, plain, 32 bits | Reading: 4, neon, 8 bits | Writing: 1, plain, 32 bits | Writing: 4, neon, 8 bits |
| --- | ---: | ---: | ---: | ---: |
| Multiplying with the weights | 92% | 86% | 65% | 61% |
| Scoring every next token | 0% | 0% | 18% | 11% |
| Comparing with earlier tokens | 6% | 9% | 17% | 25% |
| Everything else | 0% | 4% | 1% | 2% |
| Activation function | 1% | 1% | 1% | 1% |

When reading, up to 32 tokens share one trip through the model, so there the processor is what counts: its cores, and how much each of them does at once.
