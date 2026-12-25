"""Save known-correct answers from the transformers library, for the C++ tests to compare with.

    python scripts/make_reference.py models/SmolLM2-135M-Instruct
    python scripts/make_reference.py models/SmolLM2-135M-Instruct --check

The first command writes a "reference" folder inside the model's folder. The second makes every answer
again and fails unless each file comes out identical, byte for byte.
"""

import argparse
import hashlib
import json
import os
import random
import shutil
import sys
import tempfile
import zlib
from pathlib import Path

# Both must be set before torch and transformers load. With several threads, sums can be split up
# differently from run to run and round differently. Everything needed is already in the model's folder.
os.environ["VECLIB_MAXIMUM_THREADS"] = "1"
os.environ["HF_HUB_OFFLINE"] = "1"

import numpy
import tokenizers
import torch
import transformers
from safetensors import safe_open
from safetensors.torch import load_file, save_file
from transformers.models.llama import modeling_llama

transformers.utils.logging.disable_progress_bar()

GREEDY_TOKENS = 50

# The engine's logits may be off by up to 0.001. If the two likeliest tokens were closer than twice that,
# rounding alone could swap them, and a correct engine could fail.
SMALLEST_FAIR_GAP = 0.002

# How far the library may be from the exact result, compared with the largest number. Its rounding errors
# stay well below this, and a mistake in the math is far above it.
MOST_ROUNDING = 1e-4

TEXT_PROMPTS = {
    "plain": "The capital of France is",
    "code": "def add(a, b):\n    return a + b\n\n\nprint(add(2, 3))  # prints",
    "emoji": "Pizza night 🍕🎉 with the whole crew 👩‍🚀🇯🇵 was",
    "numbers": "In 2024 the price rose 3.5% to $1,299.00, and 12 * 144 = 1728, so",
    "spaces": "one  two   three    four\t\tfive \n\n   six ",
    "non_english": "¿Dónde está la estación? 東京は日本の首都です。 Привет, мир! مرحبا بالعالم",
    "long": (
        "The lighthouse keeper wrote one line in the log every evening, even when nothing had happened. "
        "On the first of March he noted that the gulls had come back. On the second he noted that they "
        "would not be quiet. By the middle of the month the entries had grown longer, because a small boat "
        "had begun to pass the rocks each night without a lamp, and he could not decide whether to report "
        "it. He asked the baker, who said it was surely a fisherman. He asked the harbour master, who said "
        "there were no fishermen left. So he bought a second lamp, carried it down the iron steps and set "
        "it on the lowest rock, where the tide would just reach it at midnight. The next evening the log "
        "had only three words in it: the boat stopped. After that,"
    ),
}

CHAT_PROMPTS = {
    "chat": [
        {"role": "user", "content": "What is the capital of Japan?"},
        {"role": "assistant", "content": "The capital of Japan is Tokyo."},
        {"role": "user", "content": "What is it famous for?"},
    ],
    "chat_own_system": [
        {"role": "system", "content": "You answer in one short sentence."},
        {"role": "user", "content": "Why is the sky blue?"},
    ],
}


def load_tokenizer(folder):
    """The tokenizer exactly as tokenizer.json describes it.

    transformers 5.27.1 loads this model's tokenizer without its rule for digits. That changes the tokens
    wherever several spaces or line breaks come before a number, so its own tokens can't be used here.
    """
    return tokenizers.Tokenizer.from_file(str(folder / "tokenizer.json"))


def chat_text(folder, messages):
    chat = transformers.AutoTokenizer.from_pretrained(folder)
    return chat.apply_chat_template(messages, tokenize=False, add_generation_prompt=True)


def make_prompts(folder, vocab_size):
    """Return {name: {"ids": [...], ...}}."""
    if vocab_size < 1000:  # A tiny model. Its answers are part of the repository, so they should stay small.
        return {
            "one_token": {"ids": [7]},
            "short": {"ids": [3, 141, 59, 265, 358, 97, 93, 238]},
            "long": {"ids": [(31 * i * i + 17 * i + 5) % vocab_size for i in range(48)]},
        }
    tokenizer = load_tokenizer(folder)
    prompts = {name: {"text": text} for name, text in TEXT_PROMPTS.items()}
    for name, messages in CHAT_PROMPTS.items():
        prompts[name] = {"messages": messages, "text": chat_text(folder, messages)}
    for prompt in prompts.values():
        prompt["ids"] = tokenizer.encode(prompt["text"], add_special_tokens=False).ids
    return prompts


# Text that is easy to split in the wrong place.
TRICKY_TEXTS = [
    *("", " ", "  ", "\n", " \n", "\n ", "\t\t", "a ", " a", "  a", "a  b", "a\n\nb", "a \n b", "\r\n\r\n", "a\u00a0b", "a\u3000\u3000b"),
    *("1", "12", " 12", "  12", "a1b2", "1 2", "1  2", "3.14", "1,000,000", "x2 y 3z", "²", "½", "Ⅷ", "٣٤", "१२"),
    *("I'm", "we'll", "they've", "you're", "it's", "can't", "he'd", "I'M", "'s", " 's", "''s", "'sample", "rock 'n' roll", "5's"),
    *("e\u0301", "naïve café", "ß", "İ", "ﬁ", "한국어", "नमस्ते", "ไทย", "👩‍🚀", "🇯🇵🇯🇵", "👍🏽", "\u200b", "\ufeff", "\ufffd"),
    *("\x00", "\x04", "a\x04b", "\x16\x17", "\x7f", "\x85", "\U00040000", "\U0010ffff", "\U00011de0", "\U00016ff4"),
    *("<|im_start|>", "<|im_end|>\n", " <|im_end|> ", "<|im_end", "<<|im_end|>>", "<|im_start|><|im_start|>", "<repo_name><reponame>"),
    *("a" * 1000, "-" * 1000, " " * 1000, "ab" * 500, "\n" * 300, "<" * 300, "the " * 100),
]
PARTS = {
    "words": ["the", "Hello", "I'm", "THEY'RE", "'sample", "naïve", "über", "東京", "Привет", "مرحبا", "नमस्ते", "e\u0301", "x"],
    "gaps": [" ", " ", " ", "  ", "   ", "\n", "\n\n", "\t", "\r\n", " \n", "\n ", "\u00a0", "\u3000", "\u2028"],
    "marks": [".", ",", "?", "...", "'", "''", '"', "=>", "🍕", "👩‍🚀", "🇯🇵", "\u200d", "€", "²", "½", "٣", "\x00", "\x04", "\U00040000"],
    "special": ["<|im_start|>", "<|im_end|>", "<|endoftext|>", "<repo_name>", "<|im_end", "|>", "<"],
}
TRICKY_CHATS = [
    [{"role": "user", "content": "Hi"}],
    [{"role": "user", "content": ""}],
    [{"role": "user", "content": "\n\n  two line breaks first, two spaces last  "}],
    [{"role": "system", "content": ""}, {"role": "user", "content": "12 🍕 for 3?"}],
    [{"role": "user", "content": "one"}, {"role": "system", "content": "two"}, {"role": "assistant", "content": "three\n"}],
]


def random_text(rng):
    def part():
        kind = rng.choice([*PARTS, "gaps", "number", "any"])
        if kind == "number":
            return str(rng.randrange(10 ** rng.randrange(1, 7)))
        if kind == "any":
            return chr(rng.choice([rng.randrange(0x80, 0x3000), rng.randrange(0x3000, 0xD800), rng.randrange(0xE000, 0x110000)]))
        return rng.choice(PARTS[kind])

    return "".join(part() for _ in range(rng.randrange(1, 30)))


def checksum_of_all_characters(tokenizer):
    """A checksum of where the library splits a text that has every Unicode character in several places."""
    lengths = []
    for start in range(0, 0x110000, 0x1000):
        characters = [chr(c) for c in range(start, start + 0x1000) if not 0xD800 <= c <= 0xDFFF]
        text = "".join(f"a{c}{c} {c}!{c}0" for c in characters)
        # A piece has one character for every byte of the original text.
        pieces = [len(piece) for piece, _ in tokenizer.pre_tokenizer.pre_tokenize_str(text)]
        lengths.append(numpy.array(pieces, dtype="<u4").tobytes())
    return zlib.crc32(b"".join(lengths))


def tokenizer_answers(folder, random_texts):
    """Texts and the tokens the library makes of them, to compare the engine's tokenizer with."""
    tokenizer = load_tokenizer(folder)
    rng = random.Random(1)
    texts = TRICKY_TEXTS + [random_text(rng) for _ in range(random_texts)]
    ids = [encoding.ids for encoding in tokenizer.encode_batch(texts, add_special_tokens=False)]
    chats = [
        {"messages": messages, "ids": tokenizer.encode(chat_text(folder, messages), add_special_tokens=False).ids}
        for messages in TRICKY_CHATS
    ]
    tokenizer.encode_special_tokens = True  # now special tokens in the text are treated as ordinary text
    plain_ids = [encoding.ids for encoding in tokenizer.encode_batch(texts, add_special_tokens=False)]
    return {
        "made_with": {"tokenizers": tokenizers.__version__},
        "all_characters_crc32": checksum_of_all_characters(tokenizer),
        "texts": [
            {"text": text, "ids": a, **({} if a == b else {"plain_ids": b})} for text, a, b in zip(texts, ids, plain_ids)
        ],
        "chats": chats,
    }


def load_model(folder):
    # "eager" is the plain version of attention, the only one that hands back the attention weights.
    model, report = transformers.AutoModelForCausalLM.from_pretrained(
        folder, dtype=torch.float32, attn_implementation="eager", output_loading_info=True
    )
    # transformers only warns about missing weights and fills them with random numbers.
    problems = {kind: keys for kind, keys in report.items() if keys}
    if problems:
        sys.exit(f"The weights in {folder} don't match its config.json: {problems}")
    return model.eval()


def forward_pass(model, ids):
    """Run the model once and keep the result of every step the engine will be compared on."""
    kept = {}

    def output_of(name, module):
        return module.register_forward_hook(lambda _module, _inputs, output: kept.update({name: output}))

    def input_of(name, module):
        return module.register_forward_pre_hook(lambda _module, inputs: kept.update({name: inputs[0]}))

    def outputs_of(names, module):
        return module.register_forward_hook(lambda _module, _inputs, output: kept.update(zip(names, output)))

    body = model.model
    first = body.layers[0]
    attention, feed_forward = first.self_attn, first.mlp
    hooks = [
        output_of("embeddings", body.embed_tokens),
        outputs_of(["rope_cos", "rope_sin"], body.rotary_emb),
        output_of("layer0.attention_norm", first.input_layernorm),
        output_of("layer0.query", attention.q_proj),
        output_of("layer0.key", attention.k_proj),
        output_of("layer0.value", attention.v_proj),
        input_of("layer0.attention_mixed", attention.o_proj),
        outputs_of(["layer0.attention_out", "layer0.attention_weights"], attention),
        input_of("layer0.after_attention", first.post_attention_layernorm),
        output_of("layer0.feed_forward_norm", first.post_attention_layernorm),
        output_of("layer0.gate", feed_forward.gate_proj),
        output_of("layer0.up", feed_forward.up_proj),
        input_of("layer0.gated", feed_forward.down_proj),
        output_of("layer0.feed_forward_out", feed_forward),
        *(output_of(f"layer{i}.output", layer) for i, layer in enumerate(body.layers)),
        output_of("final_norm", body.norm),
        output_of("logits", model.lm_head),
    ]

    # Rotating the queries and keys is a plain function, not a module, so a hook can't see it.
    rotate = modeling_llama.apply_rotary_pos_emb

    def rotate_and_keep(*args, **kwargs):
        query, key = rotate(*args, **kwargs)
        kept.setdefault("layer0.query_rotated", query)  # setdefault: layer 0 runs first, ignore the rest
        kept.setdefault("layer0.key_rotated", key)
        return query, key

    modeling_llama.apply_rotary_pos_emb = rotate_and_keep
    try:
        model(input_ids=torch.tensor([ids]), use_cache=False)
    finally:
        modeling_llama.apply_rotary_pos_emb = rotate
        for hook in hooks:
            hook.remove()
    return {name: value[0].contiguous().clone() for name, value in kept.items()}


def exact_outputs(config, weights, ids, cosines, sines):
    """Work out every layer a second time, written out by hand and in double precision.

    The library rounds every step to float32, even in a double precision model. After ten layers that adds
    up to more than the engine may be off, so the engine is compared with these numbers there. The angles
    are the library's own, rounding included, because the model was trained with them.
    """
    count, heads, shared_heads = len(ids), config["num_attention_heads"], config["num_key_value_heads"]
    size = config["hidden_size"] // heads
    cosines, sines = cosines.double(), sines.double()
    future = torch.ones(count, count, dtype=torch.bool).triu(1)

    def norm(rows, name):
        return rows / (rows.pow(2).mean(-1, keepdim=True) + config["rms_norm_eps"]).sqrt() * weights[name + ".weight"]

    def split(rows, parts):  # one block for each head, instead of one row for each token
        return rows.view(count, parts, size).transpose(0, 1)

    def rotate(part):
        first, second = part.chunk(2, dim=-1)
        return part * cosines + torch.cat([-second, first], dim=-1) * sines

    outputs = {}
    hidden = weights["model.embed_tokens.weight"][ids]
    for i in range(config["num_hidden_layers"]):
        layer = f"model.layers.{i}."

        def multiply(rows, name):
            return rows @ weights[f"{layer}{name}.weight"].T

        rows = norm(hidden, layer + "input_layernorm")
        query = rotate(split(multiply(rows, "self_attn.q_proj"), heads))
        key = rotate(split(multiply(rows, "self_attn.k_proj"), shared_heads)).repeat_interleave(heads // shared_heads, 0)
        value = split(multiply(rows, "self_attn.v_proj"), shared_heads).repeat_interleave(heads // shared_heads, 0)
        scores = (query @ key.transpose(1, 2) / size**0.5).masked_fill(future, float("-inf"))
        mixed = (scores.softmax(-1) @ value).transpose(0, 1).reshape(count, -1)
        hidden = hidden + multiply(mixed, "self_attn.o_proj")

        rows = norm(hidden, layer + "post_attention_layernorm")
        gate = multiply(rows, "mlp.gate_proj")
        hidden = hidden + multiply(gate * gate.sigmoid() * multiply(rows, "mlp.up_proj"), "mlp.down_proj")
        outputs[f"exact.layer{i}.output"] = hidden
    outputs["exact.final_norm"] = norm(hidden, "model.norm")
    return {name: values.float() for name, values in outputs.items()}


def refuse_more_than_rounding(name, answers):
    """Make sure that the exact numbers are the library's own, only without its rounding errors."""
    for step, exact in answers.items():
        if step.startswith("exact."):
            off = ((answers[step.removeprefix("exact.")] - exact).abs().max() / exact.abs().max()).item()
            if not off <= MOST_ROUNDING:
                sys.exit(f"Prompt '{name}': {step} is {off:.1e} away from the library, which is more than rounding.")


def greedy_tokens(model, ids):
    """Pick the likeliest token 50 times. Never stops early, so every prompt gives the same amount to compare.

    The gap is how far the likeliest token was ahead of the runner-up. If the engine ever disagrees
    where the gap is tiny, rounding is the likely reason; where it is large, there is a real bug.
    """
    tokens, gaps, cache, step = [], [], None, torch.tensor([ids])
    for _ in range(GREEDY_TOKENS):
        result = model(input_ids=step, cache=cache, use_cache=True)
        cache = result.cache
        best = result.logits[0, -1].topk(2)
        tokens.append(best.indices[0])
        gaps.append(best.values[0] - best.values[1])
        step = best.indices[:1].view(1, 1)
    return {"greedy_tokens": torch.stack(tokens), "greedy_gaps": torch.stack(gaps)}


def refuse_near_ties(name, answers):
    best = answers["logits"].topk(2).values
    closest = min((best[:, 0] - best[:, 1]).min().item(), answers["greedy_gaps"].min().item())
    if closest < SMALLEST_FAIR_GAP:
        sys.exit(f"Prompt '{name}' has two tokens nearly tied (gap {closest:.4f}), so it can't test fairly. Reword it.")


def checksum(tensor):
    return zlib.crc32(tensor.numpy().tobytes())


def describe_weights(path):
    """List every weight with a checksum of its float32 values, to check the engine's loader against."""
    weights = {}
    with safe_open(path, "pt") as file:
        for name in sorted(file.keys()):
            values = file.get_tensor(name).to(torch.float32)
            weights[name] = {
                "dtype": file.get_slice(name).get_dtype(),
                "shape": list(values.shape),
                "crc32": checksum(values),
            }
    return weights


def make_answers(folder, out):
    config = json.loads((folder / "config.json").read_text())
    model = load_model(folder)
    weights = {name: values.double() for name, values in load_file(folder / "model.safetensors").items()}
    prompts = make_prompts(folder, config["vocab_size"])
    with torch.inference_mode():
        for name, prompt in prompts.items():
            ids = prompt["ids"]
            answers = {"token_ids": torch.tensor(ids), **forward_pass(model, ids), **greedy_tokens(model, ids)}
            answers |= exact_outputs(config, weights, ids, answers["rope_cos"], answers["rope_sin"])
            refuse_near_ties(name, answers)
            refuse_more_than_rounding(name, answers)
            save_file(answers, out / f"{name}.safetensors")
            prompt["crc32"] = {array: checksum(values) for array, values in sorted(answers.items())}
    inputs = [p for p in ("config.json", "model.safetensors", "tokenizer.json") if (folder / p).exists()]
    manifest = {
        "model": folder.resolve().name,
        "made_with": {"torch": torch.__version__, "transformers": transformers.__version__},
        "sha256": {p: hashlib.sha256((folder / p).read_bytes()).hexdigest() for p in inputs},
        "prompts": prompts,
        "weights": describe_weights(folder / "model.safetensors"),
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    tokens = tokenizer_answers(folder, random_texts=100 if config["vocab_size"] < 1000 else 20_000)
    (out / "tokenizer.json").write_text(json.dumps(tokens) + "\n", encoding="utf-8")


def compare(saved, fresh):
    """Print one line per file and return how many differ."""
    different = 0
    for name in sorted({p.name for p in saved.glob("*")} | {p.name for p in fresh.glob("*")}):
        a, b = saved / name, fresh / name
        same = a.exists() and b.exists() and a.read_bytes() == b.read_bytes()
        different += not same
        print(f"  {'identical' if same else 'DIFFERENT'}  {name}  ({(b if b.exists() else a).stat().st_size:,} bytes)")
    return different


def main():
    parser = argparse.ArgumentParser(description="Save known-correct answers for the C++ tests.")
    parser.add_argument("model_folder", type=Path)
    parser.add_argument("--check", action="store_true", help="make the answers again and compare with the saved ones")
    args = parser.parse_args()

    torch.set_num_threads(1)
    torch.use_deterministic_algorithms(True)

    saved = args.model_folder / "reference"
    with tempfile.TemporaryDirectory() as temporary:
        fresh = Path(temporary) / "reference"
        fresh.mkdir()
        make_answers(args.model_folder, fresh)
        if args.check:
            different = compare(saved, fresh)
            print(f"{args.model_folder.name}: " + (f"{different} files differ" if different else "every file is identical"))
            sys.exit(1 if different else 0)
        # Replace the whole folder, so no answer from an older set of prompts is left behind.
        if saved.exists():
            shutil.rmtree(saved)
        shutil.move(fresh, saved)
        print(f"{args.model_folder.name}: saved {len(list(saved.iterdir()))} files")


if __name__ == "__main__":
    main()
