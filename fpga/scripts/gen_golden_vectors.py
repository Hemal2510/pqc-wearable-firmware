#!/usr/bin/env python3
"""
gen_golden_vectors.py

Generates known-correct (input, expected_output) pairs for the NTT
accelerator RTL modules, using plain Python as the reference ("golden")
implementation. These vectors are what the Verilog testbenches simulate
against -- if the RTL output doesn't match this file, the RTL is wrong,
not the other way around.

Currently generates vectors for: barrett_reduce (mod-q reduction),
mod_mult (a*b mod q for two 12-bit coefficients)

Usage:
    python3 gen_golden_vectors.py

Output:
    barrett_vectors.txt  -- one "x expected_r" pair per line, decimal
    mod_mult_vectors.txt -- one "a b expected_r" triple per line, decimal
"""

import random
import sys
from pathlib import Path

SCRIPT_DIR = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parent

Q = 3329
PROD_WIDTH = 24          # unreduced product width (2 x 12-bit inputs)
MAX_PROD = (1 << PROD_WIDTH) - 1   # 2^24 - 1

def golden_reduce(x: int) -> int:
    """Reference mod-q reduction. This is the ground truth."""
    return x % Q

def generate_vectors(num_random=200):
    vectors = []

    # --- Directed / edge-case vectors first ---
    directed = [
        0,                      # trivial zero
        1,
        Q - 1,                  # just below modulus
        Q,                      # exactly modulus -> should reduce to 0
        Q + 1,                  # just above modulus
        2 * Q - 1,
        2 * Q,
        (Q - 1) * (Q - 1),      # largest possible product of two valid coefficients
        MAX_PROD,               # absolute max input the hardware could see
        MAX_PROD - 1,
    ]
    for x in directed:
        vectors.append((x, golden_reduce(x)))

    # --- Random coverage across the full input range ---
    random.seed(42)  # fixed seed: reproducible test vectors across runs
    for _ in range(num_random):
        x = random.randint(0, MAX_PROD)
        vectors.append((x, golden_reduce(x)))

    # --- Random products of two valid 12-bit coefficients ---
    # This is the *realistic* input distribution: barrett_reduce will
    # actually only ever see x = a*b where a,b are themselves already
    # reduced mod Q (i.e. a,b < Q). Pure random 24-bit values above
    # cover the full input space, but this set matches real usage.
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

def generate_mod_mult_vectors(num_random=200):
    """Vectors for mod_mult: (a, b, (a*b) mod Q), a and b already in [0, Q-1]."""
    vectors = []

    # --- Directed / edge-case vectors ---
    directed = [
        (0, 0),
        (0, Q - 1),
        (Q - 1, 0),
        (1, 1),
        (Q - 1, Q - 1),          # largest possible product -- stresses barrett_reduce's upper range
        (Q - 1, 1),
        (1, Q - 1),
        (Q // 2, Q // 2),        # roughly mid-range
        (1663, 1667),            # two arbitrary close-to-half values
    ]
    for a, b in directed:
        vectors.append((a, b, golden_reduce(a * b)))

    # --- Random coverage ---
    random.seed(123)  # different seed than barrett's own random set, for independent coverage
    for _ in range(num_random):
        a = random.randint(0, Q - 1)
        b = random.randint(0, Q - 1)
        vectors.append((a, b, golden_reduce(a * b)))

    return vectors

def write_mod_mult_vectors(vectors, path=None):
    if path is None:
        path = SCRIPT_DIR / "mod_mult_vectors.txt"
    with open(path, "w") as f:
        for a, b, r in vectors:
            f.write(f"{a} {b} {r}\n")
    print(f"Wrote {len(vectors)} vectors to {path}")

def generate_mod_add_vectors(num_random=200):
    """Vectors for mod_add: (a, b, (a+b) mod Q)."""
    vectors = []
    directed = [
        (0, 0), (0, Q - 1), (Q - 1, 0), (Q - 1, Q - 1),  # max sum, tests the correction path
        (1, 1), (Q - 1, 1), (1, Q - 1),
    ]
    for a, b in directed:
        vectors.append((a, b, (a + b) % Q))

    random.seed(7)
    for _ in range(num_random):
        a = random.randint(0, Q - 1)
        b = random.randint(0, Q - 1)
        vectors.append((a, b, (a + b) % Q))
    return vectors

def generate_mod_sub_vectors(num_random=200):
    """Vectors for mod_sub: (a, b, (a-b) mod Q)."""
    vectors = []
    directed = [
        (0, 0), (0, Q - 1),        # a < b, tests the wraparound path
        (Q - 1, 0), (Q - 1, Q - 1),
        (1, 1), (5, 3000),          # a << b
    ]
    for a, b in directed:
        vectors.append((a, b, (a - b) % Q))

    random.seed(11)
    for _ in range(num_random):
        a = random.randint(0, Q - 1)
        b = random.randint(0, Q - 1)
        vectors.append((a, b, (a - b) % Q))
    return vectors

def generate_butterfly_vectors(num_random=200):
    """Vectors for butterfly: (a, b, w, expected_a_out, expected_b_out)."""
    vectors = []

    def golden_butterfly(a, b, w):
        b_tw = (b * w) % Q
        a_out = (a + b_tw) % Q
        b_out = (a - b_tw) % Q
        return a_out, b_out

    directed = [
        (0, 0, 0), (0, 0, 1), (1, 1, 1),
        (Q - 1, Q - 1, Q - 1),
        (Q - 1, 0, 1), (0, Q - 1, Q - 1),
    ]
    for a, b, w in directed:
        a_out, b_out = golden_butterfly(a, b, w)
        vectors.append((a, b, w, a_out, b_out))

    random.seed(99)
    for _ in range(num_random):
        a = random.randint(0, Q - 1)
        b = random.randint(0, Q - 1)
        w = random.randint(0, Q - 1)
        a_out, b_out = golden_butterfly(a, b, w)
        vectors.append((a, b, w, a_out, b_out))

    return vectors

def write_pair_vectors(vectors, filename):
    path = SCRIPT_DIR / filename
    with open(path, "w") as f:
        for a, b, r in vectors:
            f.write(f"{a} {b} {r}\n")
    print(f"Wrote {len(vectors)} vectors to {path}")

def write_butterfly_vectors(vectors, filename="butterfly_vectors.txt"):
    path = SCRIPT_DIR / filename
    with open(path, "w") as f:
        for a, b, w, a_out, b_out in vectors:
            f.write(f"{a} {b} {w} {a_out} {b_out}\n")
    print(f"Wrote {len(vectors)} vectors to {path}")

def generate_twiddle_vectors():
    """Vectors for twiddle_rom: (addr, expected_zeta_value), addr = 0..127."""
    ZETA = 17

    def bitrev7(x):
        result = 0
        for i in range(7):
            if x & (1 << i):
                result |= 1 << (6 - i)
        return result

    vectors = []
    for addr in range(128):
        expected = pow(ZETA, bitrev7(addr), Q)
        vectors.append((addr, expected))
    return vectors

def write_twiddle_vectors(vectors, filename="twiddle_vectors.txt"):
    path = SCRIPT_DIR / filename
    with open(path, "w") as f:
        for addr, r in vectors:
            f.write(f"{addr} {r}\n")
    print(f"Wrote {len(vectors)} vectors to {path}")

def generate_address_sequence():
    """Full 7-layer incomplete-NTT butterfly address schedule.
    Mirrors the reference nested-loop structure exactly. Returns list of
    (layer, addr_a, addr_b, twiddle_idx), 896 entries (128 per layer x 7)."""
    seq = []
    k = 1
    for layer, length in enumerate([128, 64, 32, 16, 8, 4, 2]):
        for start in range(0, 256, 2 * length):
            zeta_idx = k
            k += 1
            for j in range(start, start + length):
                seq.append((layer, j, j + length, zeta_idx))
    return seq

def write_address_vectors(seq, filename="address_vectors.txt"):
    path = SCRIPT_DIR / filename
    with open(path, "w") as f:
        for layer, a, b, k in seq:
            f.write(f"{layer} {a} {b} {k}\n")
    print(f"Wrote {len(seq)} vectors to {path}")



def generate_coeff_ram_vectors(num_cycles=300):
    """Vectors for coeff_ram: true dual-port RAM, 256 x 16-bit, synchronous
    read (1-cycle latency), read-before-write on same port.
    Returns list of (addr_a, we_a, wdata_a, addr_b, we_b, wdata_b, exp_rdata_a, exp_rdata_b)."""
    DEPTH = 256
    mem = [0] * DEPTH

    random.seed(456)  # dedicated seed for coeff_ram coverage
    vectors = []
    for _ in range(num_cycles):
        addr_a = random.randint(0, DEPTH - 1)
        addr_b = random.randint(0, DEPTH - 1)
        while addr_b == addr_a:
            addr_b = random.randint(0, DEPTH - 1)

        we_a = random.randint(0, 1)
        we_b = random.randint(0, 1)
        wdata_a = random.randint(0, 0xFFFF) if we_a else 0
        wdata_b = random.randint(0, 0xFFFF) if we_b else 0

        # Read-before-write: capture using OLD mem contents
        exp_rdata_a = mem[addr_a]
        exp_rdata_b = mem[addr_b]

        if we_a:
            mem[addr_a] = wdata_a
        if we_b:
            mem[addr_b] = wdata_b

        vectors.append((addr_a, we_a, wdata_a, addr_b, we_b, wdata_b, exp_rdata_a, exp_rdata_b))

    return vectors

def write_coeff_ram_vectors(vectors, filename="coeff_ram_vectors.txt"):
    path = SCRIPT_DIR / filename
    with open(path, "w") as f:
        for addr_a, we_a, wdata_a, addr_b, we_b, wdata_b, exp_a, exp_b in vectors:
            f.write(f"{addr_a} {we_a} {wdata_a} {addr_b} {we_b} {wdata_b} {exp_a} {exp_b}\n")
    print(f"Wrote {len(vectors)} vectors to {path}")


def golden_ntt_full(coeffs):
    """Reference full incomplete NTT over 256 coefficients, matching
    address_generator's exact sequencing (verified 896/896) and
    twiddle_rom's exact zeta values (verified 128/128). Operates
    in-place semantics on a copy; returns the transformed array."""
    ZETA = 17

    def bitrev7(x):
        result = 0
        for i in range(7):
            if x & (1 << i):
                result |= 1 << (6 - i)
        return result

    # zetas[i] for i = 0..127, same definition as twiddle_rom
    zetas = [pow(ZETA, bitrev7(i), Q) for i in range(128)]

    a = list(coeffs)
    k = 1
    for layer, length in enumerate([128, 64, 32, 16, 8, 4, 2]):
        for start in range(0, 256, 2 * length):
            zeta = zetas[k]
            k += 1
            for j in range(start, start + length):
                b_tw = (a[j + length] * zeta) % Q
                a_out = (a[j] + b_tw) % Q
                b_out = (a[j] - b_tw) % Q
                a[j] = a_out
                a[j + length] = b_out
    return a

def generate_controller_test_vectors(num_random_coeffs=256):
    """End-to-end golden vector for controller.v: a random 256-coefficient
    input array and its fully transformed NTT output, both mod Q.
    Returns (input_list, output_list), each length 256."""
    random.seed(2024)
    coeffs_in = [random.randint(0, Q - 1) for _ in range(num_random_coeffs)]
    coeffs_out = golden_ntt_full(coeffs_in)
    return coeffs_in, coeffs_out

def write_controller_vectors(coeffs_in, coeffs_out, filename="controller_vectors.txt"):
    """One line per coefficient index: 'idx input_value expected_output_value'."""
    path = SCRIPT_DIR / filename
    with open(path, "w") as f:
        for idx in range(len(coeffs_in)):
            f.write(f"{idx} {coeffs_in[idx]} {coeffs_out[idx]}\n")
    print(f"Wrote {len(coeffs_in)} vectors to {path}")

def trace_ntt_address(target_addrs=(0, 2)):
    """Debug helper: prints every butterfly step that touches target_addrs,
    with layer, addr_a, addr_b, twiddle idx, rdata_a/b, and outputs -- for
    cross-checking against controller.v's S_EXEC $display trace."""
    ZETA = 17

    def bitrev7(x):
        result = 0
        for i in range(7):
            if x & (1 << i):
                result |= 1 << (6 - i)
        return result

    zetas = [pow(ZETA, bitrev7(i), Q) for i in range(128)]

    random.seed(2024)  # SAME seed as generate_controller_test_vectors
    a = [random.randint(0, Q - 1) for _ in range(256)]

    k = 1
    for layer, length in enumerate([128, 64, 32, 16, 8, 4, 2]):
        for start in range(0, 256, 2 * length):
            zeta = zetas[k]
            zeta_idx = k
            k += 1
            for j in range(start, start + length):
                addr_a, addr_b = j, j + length
                rdata_a, rdata_b = a[addr_a], a[addr_b]
                b_tw = (rdata_b * zeta) % Q
                a_out = (rdata_a + b_tw) % Q
                b_out = (rdata_a - b_tw) % Q
                if addr_a in target_addrs or addr_b in target_addrs:
                    print(f"  layer={layer} a={addr_a} b={addr_b} k={zeta_idx} "
                          f"rdata_a={rdata_a} rdata_b={rdata_b} w={zeta} -> a_out={a_out} b_out={b_out}")
                a[addr_a] = a_out
                a[addr_b] = b_out

if __name__ == "__main__":
    # ... (existing code stays as-is) ...

    print("\n--- Python golden trace for addresses 0 and 2 ---")
    trace_ntt_address()

if __name__ == "__main__":
    vectors = generate_vectors()
    write_vectors(vectors)




    # Sanity print of the first few, so you can eyeball them
    print("\nFirst 10 barrett vectors (x -> x mod 3329):")
    for x, r in vectors[:10]:
        print(f"  {x:>8} -> {r}")

    mm_vectors = generate_mod_mult_vectors()
    write_mod_mult_vectors(mm_vectors)
    print("\nFirst 10 mod_mult vectors (a, b -> a*b mod 3329):")
    for a, b, r in mm_vectors[:10]:
        print(f"  ({a:>4}, {b:>4}) -> {r}")

    add_vectors = generate_mod_add_vectors()
    write_pair_vectors(add_vectors, "mod_add_vectors.txt")

    sub_vectors = generate_mod_sub_vectors()
    write_pair_vectors(sub_vectors, "mod_sub_vectors.txt")

    bf_vectors = generate_butterfly_vectors()
    write_butterfly_vectors(bf_vectors)
    print("\nFirst 5 butterfly vectors (a, b, w -> a_out, b_out):")
    for a, b, w, a_out, b_out in bf_vectors[:5]:
        print(f"  ({a:>4}, {b:>4}, {w:>4}) -> ({a_out}, {b_out})")

    tw_vectors = generate_twiddle_vectors()
    write_twiddle_vectors(tw_vectors)
    print("\nFirst 5 twiddle vectors (addr -> zeta value):")
    for addr, r in tw_vectors[:5]:
        print(f"  {addr:>3} -> {r}")

    addr_seq = generate_address_sequence()
    write_address_vectors(addr_seq)
    print("\nFirst 5 address sequence entries (layer, addr_a, addr_b, twiddle_idx):")
    for e in addr_seq[:5]:
        print(f"  {e}")
    print("Total entries:", len(addr_seq), "(should be 896)")
    

    ram_vectors = generate_coeff_ram_vectors()
    write_coeff_ram_vectors(ram_vectors)
    print("\nFirst 5 coeff_ram vectors (addr_a we_a wdata_a addr_b we_b wdata_b -> exp_a exp_b):")
    for v in ram_vectors[:5]:
        print(f"  {v}")


    ctrl_in, ctrl_out = generate_controller_test_vectors()
    write_controller_vectors(ctrl_in, ctrl_out)
    print("\nFirst 5 controller vectors (idx input -> expected_output):")
    for idx in range(5):
        print(f"  {idx}: {ctrl_in[idx]} -> {ctrl_out[idx]}")

        print("\n--- Python golden trace for addresses 0 and 2 ---")
    trace_ntt_address()