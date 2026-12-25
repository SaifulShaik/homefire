"""Write the tables that tell the engine which characters are letters, digits and spaces.

    python scripts/make_character_ranges.py

The tokenizer splits text by these classes. New characters are added to Unicode every year, so the
tables are taken from the tokenizers library itself. That way both always split text in the same places.
They only need remaking after a change of library version.
"""

from pathlib import Path

import tokenizers
from tokenizers import Regex
from tokenizers.pre_tokenizers import Digits, Split

OUTPUT = Path(__file__).resolve().parent.parent / "engine" / "src" / "tokenizer" / "character_ranges.cpp"
CHARACTERS = [chr(code) for code in range(0x110000) if not 0xD800 <= code <= 0xDFFF]  # these can't be in text


def matches_of(pattern):
    """Every character that the library's regular expressions match with this pattern."""
    found = []
    for start in range(0, len(CHARACTERS), 10_000):
        part = CHARACTERS[start : start + 10_000]
        kept = set()
        for _, (first, end) in Split(Regex(pattern), "removed").pre_tokenize_str("".join(part)):
            kept.update(range(first, end))
        found += [character for i, character in enumerate(part) if i not in kept]
    return found


def digits():
    """Every character that the library's digit splitter puts in a piece of its own."""
    splitter = Digits(individual_digits=True)
    return [c for c in CHARACTERS if len(splitter.pre_tokenize_str(f"a{c}a")) == 3]


def write_ranges(name, characters):
    ranges = []
    for code in map(ord, characters):
        if ranges and ranges[-1][1] == code - 1:
            ranges[-1][1] = code
        else:
            ranges.append([code, code])
    items = [f"{{0x{first:04X}, 0x{last:04X}}}," for first, last in ranges]
    rows = [" ".join(items[i : i + 6]) for i in range(0, len(items), 6)]
    return f"constexpr CharacterRange {name}[] = {{\n    " + "\n    ".join(rows) + "\n};\n"


def main():
    letter, digit, space, number = matches_of(r"\p{L}"), digits(), matches_of(r"\s"), matches_of(r"\p{N}")
    # The engine relies on this: digits are split off first, so the pattern never gets to see a number.
    assert set(number) <= set(digit) and not set(letter) & set(digit) and not set(space) & set(digit)
    OUTPUT.write_text(
        f"// Made by scripts/make_character_ranges.py from tokenizers {tokenizers.__version__}. Don't edit it by hand.\n\n"
        '#include "character_ranges.h"\n\nnamespace homefire {\nnamespace {\n\n'
        + "\n".join([write_ranges("letters", letter), write_ranges("digits", digit), write_ranges("spaces", space)])
        + "\n}  // namespace\n\nconst std::span<const CharacterRange> letter_ranges = letters;\n"
        "const std::span<const CharacterRange> digit_ranges = digits;\n"
        "const std::span<const CharacterRange> space_ranges = spaces;\n\n}  // namespace homefire\n"
    )
    print(f"{len(letter):,} letters, {len(digit):,} digits and {len(space)} spaces")


if __name__ == "__main__":
    main()
