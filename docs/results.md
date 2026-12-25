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

| Threads | Reading | Writing |
| --- | ---: | ---: |
| 1 | 129 (1.0x) | 80 (1.0x) |
| 2 | 223 (1.7x) | 98 (1.2x) |
| 4, the usual number here | 394 (3.1x) | 103 (1.3x) |
| 8 | 499 (3.9x) | 91 (1.1x) |

The answers are exactly the same with every number of threads. A test compares them down to the last bit.

## Where the time goes

|  | Reading, 1 thread | Reading, 4 threads | Writing, 1 thread | Writing, 4 threads |
| --- | ---: | ---: | ---: | ---: |
| Multiplying with the weights | 90% | 90% | 64% | 69% |
| Scoring every next token | 0% | 0% | 18% | 18% |
| Comparing with earlier tokens | 7% | 8% | 17% | 12% |
| Activation function | 2% | 2% | 1% | 1% |
| Everything else | 0% | 1% | 0% | 1% |

## Why writing gains less

For every token it writes, the engine needs all 0.54 GB of the model once. The memory of this computer delivers at most 67 GB per second, to all cores together. That makes 125 tokens per second the most that is possible, and the engine reaches 103, which is 82% of it. Only smaller numbers in the model can raise this limit.

When reading, up to 32 tokens share one trip through the model, so there the cores are what counts.
