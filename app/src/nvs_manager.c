#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/fs/nvs.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/drivers/flash.h>

#include "nvs_manager.h"

LOG_MODULE_REGISTER(nvs_manager, LOG_LEVEL_INF);

/* ─── NVS Filesystem Instance ────────────── */
static struct nvs_fs fs;

/* ─── Flash partition label ──────────────── */
#define NVS_PARTITION        storage_partition
#define NVS_PARTITION_DEVICE FIXED_PARTITION_DEVICE(NVS_PARTITION)
#define NVS_PARTITION_OFFSET FIXED_PARTITION_OFFSET(NVS_PARTITION)
#define NVS_PARTITION_SIZE   FIXED_PARTITION_SIZE(NVS_PARTITION)

/* ─── Init ───────────────────────────────── */
int nvs_manager_init(void)
{
    int ret;
    struct flash_pages_info info;

    LOG_INF("Initializing NVS Manager...");

    fs.flash_device = NVS_PARTITION_DEVICE;

    if (!device_is_ready(fs.flash_device))
    {
        LOG_ERR("Flash device not ready");
        return -ENODEV;
    }

    fs.offset = NVS_PARTITION_OFFSET;

    ret = flash_get_page_info_by_offs(
        fs.flash_device,
        fs.offset,
        &info);

    if (ret < 0)
    {
        LOG_ERR("Failed to get flash page info");
        return ret;
    }

    fs.sector_size  = info.size;
    fs.sector_count = NVS_PARTITION_SIZE / info.size;

    ret = nvs_mount(&fs);
    if (ret < 0)
    {
        LOG_ERR("NVS mount failed (%d)", ret);
        return ret;
    }

    LOG_INF("NVS mounted: %d sectors of %d bytes",
            fs.sector_count,
            fs.sector_size);

    return 0;
}

/* ─── Device ID ──────────────────────────── */
int nvs_manager_save_device_id(uint32_t id)
{
    int ret = nvs_write(&fs,
                        NVS_ID_DEVICE_ID,
                        &id,
                        sizeof(id));
    if (ret < 0)
    {
        LOG_ERR("Failed to save device ID");
        return ret;
    }

    LOG_INF("Device ID saved: %u", id);
    return 0;
}

int nvs_manager_load_device_id(uint32_t *id)
{
    int ret = nvs_read(&fs,
                       NVS_ID_DEVICE_ID,
                       id,
                       sizeof(*id));
    if (ret < 0)
    {
        /* No device ID stored yet */
        /* Generate one from hardware ID */
        *id = 0xDEADBEEF;
        LOG_WRN("No device ID found, using default");
        return ret;
    }

    LOG_INF("Device ID loaded: %u", *id);
    return 0;
}

/* ─── Kyber Public Key ───────────────────── */
int nvs_manager_save_kyber_pk(const uint8_t *pk,
                               size_t len)
{
    int ret = nvs_write(&fs,
                        NVS_ID_KYBER_PK,
                        pk,
                        len);
    if (ret < 0)
    {
        LOG_ERR("Failed to save Kyber public key");
        return ret;
    }

    LOG_INF("Kyber public key saved (%d bytes)", len);
    return 0;
}

int nvs_manager_load_kyber_pk(uint8_t *pk,
                               size_t len)
{
    int ret = nvs_read(&fs,
                       NVS_ID_KYBER_PK,
                       pk,
                       len);
    if (ret < 0)
    {
        LOG_ERR("Failed to load Kyber public key");
        return ret;
    }

    LOG_INF("Kyber public key loaded (%d bytes)", len);
    return 0;
}

/* ─── Kyber Secret Key ───────────────────── */
int nvs_manager_save_kyber_sk(const uint8_t *sk,
                               size_t len)
{
    int ret = nvs_write(&fs,
                        NVS_ID_KYBER_SK,
                        sk,
                        len);
    if (ret < 0)
    {
        LOG_ERR("Failed to save Kyber secret key");
        return ret;
    }

    LOG_INF("Kyber secret key saved (%d bytes)", len);
    return 0;
}

int nvs_manager_load_kyber_sk(uint8_t *sk,
                               size_t len)
{
    int ret = nvs_read(&fs,
                       NVS_ID_KYBER_SK,
                       sk,
                       len);
    if (ret < 0)
    {
        LOG_ERR("Failed to load Kyber secret key");
        return ret;
    }

    LOG_INF("Kyber secret key loaded (%d bytes)", len);
    return 0;
}

/* ─── Session Ticket ─────────────────────── */
int nvs_manager_save_session_ticket(const uint8_t *ticket,
                                     size_t len)
{
    int ret = nvs_write(&fs,
                        NVS_ID_SESSION_TICKET,
                        ticket,
                        len);
    if (ret < 0)
    {
        LOG_ERR("Failed to save session ticket");
        return ret;
    }

    LOG_INF("Session ticket saved (%d bytes)", len);
    return 0;
}

int nvs_manager_load_session_ticket(uint8_t *ticket,
                                     size_t len)
{
    int ret = nvs_read(&fs,
                       NVS_ID_SESSION_TICKET,
                       ticket,
                       len);
    if (ret < 0)
    {
        LOG_ERR("Failed to load session ticket");
        return ret;
    }

    LOG_INF("Session ticket loaded (%d bytes)", len);
    return 0;
}

bool nvs_manager_has_session_ticket(void)
{
    uint8_t dummy[1];
    int ret = nvs_read(&fs,
                       NVS_ID_SESSION_TICKET,
                       dummy,
                       sizeof(dummy));
    return (ret > 0);
}

/* ─── Sequence Number ────────────────────── */
int nvs_manager_save_seq_number(uint32_t seq)
{
    int ret = nvs_write(&fs,
                        NVS_ID_SEQ_NUMBER,
                        &seq,
                        sizeof(seq));
    if (ret < 0)
    {
        LOG_ERR("Failed to save sequence number");
        return ret;
    }

    return 0;
}

int nvs_manager_load_seq_number(uint32_t *seq)
{
    int ret = nvs_read(&fs,
                       NVS_ID_SEQ_NUMBER,
                       seq,
                       sizeof(*seq));
    if (ret < 0)
    {
        /* First boot — start from 0 */
        *seq = 0;
        LOG_INF("No seq number found, starting from 0");
        return 0;
    }

    LOG_INF("Sequence number loaded: %u", *seq);
    return 0;
}

int nvs_manager_increment_seq(uint32_t *new_seq)
{
    uint32_t current;
    int ret;

    ret = nvs_manager_load_seq_number(&current);
    if (ret < 0)
    {
        return ret;
    }

    current++;
    *new_seq = current;

    ret = nvs_manager_save_seq_number(current);
    if (ret < 0)
    {
        return ret;
    }

    return 0;
}

/* ─── Server Public Key ──────────────────── */
int nvs_manager_save_server_pk(const uint8_t *pk,
                                size_t len)
{
    int ret = nvs_write(&fs,
                        NVS_ID_SERVER_PK,
                        pk,
                        len);
    if (ret < 0)
    {
        LOG_ERR("Failed to save server public key");
        return ret;
    }

    LOG_INF("Server public key saved (%d bytes)", len);
    return 0;
}

int nvs_manager_load_server_pk(uint8_t *pk,
                                size_t len)
{
    int ret = nvs_read(&fs,
                       NVS_ID_SERVER_PK,
                       pk,
                       len);
    if (ret < 0)
    {
        LOG_ERR("Failed to load server public key");
        return ret;
    }

    LOG_INF("Server public key loaded (%d bytes)", len);
    return 0;
}

/* ─── Clear All ──────────────────────────── */
int nvs_manager_clear_all(void)
{
    LOG_WRN("Clearing all NVS data!");

    nvs_delete(&fs, NVS_ID_DEVICE_ID);
    nvs_delete(&fs, NVS_ID_KYBER_PK);
    nvs_delete(&fs, NVS_ID_KYBER_SK);
    nvs_delete(&fs, NVS_ID_SESSION_TICKET);
    nvs_delete(&fs, NVS_ID_SEQ_NUMBER);
    nvs_delete(&fs, NVS_ID_SERVER_PK);

    LOG_INF("NVS cleared");

    return 0;
}