"""Independent schoolbook reference for the resident polynomial regression."""
import random
from pathlib import Path


def write_vectors(target: Path) -> None:
    rng = random.Random(768)
    a = [rng.randrange(3329) for _ in range(256)]
    b = [rng.randrange(3329) for _ in range(256)]
    a[0], a[1], a[-1] = 0, 3328, 3328
    b[0], b[1], b[-1] = 3328, 0, 1
    product = [0] * 256
    for i, left in enumerate(a):
        for j, right in enumerate(b):
            degree = i + j
            if degree < 256:
                product[degree] += left * right
            else:
                product[degree - 256] -= left * right
    with target.open("w", encoding="ascii") as stream:
        for left, right, value in zip(a, b, product):
            stream.write(f"{left} {right} {(left + right) % 3329} {(3 * value) % 3329}\n")
