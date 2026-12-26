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
| SmolLM2-135M-Instruct, 32 bits | 0.54 GB | 939 | 104 | 124 | 100.0% | 2.79% |
| SmolLM2-135M-Instruct, 8 bits | 0.15 GB | 1293 | 266 | 441 | 95.5% | 2.77% |
| SmolLM2-135M-Instruct, 4 bits | 0.10 GB | 1216 | 335 | 679 | 74.3% | 2.39% |
| SmolLM2-1.7B-Instruct, 8 bits | 1.93 GB | 108 | 30 | 35 | 100.0% of 8 bits | 4.52% |
| SmolLM2-1.7B-Instruct, 4 bits | 1.12 GB | 95 | 45 | 60 | 80.9% of 8 bits | 4.02% |

- **Reading** is what the model does with a question before the first word appears. **Writing** is the answer itself.
- **Writing at most** is what the memory allows. Every token needs the whole model once, and the memory of this computer delivers at most 67 GB per second to all cores together.
- **Same likeliest token** says how often the token the model would pick is the same as with 32 bits, over 2048 tokens of [architecture.md](architecture.md). A model that doesn't fit into the memory with 32 bits is compared with 8 bits instead.
- **Chance of the right one** is how likely the model thought the token that really comes next in this text (geometric mean). It shows whether a different choice is also a worse one.

## Speed, one change at a time

With SmolLM2-135M-Instruct, in tokens per second.

| Threads, instructions, bits | Reading | Writing |
| --- | ---: | ---: |
| 1, plain, 32 bits | 129 (1.0x) | 80 (1.0x) |
| 4, plain, 32 bits | 400 (3.1x) | 103 (1.3x) |
| 4, neon, 32 bits | 939 (7.3x) | 104 (1.3x) |
| 4, neon, 8 bits (the usual choice here) | 1293 (10.0x) | 266 (3.3x) |
| 4, neon, 4 bits | 1216 (9.4x) | 335 (4.2x) |
| 1, neon, 8 bits | 450 (3.5x) | 201 (2.5x) |
| 8, neon, 8 bits | 1368 (10.6x) | 207 (2.6x) |

Single rounds of the same row were up to 29% apart, because other programs use the computer too. So small differences between two rows mean nothing.

"Plain" is code without any special instructions, for processors that have none of those the engine knows. The compiler still finds some use for vector instructions in it by itself.

With every number of threads, the answers are the same down to the last bit. Between the instructions there are tiny rounding differences. With 32 bits, a test compares each of them with the original model in Python, with the same limit for all.

## Several questions and follow-up questions

Measured through the web server with the usual settings, in tokens per second for all answers together. Up to 100 tokens per answer.

| Model | 8 questions, one after the other | All at once | Same answer both ways | First word of a follow-up, chat not in the cache | Chat still in the cache |
| --- | ---: | ---: | ---: | ---: | ---: |
| SmolLM2-135M-Instruct | 306 | 733 (2.4x) | 8 of 8 | 1.30 s | 0.05 s |
| SmolLM2-1.7B-Instruct | 30 | 50 (1.7x) | 8 of 8 | 15.57 s | 0.44 s |

One trip through the model can write a token for every answer, so the weights come from the memory once for all of them. Each answer by itself is slower then, but all together are done sooner. The follow-up question comes after a chat of about 1073 tokens. What the cache still knows of it isn't read again.

## Where the time goes

|  | Reading: 1, plain, 32 bits | Reading: 4, neon, 8 bits | Writing: 1, plain, 32 bits | Writing: 4, neon, 8 bits |
| --- | ---: | ---: | ---: | ---: |
| Multiplying with the weights | 92% | 86% | 65% | 59% |
| Comparing with earlier tokens | 7% | 10% | 17% | 24% |
| Scoring every next token | 0% | 0% | 17% | 14% |
| Activation function | 1% | 1% | 1% | 1% |
| Everything else | 0% | 4% | 1% | 2% |

When reading, up to 32 tokens share one trip through the model, so there the processor is what counts: its cores, and how much each of them does at once.
