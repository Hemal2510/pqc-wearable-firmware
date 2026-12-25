"""Generate matrix-engine fixtures and verify encoding against NIST ML-KEM vectors."""
import argparse
import hashlib
import json
from pathlib import Path

Q = 3329
N = 256


def unpack(data, bits):
    word = int.from_bytes(data, "little")
    return [(word >> (bits * i)) & ((1 << bits) - 1) for i in range(len(data) * 8 // bits)]


def inverse(poly):
    result = poly.copy()
    k = 127
    for width in (2, 4, 8, 16, 32, 64, 128):
        for start in range(0, N, 2 * width):
            root = pow(17, int(f"{k:07b}"[::-1], 2), Q)
            k -= 1
            for j in range(start, start + width):
                left, right = result[j], result[j + width]
                result[j] = (left + right) % Q
                result[j + width] = (right - left) * root % Q
    return [value * pow(128, -1, Q) % Q for value in result]


def sample_ntt(rho, row, col):
    # SampleNTT for the transposed matrix uses rho || row || column.
    stream = hashlib.shake_128(rho + bytes((row, col)))
    size = 504
    while True:
        result = [x for x in unpack(stream.digest(size), 12) if x < Q]
        if len(result) >= N:
            return result[:N]
        size += 168


def noise(seed, nonce):
    values = unpack(hashlib.shake_256(seed + bytes([nonce])).digest(128), 4)
    return [(x & 3).bit_count() - (x >> 2).bit_count() for x in values]


def dot(operands, secret):
    result = [0] * N
    for operand, poly in zip(operands, secret):
        for i, x in enumerate(inverse(operand)):
            for j, y in enumerate(poly):
                index = i + j
                if index < N:
                    result[index] += x * y
                else:
                    result[index - N] -= x * y
    return [x % Q for x in result]


def compress(values, bits):
    packed = 0
    for index, value in enumerate(values):
        reduced = value % Q
        quantized = (((reduced << bits) + Q // 2) // Q) & ((1 << bits) - 1)
        packed |= quantized << (bits * index)
    return packed.to_bytes(len(values) * bits // 8, "little")


def fixture(case):
    ek = bytes.fromhex(case["ek"])
    message = bytes.fromhex(case["m"])
    material = hashlib.sha3_512(message + hashlib.sha3_256(ek).digest()).digest()
    secret = [noise(material[32:], i) for i in range(3)]
    errors = [noise(material[32:], i) for i in range(3, 7)]
    public = [sample_ntt(ek[-32:], row, col) for row in range(3) for col in range(3)]
    public += [unpack(ek[384 * i:384 * (i + 1)], 12) for i in range(3)]
    results = [dot(public[3 * row:3 * (row + 1)], secret) for row in range(4)]
    encoded = b"".join(compress([x + e for x, e in zip(results[i], errors[i])], 10)
                       for i in range(3))
    encoded += compress([x + e + ((Q + 1) // 2) * bit
                         for x, e, bit in zip(results[3], errors[3], unpack(message, 1))], 4)
    if encoded != bytes.fromhex(case["c"]) or material[:32] != bytes.fromhex(case["k"]):
        raise ValueError(f"NIST ACVP mismatch for case {case['tcId']}")
    return secret, public, results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("acvp", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    groups = json.loads(args.acvp.read_text())["testGroups"]
    cases = next(g["tests"] for g in groups if g["parameterSet"] == "ML-KEM-768"
                 and g["function"] == "encapsulation")
    with args.output.open("w", encoding="ascii") as stream:
        for case in cases[:2]:
            parts = fixture(case)
            for part in parts:
                for poly in part:
                    stream.writelines(f"{coefficient % Q:03x}\n" for coefficient in poly)
            print(f"ACVP case {case['tcId']} matches ciphertext and shared secret")
    with args.output.with_name("full_acvp.hex").open("w", encoding="ascii") as stream:
        for case in cases[:2]:
            digest = hashlib.sha3_256(bytes.fromhex(case["ek"])).digest()
            serialized = digest + b"".join(bytes.fromhex(case[field]) for field in ("m", "c", "k"))
            stream.writelines(f"{byte:02x}\n" for byte in serialized)


if __name__ == "__main__":
    main()
