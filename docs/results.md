# Measured results

One script makes this whole page, so anybody can repeat it:

```bash
python3 scripts/measure.py models/SmolLM2-135M-Instruct
```

|  |  |
| --- | --- |
| Model | SmolLM2-135M-Instruct, float32 |
| Processor | Apple M2, 4 fast cores and 4 slow ones |
| Memory | 8 GB |
| System | macOS 27.0 |
| Power | battery |
| Engine | homefire 0.1.0 |
| Test | Read 256 tokens, then write 64. Middle of 6 rounds |
| Date | 2026-12-25 |

## Speed

In tokens per second. Reading is what the model does with a question before the first word appears. Writing is the answer itself.

| Threads and instructions | Reading | Writing |
| --- | ---: | ---: |
| 1, plain | 132 (1.0x) | 82 (1.0x) |
| 4, plain | 431 (3.3x) | 104 (1.3x) |
| 1, neon | 336 (2.5x) | 90 (1.1x) |
| 4, neon (the usual choice here) | 1011 (7.6x) | 106 (1.3x) |
| 8, neon | 1244 (9.4x) | 94 (1.1x) |

Single rounds of the same row were up to 9% apart, because other programs use the computer too. So small differences between two rows mean nothing.

"Plain" is code without any special instructions, for processors that have none of those the engine knows. The compiler still finds some use for vector instructions in it by itself.

With every number of threads, the answers are the same down to the last bit. Between the instructions there are tiny rounding differences. A test compares each of them with the original model in Python, with the same limit for all.

## Where the time goes

|  | Reading: 1, plain | Reading: 4, neon | Writing: 1, plain | Writing: 4, neon |
| --- | ---: | ---: | ---: | ---: |
| Multiplying with the weights | 92% | 90% | 65% | 71% |
| Scoring every next token | 0% | 0% | 17% | 18% |
| Comparing with earlier tokens | 6% | 7% | 16% | 10% |
| Activation function | 1% | 1% | 1% | 0% |
| Everything else | 0% | 2% | 0% | 1% |

## Why writing gains less

For every token it writes, the engine needs all 0.54 GB of the model once. The memory of this computer delivers at most 67 GB per second, to all cores together. That makes 124 tokens per second the most that is possible, and the engine reaches 106, which is 85% of it. Only smaller numbers in the model can raise this limit.

When reading, up to 32 tokens share one trip through the model, so there the processor is what counts: its cores, and how much each of them does at once.
