# SPDX-License-Identifier: Apache-2.0
"""C++ does not say in which order the arguments of a call are evaluated, so two random draws in one argument list or sum give different cities
with different compilers. This finds such calls: draws must be stored in variables first (braced lists are fine, their order is fixed)."""
import re
from pathlib import Path

ROOT = Path(__file__).parents[2]
DRAW = re.compile(r"\b(?:r|rng\([^()]*\)|random)\.(?:uniform|range|between|chance|normal|index|exponential|next|pick)\(|\bmakeName\(|\bpickCause\(")


def arguments(text, start):
    """Splits the argument list that opens at text[start] == '('."""
    depth, begin, parts = 0, start + 1, []
    for i in range(start, len(text)):
        c = text[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                return parts + [text[begin:i]]
        elif c == "," and depth == 1:
            parts.append(text[begin:i])
            begin = i + 1
    return parts


def offences(text):
    code = re.sub(r'"(?:\\.|[^"\\])*"', '""', re.sub(r"//.*", "", text))
    found = []
    for m in re.finditer(r"(\w+)\s*\(", code):
        if m[1] in ("if", "for", "while", "switch", "return"):
            continue
        if sum(bool(DRAW.search(a)) for a in arguments(code, m.end() - 1)) > 1:
            found.append((code.count("\n", 0, m.start()) + 1, code[m.start():m.start() + 90].split("\n")[0]))
    # Operands of + or * have no fixed order either. && || ?: , ; and braces do fix it.
    line = 1
    for piece in re.split(r"([;{}?:,]|&&|\|\|)", code):
        if len(DRAW.findall(piece)) > 1:
            found.append((line, piece.strip()[:90]))
        line += piece.count("\n")
    return found


def test_no_call_draws_twice_in_its_arguments():
    assert offences("f(r.index(3), r.range(0, 1));") and offences("x = r.uniform() + r.uniform();") and not offences("f(r.range(0, 1), 2);")
    bad = {p.relative_to(ROOT).as_posix(): o for d in ("Simulation", "Intelligence", "Physics") for p in (ROOT / d).rglob("*.[ch]*") if p.suffix in (".cpp", ".h") and (o := offences(p.read_text()))}
    assert not bad, bad
