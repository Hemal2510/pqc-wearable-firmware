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


def write_inverse_vectors(target: Path) -> None:
    """FIPS 203 Algorithm 10 on independently chosen spectral coefficients."""
    rng = random.Random(203)
    source = [rng.randrange(3329) for _ in range(256)]
    source[:4] = [0, 1, 3328, 3328]
    result = source.copy()
    index = 127
    for width in (2, 4, 8, 16, 32, 64, 128):
        for start in range(0, 256, 2 * width):
            exponent = int(f"{index:07b}"[::-1], 2)
            factor = pow(17, exponent, 3329)
            index -= 1
            for left in range(start, start + width):
                right = left + width
                a, b = result[left], result[right]
                result[left] = (a + b) % 3329
                result[right] = ((b - a) * factor) % 3329
    with target.open("w", encoding="ascii") as stream:
        for coefficient, inverse in zip(source, result):
            stream.write(f"{coefficient} {inverse * pow(128, -1, 3329) % 3329}\n")
