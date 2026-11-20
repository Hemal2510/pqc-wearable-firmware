#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <errno.h>
#include <string.h>

#include "fpga_bridge.h"
#include "spi_manager.h"

LOG_MODULE_REGISTER(fpga_bridge, LOG_LEVEL_INF);

/* ---- v5 bitstream commands (kept here so the old header still works) ---- */
#ifndef FPGA_CMD_BURST_WRITE
#define FPGA_CMD_BURST_WRITE  0x06   /* [06][addr][hi][lo][hi][lo]...        */
#endif
#ifndef FPGA_CMD_BURST_READ
#define FPGA_CMD_BURST_READ   0x07   /* [07][addr][dummy][hi][lo][hi][lo]... */
#endif
#ifndef FPGA_CMD_STATUS_FAST
#define FPGA_CMD_STATUS_FAST  0x08   /* [08][dummy][status]                  */
#endif
#ifndef FPGA_CMD_SOFT_RESET
#define FPGA_CMD_SOFT_RESET   0x0F   /* [0F]                                 */
#endif

BUILD_ASSERT(FPGA_NUM_COEFFS == 256, "burst commands assume an 8-bit coefficient address");

#define BURST_WR_LEN  (2 + 2 * FPGA_NUM_COEFFS)
#define BURST_RD_LEN  (3 + 2 * FPGA_NUM_COEFFS)

/* Static (EasyDMA needs RAM buffers, and this keeps the stack small).
 * The bridge is not re-entrant: only one thread may talk to the FPGA at a time. */
static uint8_t bb_tx[BURST_RD_LEN];
static uint8_t bb_rx[BURST_RD_LEN];

/* false = old per-coefficient protocol (works with the v4 and v5 bitstreams)
 * true  = burst frames + fast status (needs the v5 bitstream)               */
static bool g_burst;

/* ---- Instrumentation (uses k_cycle_get_32, the same clock as T3 in main) ---- */
typedef struct {
    uint64_t load_ns, core_ns, read_ns;
    uint32_t n_load, n_core, n_read, n_frames;
} fpga_stats_t;

static fpga_stats_t g_stats;
static uint32_t t_core_start;

static inline uint64_t span_ns(uint32_t a, uint32_t b)
{
    return k_cyc_to_ns_floor64((uint32_t)(b - a));
}

/* All FPGA traffic goes through here so frames get counted */
static int bus(const uint8_t *tx, uint8_t *rx, size_t len)
{
    g_stats.n_frames++;
    return spi_manager_frame(tx, rx, len);
}

void fpga_stats_reset(void)
{
    memset(&g_stats, 0, sizeof(g_stats));
}

void fpga_stats_get(uint32_t *load_us, uint32_t *core_us, uint32_t *read_us, uint32_t *frames)
{
    if (load_us) { *load_us = (uint32_t)(g_stats.load_ns / 1000); }
    if (core_us) { *core_us = (uint32_t)(g_stats.core_ns / 1000); }
    if (read_us) { *read_us = (uint32_t)(g_stats.read_ns / 1000); }
    if (frames)  { *frames  = g_stats.n_frames; }
}

void fpga_stats_print(const char *tag)
{
    LOG_INF("[%s] load %llu us (n=%u) | core %llu us (n=%u) | read %llu us (n=%u) | frames %u",
            tag,
            (unsigned long long)(g_stats.load_ns / 1000), g_stats.n_load,
            (unsigned long long)(g_stats.core_ns / 1000), g_stats.n_core,
            (unsigned long long)(g_stats.read_ns / 1000), g_stats.n_read,
            g_stats.n_frames);
}

/* ---- Mode ------------------------------------------------------------ */
void fpga_bridge_set_burst(bool on)
{
    g_burst = on;
}

bool fpga_bridge_get_burst(void)
{
    return g_burst;
}

/* ---- Init ------------------------------------------------------------ */
int fpga_bridge_init(void)
{
    uint8_t st = 0xFF;

    LOG_INF("Initializing FPGA Bridge...");

    int ret = fpga_read_status(&st);
    if (ret < 0)
    {
        LOG_ERR("FPGA status read failed (%d)", ret);
        return ret;
    }

    LOG_INF("FPGA status byte = 0x%02X", st);

    if (st == 0xFF)
    {
        LOG_WRN("Status 0xFF: the FPGA is not answering (wiring / power / bitstream?)");
        return -ENODEV;
    }

    LOG_INF("FPGA Bridge initialized");

    return 0;
}

/* ---- Single commands ---------------------------------------------------- */
int fpga_write_coeff(uint8_t addr, uint16_t value)
{
    uint8_t tx[4] = { FPGA_CMD_WRITE_COEFF, addr,
                      (uint8_t)(value >> 8), (uint8_t)(value & 0xFF) };

    return bus(tx, NULL, sizeof(tx));
}

int fpga_read_coeff(uint8_t addr, uint16_t *value)
{
    uint8_t tx[4] = { FPGA_CMD_READ_COEFF, addr, 0, 0 };
    uint8_t rx[4] = { 0 };

    int ret = bus(tx, rx, sizeof(tx));
    if (ret < 0)
    {
        return ret;
    }

    *value = ((uint16_t)rx[2] << 8) | rx[3];

    return 0;
}

int fpga_start(void)
{
    uint8_t tx = FPGA_CMD_START;

    t_core_start = k_cycle_get_32();

    return bus(&tx, NULL, 1);
}

int fpga_start_inv(void)
{
    uint8_t tx = FPGA_CMD_START_INV;

    t_core_start = k_cycle_get_32();

    return bus(&tx, NULL, 1);
}

int fpga_read_status(uint8_t *status)
{
    if (g_burst)
    {
        /* v5: the answer comes one byte later, so it still works at 2 MHz */
        uint8_t tx[3] = { FPGA_CMD_STATUS_FAST, 0, 0 };
        uint8_t rx[3] = { 0 };

        int ret = bus(tx, rx, sizeof(tx));
        if (ret < 0)
        {
            return ret;
        }

        *status = rx[2];

        return 0;
    }

    uint8_t tx[2] = { FPGA_CMD_READ_STATUS, 0 };
    uint8_t rx[2] = { 0 };

    int ret = bus(tx, rx, sizeof(tx));
    if (ret < 0)
    {
        return ret;
    }

    *status = rx[1];

    return 0;
}

/* v5 only: resets the FPGA controller (busy/done/FSM) without a power cycle */
int fpga_soft_reset(void)
{
    uint8_t tx = FPGA_CMD_SOFT_RESET;

    int ret = bus(&tx, NULL, 1);

    k_busy_wait(100);

    return ret;
}

/* The FPGA has no DONE pin in use yet, so we poll the status byte over SPI.
 * "core" time = START sent until DONE seen (includes the status-poll frames). */
int fpga_wait_done(uint32_t timeout_ms)
{
    int64_t end = k_uptime_get() + timeout_ms;
    uint8_t st = 0;

    do
    {
        int ret = fpga_read_status(&st);
        if (ret < 0)
        {
            return ret;
        }

        if (st & FPGA_STATUS_DONE)
        {
            g_stats.core_ns += span_ns(t_core_start, k_cycle_get_32());
            g_stats.n_core++;
            return 0;
        }
    } while (k_uptime_get() < end);

    LOG_ERR("FPGA timeout (status 0x%02X)", st);

    return -ETIMEDOUT;
}

/* ---- Whole polynomial --------------------------------------------------- */
static int write_poly_coeffwise(const uint16_t *poly)
{
    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        int ret = fpga_write_coeff((uint8_t)i, poly[i]);
        if (ret < 0)
        {
            return ret;
        }
    }

    return 0;
}

static int read_poly_coeffwise(uint16_t *poly)
{
    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        int ret = fpga_read_coeff((uint8_t)i, &poly[i]);
        if (ret < 0)
        {
            return ret;
        }
    }

    return 0;
}

static int write_poly_burst(const uint16_t *poly)
{
    bb_tx[0] = FPGA_CMD_BURST_WRITE;
    bb_tx[1] = 0;                                   /* start address */

    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        bb_tx[2 + 2 * i] = (uint8_t)(poly[i] >> 8);
        bb_tx[3 + 2 * i] = (uint8_t)(poly[i] & 0xFF);
    }

    return bus(bb_tx, NULL, BURST_WR_LEN);
}

static int read_poly_burst(uint16_t *poly)
{
    memset(bb_tx, 0, BURST_RD_LEN);
    bb_tx[0] = FPGA_CMD_BURST_READ;
    bb_tx[1] = 0;                                   /* start address; byte 2 is the dummy byte */

    int ret = bus(bb_tx, bb_rx, BURST_RD_LEN);
    if (ret < 0)
    {
        return ret;
    }

    for (int i = 0; i < FPGA_NUM_COEFFS; i++)
    {
        poly[i] = ((uint16_t)bb_rx[3 + 2 * i] << 8) | bb_rx[4 + 2 * i];
    }

    return 0;
}

int fpga_write_poly(const uint16_t *poly)
{
    uint32_t t0 = k_cycle_get_32();

    int ret = g_burst ? write_poly_burst(poly) : write_poly_coeffwise(poly);
    if (ret < 0)
    {
        return ret;
    }

    g_stats.load_ns += span_ns(t0, k_cycle_get_32());
    g_stats.n_load++;

    return 0;
}

int fpga_read_poly(uint16_t *poly)
{
    uint32_t t0 = k_cycle_get_32();

    int ret = g_burst ? read_poly_burst(poly) : read_poly_coeffwise(poly);
    if (ret < 0)
    {
        return ret;
    }

    g_stats.read_ns += span_ns(t0, k_cycle_get_32());
    g_stats.n_read++;

    return 0;
}

/* ---- Older names ----------------------------------------------------------- */
int fpga_bridge_wait_done(void)
{
    return fpga_wait_done(100);
}

int fpga_bridge_reset(void)
{
    /* v4 has no reset command (its reset is power-cycling the board);
     * with burst mode on we use the v5 soft reset. */
    uint8_t st = 0;

    if (g_burst)
    {
        return fpga_soft_reset();
    }

    return fpga_read_status(&st);
}

uint8_t fpga_bridge_get_status(void)
{
    uint8_t st = 0xFF;

    if (fpga_read_status(&st) < 0)
    {
        return 0xFF;
    }

    return st;
}