#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>

#include "fpga_bridge.h"
#include "fpga_timing.h"
#include "spi_manager.h"
#include "interrupt_manager.h"

enum {
    CMD_INFO = 0x10, CMD_LOAD, CMD_RUN, CMD_STATUS, CMD_READ, CMD_RESET,
    FRAME_LOAD = 519, FRAME_READ = 518,
    STATUS_DONE = 1, STATUS_BUSY = 2, STATUS_VALID = 4, STATUS_SCRUB = 8,
    COMMAND_TIMEOUT_MS = 20,
};

static K_MUTEX_DEFINE(owner);
static struct fpga_stats stats;
static bool ready;
static uint8_t slot_count;
static bool poly_capable, fast_clock;
static uint8_t sequence;
static uint8_t tx[FRAME_LOAD];
static uint8_t rx[FRAME_READ];
static uint16_t result[FPGA_NUM_COEFFS];
static uint16_t canonical[FPGA_NUM_COEFFS];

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
        crc ^= (uint16_t)*data++ << 8;
        for (unsigned int bit = 0; bit < 8; bit++) {
            uint16_t mask = (uint16_t)(0u - (crc >> 15));
            crc = (uint16_t)((crc << 1) ^ (0x1021 & mask));
        }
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

static int send_request(uint8_t *packet, size_t size)
{
    fpga_timestamp_t begin = fpga_now();
    uint16_t crc = crc16(packet, size - 2);

    packet[size - 2] = crc >> 8;
    packet[size - 1] = crc;
    stats.prepare_ns += fpga_elapsed_ns(begin);
    return bus(packet, NULL, size);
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
        }
        first = false;
    } while (k_uptime_get() < deadline);

    return -ETIMEDOUT;
}

static int reset_locked(void)
{
    uint8_t request[4] = {CMD_RESET, ++sequence};
    int ret = send_request(request, sizeof(request));

    return ret ? ret : wait_status(sequence, 0, false);
}

int fpga_bridge_init(void)
{
    const uint8_t info_tx[7] = {CMD_INFO};
    uint8_t info_rx[7] = {0};
    int ret;

    k_mutex_lock(&owner, K_FOREVER);
    ready = false;
    ret = bus(info_tx, info_rx, sizeof(info_tx));
    if (!ret && (info_rx[2] != 0xa5 || info_rx[3] != 0x5a ||
                 info_rx[4] != 1 || (info_rx[5] != 1 && info_rx[5] != 4))) {
        ret = -ENODEV;
    }
    if (!ret) {
        ret = reset_locked();
    }
    if (!ret && IS_ENABLED(CONFIG_WEARABLE_FPGA_DONE_IRQ)) {
        interrupt_manager_enable_fpga_done();
    }
    ready = ret == 0;
    slot_count = ready ? info_rx[5] : 0;
    poly_capable = ready && (info_rx[6] & 1);
    fast_clock = ready && (info_rx[6] & 2);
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

static int load(const uint16_t *in, bool ntt_domain, uint8_t slot)
{
    fpga_timestamp_t pack_begin = fpga_now();
    tx[0] = CMD_LOAD;
    tx[1] = ++sequence;
    tx[2] = slot | (ntt_domain ? 0x80 : 0);
    tx[3] = FPGA_NUM_COEFFS >> 8;
    tx[4] = FPGA_NUM_COEFFS & 0xff;
    for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i++) {
        if (in[i] >= 3329) {
            return -EINVAL;
        }
        tx[5 + 2 * i] = in[i] >> 8;
        tx[6 + 2 * i] = in[i];
    }
    stats.prepare_ns += fpga_elapsed_ns(pack_begin);
    uint64_t before_spi = stats.spi_ns;
    int ret = send_request(tx, FRAME_LOAD);

    stats.upload_ns += stats.spi_ns - before_spi;

    return ret ? ret : wait_status(sequence, STATUS_VALID, false);
}

static int run(uint8_t op, uint8_t dst, uint8_t lhs, uint8_t rhs)
{
    uint8_t request[8] = {CMD_RUN, ++sequence, op, dst, lhs, rhs};
    fpga_timestamp_t begin = fpga_now();
    fpga_timestamp_t start = begin;
    if (IS_ENABLED(CONFIG_WEARABLE_FPGA_DONE_IRQ)) {
        k_sem_reset(interrupt_manager_get_fpga_sem());
    }
    int ret = send_request(request, sizeof(request));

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
    memset(tx, 0, FRAME_READ);
    tx[0] = CMD_READ;
    tx[1] = sequence;
    tx[2] = slot;
    fpga_timestamp_t begin = fpga_now();
    int ret = bus(tx, rx, FRAME_READ);
    stats.readback_ns += fpga_elapsed_ns(begin);

    if (ret) {
        return ret;
    }
    begin = fpga_now();
    if (rx[3] != 0xa5 ||
        crc16(rx + 4, 2 * FPGA_NUM_COEFFS) != (((uint16_t)rx[516] << 8) | rx[517])) {
        return -EBADMSG;
    }
    for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i++) {
        result[i] = ((uint16_t)rx[4 + 2 * i] << 8) | rx[5 + 2 * i];
        if (result[i] >= 3329) {
            return -EBADMSG;
        }
    }
    stats.decode_ns += fpga_elapsed_ns(begin);
    return 0;
}

/* Caller holds owner and has completed or abandoned its last request. */
static int finish_exchange(int ret, uint16_t *out)
{
    fpga_timestamp_t begin = fpga_now();

    if (ret) {
        stats.recoveries++;
    }
    int cleanup = reset_locked();

    stats.cleanup_ns += fpga_elapsed_ns(begin);
    if (cleanup) {
        ready = false;
        if (!ret) {
            ret = cleanup;
        }
    }
    if (ret) {
        stats.errors++;
    } else {
        memcpy(out, result, sizeof(result));
    }

    fpga_clear(tx, sizeof(tx));
    fpga_clear(rx, sizeof(rx));
    fpga_clear(result, sizeof(result));
    fpga_clear(canonical, sizeof(canonical));
    k_mutex_unlock(&owner);
    return ret;
}

int fpga_transform_poly(const uint16_t *in, uint16_t *out, enum fpga_transform op)
{
    if (!in || !out || op < FPGA_FORWARD || op > FPGA_ROUNDTRIP) {
        return -EINVAL;
    }
    k_mutex_lock(&owner, K_FOREVER);
    if (!ready) {
        k_mutex_unlock(&owner);
        return -ENODEV;
    }

    int ret = load(in, op == FPGA_INVERSE, 0);
    if (!ret) {
        ret = run(op == FPGA_ROUNDTRIP ? FPGA_FORWARD : op, 0, 0, 0);
    }
    if (!ret && op == FPGA_ROUNDTRIP) {
        ret = run(FPGA_INVERSE, 0, 0, 0);
    }
    if (!ret) {
        ret = read_result(0);
    }
    return finish_exchange(ret, out);
}

static int load_signed(const int16_t *src, bool ntt_domain, uint8_t slot)
{
    fpga_timestamp_t begin = fpga_now();
    for (unsigned int i = 0; i < FPGA_NUM_COEFFS; i++) {
        int32_t residue = src[i] % 3329;
        canonical[i] = (uint16_t)(residue + (residue < 0 ? 3329 : 0));
    }
    stats.prepare_ns += fpga_elapsed_ns(begin);
    return load(canonical, ntt_domain, slot);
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
        ret = load_signed(secret_ntt + i * FPGA_NUM_COEFFS, true, INPUT_A);
        if (!ret) {
            ret = load_signed(coeffs + i * FPGA_NUM_COEFFS, false, INPUT_B);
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
    return finish_exchange(ret, out);
}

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
