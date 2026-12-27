#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>

#include "fpga_bridge.h"
#include "fpga_timing.h"
#include "spi_manager.h"
#include "interrupt_manager.h"

enum {
    CMD_INFO = 0x10, CMD_LOAD, CMD_RUN, CMD_STATUS, CMD_READ, CMD_RESET,
    CMD_CLEAN, CMD_LOAD_PACKED, CMD_READ_PACKED,
    CMD_LOAD_HASH, CMD_ENCAP, CMD_READ_ENCAP,
    FRAME_LOAD = 519, FRAME_READ = 518,
    FRAME_LOAD_PACKED = 391, FRAME_READ_PACKED = 390,
    RUN_MATRIX = 6, RUN_FULL = 7, MATRIX_SLOTS = 19,
    FULL_RESULT = 1120, FULL_FRAME = 1126,
    STATUS_DONE = 1, STATUS_BUSY = 2, STATUS_VALID = 4, STATUS_SCRUB = 8,
    COMMAND_TIMEOUT_MS = 20,
};

static K_MUTEX_DEFINE(owner);
static struct fpga_stats stats;
static bool ready;
static uint8_t slot_count;
static bool poly_capable, fast_clock;
static bool matrix_capable;
static uint8_t sequence;
static uint8_t tx[IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP) ? FULL_FRAME : FRAME_LOAD];
static uint8_t rx[IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP) ? FULL_FRAME : FRAME_READ];
static uint16_t result[FPGA_NUM_COEFFS];
#ifdef CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL
static bool cache_valid;
static uint8_t cache_digest[32];
#endif
#ifdef CONFIG_WEARABLE_FPGA_MATRIX_BENCH
static uint16_t matrix_result[4][FPGA_NUM_COEFFS];
#endif

void fpga_clear(void *address, unsigned int length)
{
    volatile uint8_t *bytes = address;

    while (length--) {
        *bytes++ = 0;
    }
}

static uint16_t crc16(const uint8_t *data, size_t size)
{
    uint16_t crc = 0xffff;

    while (size--) {
        uint32_t folded = (crc >> 8) ^ *data++;
        folded ^= folded >> 4;
        crc = (uint16_t)((crc << 8) ^ (folded << 12) ^
                         (folded << 5) ^ folded);
    }
    return crc;
}

static int bus(const uint8_t *send, uint8_t *receive, size_t size)
{
    stats.frames++;
    stats.bytes += size;
    fpga_timestamp_t begin = fpga_now();
    int ret = spi_manager_frame(send, receive, size);
    stats.spi_ns += fpga_elapsed_ns(begin);
    return ret;
}

static void seal_request(uint8_t *packet, size_t size)
{
    uint16_t crc = crc16(packet, size - 2);

    packet[size - 2] = crc >> 8;
    packet[size - 1] = crc;
}

static int read_status(uint8_t request, uint8_t *status)
{
    const uint8_t status_tx[6] = {CMD_STATUS};
    uint8_t status_rx[6] = {0};
    stats.status_frames++;
    int ret = bus(status_tx, status_rx, sizeof(status_tx));

    if (ret) {
        return ret;
    }
    if (status_rx[2] != 0xa5 || (status_rx[4] & 0xf0) ||
        ((status_rx[4] & STATUS_DONE) && (status_rx[4] & STATUS_BUSY))) {
        return -EBADMSG;
    }
    if (status_rx[3] != request) {
        return -ESTALE;
    }
    *status = status_rx[4];
    return status_rx[5] ? -EPROTO : 0;
}

static int wait_status(uint8_t request, uint8_t required, bool command)
{
    int64_t deadline = k_uptime_get() + COMMAND_TIMEOUT_MS;
    uint8_t status;
    int ret;
    bool first = true;
    fpga_timestamp_t begin = fpga_now();

    do {
        ret = read_status(request, &status);
        if (command && first) {
            stats.accept_status_ns += fpga_elapsed_ns(begin);
        }
        if (ret) {
            return ret;
        }
        if (!(status & (STATUS_BUSY | STATUS_SCRUB))) {
            return (status & required) == required ? 0 : -EPROTO;
        }
        if (command && first && IS_ENABLED(CONFIG_WEARABLE_FPGA_DONE_IRQ)) {
            // GPIO is a wake hint. The next poll still verifies the sequence.
            k_sem_take(interrupt_manager_get_fpga_sem(), K_MSEC(1));
        } else if (command && IS_ENABLED(CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL)) {
            /* Core timing is deterministic after the public data has loaded.
             * Recheck early for errors, then avoid polling throughout BUSY. */
            unsigned int first_delay = IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP) ? 1800 : 1150;
            k_usleep(first ? first_delay : 100);
        }
        first = false;
    } while (k_uptime_get() < deadline);

    return -ETIMEDOUT;
}

static int scrub_locked(uint8_t cmd)
{
#ifdef CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL
    if (cmd == CMD_RESET) {
        cache_valid = false;
    }
#endif
    uint8_t request[4] = {cmd, ++sequence};
    seal_request(request, sizeof(request));
    int ret = bus(request, NULL, sizeof(request));

    return ret ? ret : wait_status(sequence, 0, false);
}

static bool supported_image(const uint8_t info[7])
{
    if (info[2] != 0xa5 || info[3] != 0x5a) {
        return false;
    }
    if (IS_ENABLED(CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL)) {
        bool full = IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP);
        return info[4] == (full ? 3 : 2) && info[5] == MATRIX_SLOTS &&
               (info[6] & (full ? 8 : 4));
    }
    return info[4] == 1 && (info[5] == 1 || info[5] == 4);
}

int fpga_bridge_init(void)
{
    const uint8_t info_tx[7] = {CMD_INFO};
    uint8_t info_rx[7] = {0};
    int ret;

    k_mutex_lock(&owner, K_FOREVER);
    ready = false;
    ret = bus(info_tx, info_rx, sizeof(info_tx));
    if (!ret && !supported_image(info_rx)) {
        ret = -ENODEV;
    }
    if (!ret) {
        ret = scrub_locked(CMD_RESET);
    }
    if (!ret && IS_ENABLED(CONFIG_WEARABLE_FPGA_DONE_IRQ)) {
        interrupt_manager_enable_fpga_done();
    }
    ready = ret == 0;
    slot_count = ready ? info_rx[5] : 0;
    poly_capable = ready && (info_rx[6] & 1);
    fast_clock = ready && (info_rx[6] & 2);
    matrix_capable = ready && (info_rx[6] & 4);
    k_mutex_unlock(&owner);
    return ret;
}

int fpga_bridge_set_frequency(uint32_t hz)
{
    int ret;

    k_mutex_lock(&owner, K_FOREVER);
    if (hz == 4000000 && !fast_clock) {
        ret = -ENOTSUP;
    } else {
        ret = spi_manager_set_frequency(hz);
        if (!ret) {
            ready = false;
        }
    }
    k_mutex_unlock(&owner);
    return ret;
}

static uint16_t reduce_residue(uint32_t value)
{
    /* For values below 2^24 this quotient is exact or one too small. */
    uint32_t quotient = (uint32_t)(((uint64_t)value * 5039u) >> 24);
    uint32_t remainder = value - quotient * 3329u;
    uint32_t corrected = remainder - 3329u;
    return (uint16_t)(corrected + ((0u - (corrected >> 31)) & 3329u));
}

static int load(const uint16_t *in, const int16_t *signed_in, bool ntt_domain, uint8_t slot)
{
    fpga_timestamp_t pack_begin = fpga_now();
    bool packed = matrix_capable;
    size_t size = packed ? FRAME_LOAD_PACKED : FRAME_LOAD;
    tx[0] = packed ? CMD_LOAD_PACKED : CMD_LOAD;
    tx[1] = ++sequence;
    tx[2] = slot | (ntt_domain ? 0x80 : 0);
    tx[3] = FPGA_NUM_COEFFS >> 8;
    tx[4] = FPGA_NUM_COEFFS & 0xff;
    for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i += 2) {
        uint16_t a = signed_in ? reduce_residue((int32_t)signed_in[i] + 33290) : in[i];
        uint16_t b = signed_in ? reduce_residue((int32_t)signed_in[i + 1] + 33290) : in[i + 1];
        if (!signed_in && (a >= 3329 || b >= 3329)) {
            return -EINVAL;
        }
        uint8_t *pair = tx + 5 + (packed ? 3 * i / 2 : 2 * i);
        if (packed) {
            pair[0] = a;
            pair[1] = (a >> 8) | (b << 4);
            pair[2] = b >> 4;
        } else {
            pair[0] = a >> 8;
            pair[1] = a;
            pair[2] = b >> 8;
            pair[3] = b;
        }
    }
    seal_request(tx, size);
    stats.prepare_ns += fpga_elapsed_ns(pack_begin);
    uint64_t before_spi = stats.spi_ns;
    int ret = bus(tx, NULL, size);

    stats.upload_ns += stats.spi_ns - before_spi;

    if (!ret) {
        fpga_timestamp_t wait_begin = fpga_now();
        ret = wait_status(sequence, STATUS_VALID, false);
        stats.load_ack_ns += fpga_elapsed_ns(wait_begin);
    }
    return ret;
}

static int run(uint8_t op, uint8_t dst, uint8_t lhs, uint8_t rhs)
{
    uint8_t request[8] = {CMD_RUN, ++sequence, op, dst, lhs, rhs};
    fpga_timestamp_t begin = fpga_now();
    fpga_timestamp_t start = begin;
    if (IS_ENABLED(CONFIG_WEARABLE_FPGA_DONE_IRQ)) {
        k_sem_reset(interrupt_manager_get_fpga_sem());
    }
    seal_request(request, sizeof(request));
    int ret = bus(request, NULL, sizeof(request));

    stats.command_ns += fpga_elapsed_ns(begin);
    if (!ret) {
        begin = fpga_now();
        ret = wait_status(sequence, STATUS_DONE | STATUS_VALID, true);
        stats.wait_ns += fpga_elapsed_ns(begin);
    }
    if (!ret) {
        stats.completed++;
        stats.operations[op]++;
        stats.commands_ns[op] += fpga_elapsed_ns(start);
    }
    return ret;
}

static int read_result(uint8_t slot)
{
    bool packed = matrix_capable;
    size_t size = packed ? FRAME_READ_PACKED : FRAME_READ;
    memset(tx, 0, size);
    tx[0] = packed ? CMD_READ_PACKED : CMD_READ;
    tx[1] = sequence;
    tx[2] = slot;
    fpga_timestamp_t begin = fpga_now();
    int ret = bus(tx, rx, size);
    stats.readback_ns += fpga_elapsed_ns(begin);

    if (ret) {
        return ret;
    }
    begin = fpga_now();
    if (rx[3] != 0xa5 ||
        crc16(rx + 4, size - 6) != (((uint16_t)rx[size - 2] << 8) | rx[size - 1])) {
        return -EBADMSG;
    }
    for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i += 2) {
        const uint8_t *pair = rx + 4 + (packed ? 3 * i / 2 : 2 * i);
        if (packed) {
            result[i] = pair[0] | ((uint16_t)(pair[1] & 15) << 8);
            result[i + 1] = (pair[1] >> 4) | ((uint16_t)pair[2] << 4);
        } else {
            result[i] = ((uint16_t)pair[0] << 8) | pair[1];
            result[i + 1] = ((uint16_t)pair[2] << 8) | pair[3];
        }
        if (result[i] >= 3329 || result[i + 1] >= 3329) {
            return -EBADMSG;
        }
    }
    stats.decode_ns += fpga_elapsed_ns(begin);
    return 0;
}

/* Caller holds owner and has completed or abandoned its last request. */
static int finish_exchange(int ret, uint16_t *out, int16_t *signed_out, bool inverse)
{
    fpga_timestamp_t begin = fpga_now();

    if (ret) {
        stats.recoveries++;
    }
    int cleanup = scrub_locked(CMD_RESET);
    stats.cleanup_ns += fpga_elapsed_ns(begin);
    begin = fpga_now();

    if (cleanup) {
        ready = false;
        if (!ret) {
            ret = cleanup;
        }
    }
    if (ret) {
        stats.errors++;
    } else if (signed_out) {
        for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i++) {
            signed_out[i] = inverse ? reduce_residue((uint32_t)result[i] * 2285u) : result[i];
        }
    } else {
        memcpy(out, result, sizeof(result));
    }

    fpga_clear(tx, sizeof(tx));
    fpga_clear(rx, sizeof(rx));
    fpga_clear(result, sizeof(result));
    stats.commit_ns += fpga_elapsed_ns(begin);
    k_mutex_unlock(&owner);
    return ret;
}

static int transform_poly(const uint16_t *in, uint16_t *out, int16_t *signed_io,
                          enum fpga_transform op)
{
    k_mutex_lock(&owner, K_FOREVER);
    if (!ready) {
        k_mutex_unlock(&owner);
        return -ENODEV;
    }

    int ret = load(in, signed_io, op == FPGA_INVERSE, 0);
    if (!ret) {
        ret = run(op == FPGA_ROUNDTRIP ? FPGA_FORWARD : op, 0, 0, 0);
    }
    if (!ret && op == FPGA_ROUNDTRIP) {
        ret = run(FPGA_INVERSE, 0, 0, 0);
    }
    if (!ret) {
        ret = read_result(0);
    }
    return finish_exchange(ret, out, signed_io, op == FPGA_INVERSE);
}

int fpga_transform_poly(const uint16_t *in, uint16_t *out, enum fpga_transform op)
{
    if (!in || !out || op < FPGA_FORWARD || op > FPGA_ROUNDTRIP) {
        return -EINVAL;
    }
    return transform_poly(in, out, NULL, op);
}

int fpga_transform_wolfssl(int16_t *poly, bool inverse)
{
    if (!poly) {
        return -EINVAL;
    }
    return transform_poly(NULL, NULL, poly, inverse ? FPGA_INVERSE : FPGA_FORWARD);
}

int fpga_dot_inverse(const int16_t *secret_ntt, const int16_t *coeffs, uint16_t *out)
{
    enum { INPUT_A = 0, INPUT_B = 1, ACC = 2, MULTIPLY = 3, ACCUMULATE = 5 };
    int ret = 0;

    if (!secret_ntt || !coeffs || !out) {
        return -EINVAL;
    }
    k_mutex_lock(&owner, K_FOREVER);
    if (!ready || slot_count != 4 || !poly_capable) {
        k_mutex_unlock(&owner);
        return -ENODEV;
    }

    for (unsigned int i = 0; i < 3 && !ret; i++) {
        ret = load(NULL, secret_ntt + i * FPGA_NUM_COEFFS, true, INPUT_A);
        if (!ret) {
            ret = load(NULL, coeffs + i * FPGA_NUM_COEFFS, false, INPUT_B);
        }
        if (!ret) {
            ret = run(FPGA_FORWARD, INPUT_B, INPUT_B, 0);
        }
        if (!ret) {
            ret = run(i == 0 ? MULTIPLY : ACCUMULATE, ACC, INPUT_A, INPUT_B);
        }
    }
    if (!ret) {
        ret = run(FPGA_INVERSE, ACC, ACC, 0);
    }
    if (!ret) {
        ret = read_result(ACC);
    }
    return finish_exchange(ret, out, NULL, false);
}

#ifdef CONFIG_WEARABLE_FPGA_PACKED_PROTOCOL
static int provision_public(const int16_t *matrix, const int16_t *public_vector,
                            const uint8_t digest[32], bool retain)
{
    if (retain && cache_valid && !memcmp(cache_digest, digest, sizeof(cache_digest))) {
        stats.resident_hits++;
        return 0;
    }
    int ret = cache_valid ? scrub_locked(CMD_RESET) : 0;
    for (unsigned int i = 0; i < 12 && !ret; i++) {
        const int16_t *poly = i < 9 ? matrix + i * FPGA_NUM_COEFFS :
                                     public_vector + (i - 9) * FPGA_NUM_COEFFS;
        ret = load(NULL, poly, true, 7 + i);
    }
    if (!ret && IS_ENABLED(CONFIG_WEARABLE_FPGA_FULL_ENCAP)) {
        uint8_t packet[36] = {CMD_LOAD_HASH, ++sequence};
        memcpy(packet + 2, digest, sizeof(cache_digest));
        seal_request(packet, sizeof(packet));
        ret = bus(packet, NULL, sizeof(packet));
        if (!ret) {
            ret = wait_status(sequence, STATUS_VALID, false);
        }
    }
    if (!ret && retain) {
        stats.resident_loads++;
        memcpy(cache_digest, digest, sizeof(cache_digest));
        cache_valid = true;
    }
    return ret;
}

static int finish_matrix_job(int ret, bool retain)
{
    fpga_timestamp_t begin = fpga_now();
    if (!ret) {
        ret = scrub_locked(retain ? CMD_CLEAN : CMD_RESET);
    }
    if (ret) {
        stats.errors++;
        stats.recoveries++;
        if (scrub_locked(CMD_RESET)) {
            ready = false;
        }
    }
    stats.cleanup_ns += fpga_elapsed_ns(begin);
    return ret;
}

#endif

#ifdef CONFIG_WEARABLE_FPGA_MATRIX_BENCH
int fpga_matrix_inverse(const int16_t *matrix, const int16_t *public_vector,
                        const int16_t *noise, const uint8_t digest[32],
                        const int16_t *e1, const int16_t *e2, const int16_t *message,
                        int16_t *u, int16_t *v)
{
    const bool retain = IS_ENABLED(CONFIG_WEARABLE_FPGA_MATRIX_RETAIN);
    k_mutex_lock(&owner, K_FOREVER);
    if (!ready || !matrix_capable) {
        k_mutex_unlock(&owner);
        return -ENODEV;
    }

    int ret = provision_public(matrix, public_vector, digest, retain);
    for (unsigned int i = 0; i < 3 && !ret; i++) {
        ret = load(NULL, noise + i * FPGA_NUM_COEFFS, false, i);
    }
    if (!ret) {
        ret = run(RUN_MATRIX, 0, 0, 0);
    }
    for (unsigned int i = 0; i < 4 && !ret; i++) {
        ret = read_result(3 + i);
        if (!ret) {
            memcpy(matrix_result[i], result, sizeof(result));
        }
    }
    ret = finish_matrix_job(ret, retain);
    fpga_timestamp_t begin = fpga_now();
    if (!ret) {
        for (unsigned int row = 0; row < 3; row++) {
            for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i++) {
                unsigned int index = row * FPGA_NUM_COEFFS + i;
                u[index] = reduce_residue(matrix_result[row][i] + e1[index] + 33290);
            }
        }
        for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i++) {
            v[i] = reduce_residue(matrix_result[3][i] + e2[i] + message[i] + 66580);
        }
    }
    fpga_clear(tx, sizeof(tx));
    fpga_clear(rx, sizeof(rx));
    fpga_clear(result, sizeof(result));
    fpga_clear(matrix_result, sizeof(matrix_result));
    stats.commit_ns += fpga_elapsed_ns(begin);
    k_mutex_unlock(&owner);
    return ret;
}
#endif

#ifdef CONFIG_WEARABLE_FPGA_FULL_ENCAP
int fpga_full_encapsulate(const int16_t *matrix, const int16_t *public_vector,
                         const uint8_t digest[32], const uint8_t random[32],
                         uint8_t ciphertext[1088], uint8_t secret[32])
{
    k_mutex_lock(&owner, K_FOREVER);
    stats.full_attempts++;
    if (!ready || !matrix_capable) {
        k_mutex_unlock(&owner);
        return -ENODEV;
    }
    int ret = provision_public(matrix, public_vector, digest, true);
    if (!ret) {
        fpga_timestamp_t begin = fpga_now();
        uint8_t request[36] = {CMD_ENCAP, ++sequence};
        memcpy(request + 2, random, 32);
        seal_request(request, sizeof(request));
        ret = bus(request, NULL, sizeof(request));
        fpga_clear(request, sizeof(request));
        stats.command_ns += fpga_elapsed_ns(begin);
        if (!ret) {
            begin = fpga_now();
            ret = wait_status(sequence, STATUS_DONE | STATUS_VALID, true);
            stats.wait_ns += fpga_elapsed_ns(begin);
        }
    }
    if (!ret) {
        memset(tx, 0, FULL_FRAME);
        tx[0] = CMD_READ_ENCAP;
        tx[1] = sequence;
        fpga_timestamp_t begin = fpga_now();
        ret = bus(tx, rx, FULL_FRAME);
        stats.readback_ns += fpga_elapsed_ns(begin);
    }
    if (!ret) {
        fpga_timestamp_t begin = fpga_now();
        uint16_t expected_crc = ((uint16_t)rx[FULL_FRAME - 2] << 8) | rx[FULL_FRAME - 1];
        if (rx[3] != 0xa5 || crc16(rx + 4, FULL_RESULT) != expected_crc) {
            ret = -EBADMSG;
        }
        stats.decode_ns += fpga_elapsed_ns(begin);
    }
    ret = finish_matrix_job(ret, true);
    fpga_timestamp_t begin = fpga_now();
    if (!ret) {
        memcpy(ciphertext, rx + 4, 1088);
        memcpy(secret, rx + 4 + 1088, 32);
        stats.completed++;
        stats.operations[RUN_FULL]++;
    }
    fpga_clear(rx, sizeof(rx));
    fpga_clear(tx, sizeof(tx));
    stats.commit_ns += fpga_elapsed_ns(begin);
    k_mutex_unlock(&owner);
    return ret;
}
#endif

void fpga_stats_reset(void)
{
    k_mutex_lock(&owner, K_FOREVER);
    memset(&stats, 0, sizeof(stats));
    k_mutex_unlock(&owner);
}

struct fpga_stats fpga_stats_get(void)
{
    k_mutex_lock(&owner, K_FOREVER);
    struct fpga_stats snapshot = stats;
    k_mutex_unlock(&owner);
    return snapshot;
}
