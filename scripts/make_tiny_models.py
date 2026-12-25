"""Make two tiny models with random weights, so the tests can run without downloading a real one.

    python scripts/make_tiny_models.py

They have the same architecture as SmolLM2 but only produce nonsense. Between them they cover the two
ways the real models differ: fewer key/value heads than query heads or the same number of each, and an
output layer that shares its weights with the embeddings or has its own.

Both get the same small tokenizer. It has SmolLM2's rules and special tokens, but only 260 merges.
"""

import json
from pathlib import Path

import torch
from safetensors.torch import save_file
from tokenizers import AddedToken, Tokenizer, decoders, models, pre_tokenizers, trainers

TEST_DATA = Path(__file__).resolve().parent.parent / "engine" / "tests" / "data"

COMMON = {
    "architectures": ["LlamaForCausalLM"],
    "attention_bias": False,
    "bos_token_id": 1,
    "eos_token_id": 2,
    "hidden_act": "silu",
    "hidden_size": 32,
    "max_position_embeddings": 256,
    "mlp_bias": False,
    "model_type": "llama",
    "num_attention_heads": 4,
    "rms_norm_eps": 1e-05,
    "rope_scaling": None,
    "torch_dtype": "float32",
    "vocab_size": 512,  # 17 special tokens, 235 single bytes and 260 merges
}

MODELS = {
    "tiny-grouped-tied": {
        "seed": 2,
        "intermediate_size": 64,
        "num_hidden_layers": 2,
        "num_key_value_heads": 2,
        "rope_theta": 100000,
        "tie_word_embeddings": True,
    },
    "tiny-full-untied": {
        "seed": 3,
        "intermediate_size": 48,
        "num_hidden_layers": 3,
        "num_key_value_heads": 4,
        "rope_theta": 130000,
        "tie_word_embeddings": False,
    },
}

SPECIAL_TOKENS = [
    *("<|endoftext|>", "<|im_start|>", "<|im_end|>", "<repo_name>", "<reponame>", "<file_sep>", "<filename>"),
    *("<gh_stars>", "<issue_start>", "<issue_comment>", "<issue_closed>", "<jupyter_start>", "<jupyter_text>"),
    *("<jupyter_code>", "<jupyter_output>", "<jupyter_script>", "<empty_output>"),
]
# SmolLM2 has no token for these either, so the tests can check what happens to them.
BYTES_WITHOUT_TOKEN = [0x04, 0x06, 0x13, 0x14, 0x16, 0x1D, 0xC0, 0xC1, 0xF1, 0xF2, *range(0xF5, 0x100)]
CHAT_TEMPLATE = (
    "{% for message in messages %}{% if loop.first and messages[0]['role'] != 'system' %}"
    "{{ '<|im_start|>system\nYou are a helpful AI assistant named SmolLM, trained by Hugging Face<|im_end|>\n' }}"
    "{% endif %}{{'<|im_start|>' + message['role'] + '\n' + message['content'] + '<|im_end|>' + '\n'}}{% endfor %}"
    "{% if add_generation_prompt %}{{ '<|im_start|>assistant\n' }}{% endif %}"
)
# What the small tokenizer learns its merges from.
SAMPLE_TEXT = """
You are a helpful AI assistant. What is the answer? The answer is here, and it's a short one.
When the sun comes up, the baker has already been awake for three hours. She likes the quiet, and she
likes the first customer, who always asks for the same thing and always pays with the same kind of coin.
"Isn't it early?" he says. "It is," she says, "but the bread doesn't know that." Then they both laugh.
I'll write the report, you'll read it, and we'll see what they've changed. He'd rather not, but he can't
say why. If you're there at noon, I'm sure there will be something left for you and for your friends.
for i in range(10):
    total = total + values[i]
    print("the total is", total)
Some rivers are loud in spring and almost silent by autumn, and people who live beside them stop hearing
either sound. A visitor notices at once. Ask one what the water was like, and they can describe every bend,
while the owner of the house next to it only shrugs and offers more tea.
""".strip().splitlines()

# Spreads the logits out, so the likeliest token is rarely in doubt.
OUTPUT_SCALE = 4
# Lets the layers outweigh the embeddings. Otherwise the shared output layer mostly repeats the last
# token, and an engine with broken attention could still give the right answer.
LAYER_SCALE = 9


def random_weights(config, seed):
    rng = torch.Generator().manual_seed(seed)
    hidden = config["hidden_size"]
    inner = config["intermediate_size"]
    key_value = hidden // config["num_attention_heads"] * config["num_key_value_heads"]

    def matrix(rows, columns, scale=1.0):
        return torch.randn(rows, columns, generator=rng) * scale / columns**0.5

    def norm():
        # Not all ones, or the tests couldn't notice an engine that forgets to multiply by them.
        return 0.5 + torch.rand(hidden, generator=rng)

    weights = {"model.embed_tokens.weight": matrix(config["vocab_size"], hidden, scale=OUTPUT_SCALE)}
    for i in range(config["num_hidden_layers"]):
        layer = f"model.layers.{i}."
        weights[layer + "input_layernorm.weight"] = norm()
        weights[layer + "self_attn.q_proj.weight"] = matrix(hidden, hidden)
        weights[layer + "self_attn.k_proj.weight"] = matrix(key_value, hidden)
        weights[layer + "self_attn.v_proj.weight"] = matrix(key_value, hidden)
        weights[layer + "self_attn.o_proj.weight"] = matrix(hidden, hidden, scale=LAYER_SCALE)
        weights[layer + "post_attention_layernorm.weight"] = norm()
        weights[layer + "mlp.gate_proj.weight"] = matrix(inner, hidden)
        weights[layer + "mlp.up_proj.weight"] = matrix(inner, hidden)
        weights[layer + "mlp.down_proj.weight"] = matrix(hidden, inner, scale=LAYER_SCALE)
    weights["model.norm.weight"] = norm()
    if not config["tie_word_embeddings"]:
        weights["lm_head.weight"] = matrix(config["vocab_size"], hidden, scale=OUTPUT_SCALE)
    return weights


def small_tokenizer():
    tokenizer = Tokenizer(models.BPE())
    tokenizer.pre_tokenizer = pre_tokenizers.Sequence(
        [pre_tokenizers.Digits(individual_digits=True), pre_tokenizers.ByteLevel(add_prefix_space=False)]
    )
    tokenizer.decoder = decoders.ByteLevel()

    def written(byte):
        """The visible character that stands for a byte in tokenizer.json. This is GPT-2's own scheme."""
        shown = [b for b in range(256) if 0x21 <= b <= 0x7E or 0xA1 <= b <= 0xAC or b >= 0xAE]
        hidden = [b for b in range(256) if b not in shown]
        return chr(byte) if byte in shown else chr(256 + hidden.index(byte))

    trainer = trainers.BpeTrainer(
        vocab_size=COMMON["vocab_size"],
        special_tokens=[AddedToken(token, normalized=False, special=True) for token in SPECIAL_TOKENS],
        initial_alphabet=[written(byte) for byte in range(256) if byte not in BYTES_WITHOUT_TOKEN],
        show_progress=False,
    )
    tokenizer.train_from_iterator(SAMPLE_TEXT, trainer)
    assert tokenizer.get_vocab_size() == COMMON["vocab_size"], "the sample text is too short for enough merges"
    return tokenizer


def main():
    tokenizer = small_tokenizer()
    for name, settings in MODELS.items():
        config = dict(sorted({**COMMON, **settings}.items()))
        seed = config.pop("seed")
        folder = TEST_DATA / name
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "config.json").write_text(json.dumps(config, indent=2) + "\n")
        save_file(random_weights(config, seed), folder / "model.safetensors", metadata={"format": "pt"})
        tokenizer.save(str(folder / "tokenizer.json"))
        chat = {"chat_template": CHAT_TEMPLATE, "eos_token": "<|im_end|>", "tokenizer_class": "GPT2Tokenizer"}
        (folder / "tokenizer_config.json").write_text(json.dumps(chat, indent=2) + "\n")
        print(f"{name}: {(folder / 'model.safetensors').stat().st_size / 1000:.0f} KB")


if __name__ == "__main__":
    main()
