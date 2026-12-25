"""Make two tiny models with random weights, so the tests can run without downloading a real one.

    python scripts/make_tiny_models.py

They have the same architecture as SmolLM2 but only produce nonsense. Between them they cover the two
ways the real models differ: fewer key/value heads than query heads or the same number of each, and an
output layer that shares its weights with the embeddings or has its own.
"""

import json
from pathlib import Path

import torch
from safetensors.torch import save_file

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
    # Room for a small real tokenizer later: SmolLM2's 17 special tokens, 256 single bytes and some merges.
    "vocab_size": 512,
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


def main():
    for name, settings in MODELS.items():
        config = dict(sorted({**COMMON, **settings}.items()))
        seed = config.pop("seed")
        folder = TEST_DATA / name
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "config.json").write_text(json.dumps(config, indent=2) + "\n")
        save_file(random_weights(config, seed), folder / "model.safetensors", metadata={"format": "pt"})
        print(f"{name}: {(folder / 'model.safetensors').stat().st_size / 1000:.0f} KB")


if __name__ == "__main__":
    main()
