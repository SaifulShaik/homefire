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
| Power | mains |
| Engine | homefire 0.1.0 |
| Test | Read 256 tokens, then write 64. Middle of 6 rounds |
| Date | 2026-12-26 |

## Models and bits

The original weights are 16-bit numbers. The engine can calculate with them as 32-bit numbers, which loses nothing, or pack them into 8 or 4 bits. 8 is the usual choice. All rows use 4 threads and neon instructions. Speeds are in tokens per second.

| Model | Memory | Reading | Writing | Writing at most | Same likeliest token | Chance of the right one |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| SmolLM2-135M-Instruct, 32 bits | 0.54 GB | 905 | 104 | 123 | 100.0% | 2.79% |
| SmolLM2-135M-Instruct, 8 bits | 0.15 GB | 1289 | 271 | 439 | 95.5% | 2.77% |
| SmolLM2-135M-Instruct, 4 bits | 0.10 GB | 1219 | 344 | 676 | 74.3% | 2.39% |
| SmolLM2-1.7B-Instruct, 8 bits | 1.93 GB | 106 | 30 | 34 | 100.0% of 8 bits | 4.52% |
| SmolLM2-1.7B-Instruct, 4 bits | 1.12 GB | 94 | 47 | 59 | 80.9% of 8 bits | 4.02% |

- **Reading** is what the model does with a question before the first word appears. **Writing** is the answer itself.
- **Writing at most** is what the memory allows. Every token needs the whole model once, and the memory of this computer delivers at most 66 GB per second to all cores together.
- **Same likeliest token** says how often the token the model would pick is the same as with 32 bits, over 2048 tokens of [architecture.md](architecture.md). A model that doesn't fit into the memory with 32 bits is compared with 8 bits instead.
- **Chance of the right one** is how likely the model thought the token that really comes next in this text (geometric mean). It shows whether a different choice is also a worse one.

## Speed, one change at a time

With SmolLM2-135M-Instruct, in tokens per second.

| Threads, instructions, bits | Reading | Writing |
| --- | ---: | ---: |
| 1, plain, 32 bits | 128 (1.0x) | 78 (1.0x) |
| 4, plain, 32 bits | 399 (3.1x) | 102 (1.3x) |
| 4, neon, 32 bits | 905 (7.1x) | 104 (1.3x) |
| 4, neon, 8 bits (the usual choice here) | 1289 (10.1x) | 271 (3.5x) |
| 4, neon, 4 bits | 1219 (9.5x) | 344 (4.4x) |
| 1, neon, 8 bits | 457 (3.6x) | 213 (2.7x) |
| 8, neon, 8 bits | 1234 (9.6x) | 174 (2.2x) |

Single rounds of the same row were up to 19% apart, because other programs use the computer too. So small differences between two rows mean nothing.

"Plain" is code without any special instructions, for processors that have none of those the engine knows. The compiler still finds some use for vector instructions in it by itself.

With every number of threads, the answers are the same down to the last bit. Between the instructions there are tiny rounding differences. With 32 bits, a test compares each of them with the original model in Python, with the same limit for all.

## Where the time goes

|  | Reading: 1, plain, 32 bits | Reading: 4, neon, 8 bits | Writing: 1, plain, 32 bits | Writing: 4, neon, 8 bits |
| --- | ---: | ---: | ---: | ---: |
| Multiplying with the weights | 92% | 86% | 65% | 60% |
| Scoring every next token | 0% | 0% | 17% | 14% |
| Comparing with earlier tokens | 7% | 10% | 16% | 24% |
| Activation function | 1% | 1% | 1% | 1% |
| Everything else | 0% | 3% | 0% | 2% |

When reading, up to 32 tokens share one trip through the model, so there the processor is what counts: its cores, and how much each of them does at once.
