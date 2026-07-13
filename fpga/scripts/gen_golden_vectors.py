#!/usr/bin/env python3
import random
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent

Q = 3329
PROD_WIDTH = 24
MAX_PROD = (1 << PROD_WIDTH) - 1

def golden_reduce(x: int) -> int:
    return x % Q

def generate_vectors(num_random=200):
    vectors = []
    directed = [0, 1, Q - 1, Q, Q + 1, 2 * Q - 1, 2 * Q,
                (Q - 1) * (Q - 1), MAX_PROD, MAX_PROD - 1]
    for x in directed:
        vectors.append((x, golden_reduce(x)))

    random.seed(42)
    for _ in range(num_random):
        x = random.randint(0, MAX_PROD)
        vectors.append((x, golden_reduce(x)))

    for _ in range(num_random):
        a = random.randint(0, Q - 1)
        b = random.randint(0, Q - 1)
        x = a * b
        vectors.append((x, golden_reduce(x)))

    return vectors

def write_vectors(vectors, path=None):
    if path is None:
        path = SCRIPT_DIR / "barrett_vectors.txt"
    with open(path, "w") as f:
        for x, r in vectors:
            f.write(f"{x} {r}\n")
    print(f"Wrote {len(vectors)} vectors to {path}")

if __name__ == "__main__":
    vectors = generate_vectors()
    write_vectors(vectors)
    print("\nFirst 10 vectors (x -> x mod 3329):")
    for x, r in vectors[:10]:
        print(f"  {x:>8} -> {r}")