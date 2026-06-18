#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "ntt_accelerator.h"
#include "fpga_bridge.h"

LOG_MODULE_REGISTER(ntt_accelerator, LOG_LEVEL_INF);

/* ─── Init ───────────────────────────────── */
int ntt_accelerator_init(void)
{
    int ret;

    LOG_INF("Initializing NTT Accelerator...");

    ret = fpga_bridge_init();
    if (ret < 0)
    {
        LOG_ERR("FPGA bridge init failed (%d)", ret);
        return ret;
    }

    LOG_INF("NTT Accelerator ready");

    return 0;
}

/* ─── NTT Compute ────────────────────────── */
int ntt_compute(const uint16_t *poly_in,
                uint16_t       *poly_out)
{
    int ret;

    /* Convert polynomial to byte array for SPI */
    /* Each coefficient is 2 bytes (uint16_t)   */
    uint8_t tx_buf[NTT_DATA_SIZE];
    uint8_t rx_buf[NTT_DATA_SIZE];

    /* Pack coefficients into byte buffer */
    /* Little endian — LSB first          */
    for (int i = 0; i < NTT_N; i++)
    {
        tx_buf[i * 2]     = (uint8_t)(poly_in[i] & 0xFF);
        tx_buf[i * 2 + 1] = (uint8_t)(poly_in[i] >> 8);
    }

    /* Step 1 — Send polynomial to FPGA */
    ret = fpga_bridge_send_data(FPGA_CMD_NTT_COMPUTE,
                                tx_buf,
                                NTT_DATA_SIZE);
    if (ret < 0)
    {
        LOG_ERR("Failed to send polynomial to FPGA");
        return ret;
    }

    /* Step 2 — Sleep until FPGA done interrupt fires */
    ret = fpga_bridge_wait_done();
    if (ret < 0)
    {
        LOG_ERR("FPGA NTT computation failed");
        return ret;
    }

    /* Step 3 — Read NTT result from FPGA */
    ret = fpga_bridge_read_result(rx_buf,
                                  NTT_DATA_SIZE);
    if (ret < 0)
    {
        LOG_ERR("Failed to read NTT result");
        return ret;
    }

    /* Unpack result bytes back to coefficients */
    for (int i = 0; i < NTT_N; i++)
    {
        poly_out[i] = (uint16_t)rx_buf[i * 2]
                    | ((uint16_t)rx_buf[i * 2 + 1] << 8);
    }

    LOG_INF("NTT computation complete");

    return 0;
}