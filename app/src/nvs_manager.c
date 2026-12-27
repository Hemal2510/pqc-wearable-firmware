#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/fs/nvs.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/crc.h>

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
    uint8_t hardware_id[16];
    ssize_t len = hwinfo_get_device_id(hardware_id, sizeof(hardware_id));
    if (len <= 0)
        return len < 0 ? (int)len : -ENODEV;

    /* Keep the existing 32-bit wire field. Enrollment detects collisions. */
    *id = crc32_ieee(hardware_id, len);
    if (*id == 0 || *id == 0xDEADBEEF)
        return -EINVAL;
    return 0;
}

int nvs_manager_load_mldsa_seed(uint8_t seed[MLDSA_SEED_SIZE])
{
    int ret = nvs_read(&fs, NVS_ID_MLDSA_SEED, seed, MLDSA_SEED_SIZE);
    return ret == MLDSA_SEED_SIZE ? 0 : (ret < 0 ? ret : -EIO);
}

int nvs_manager_save_mldsa_seed(const uint8_t seed[MLDSA_SEED_SIZE])
{
    int ret = nvs_write(&fs, NVS_ID_MLDSA_SEED, seed, MLDSA_SEED_SIZE);
    return ret < 0 ? ret : 0;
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
    if (ret == -ENOENT)
    {
        /* A previously initialized signing identity must have a counter. */
        uint8_t probe;
        ret = nvs_read(&fs, NVS_ID_MLDSA_SEED, &probe, sizeof(probe));
        *(volatile uint8_t *)&probe = 0;
        if (ret != -ENOENT)
            return ret < 0 ? ret : -EIO;

        *seq = 0;
        return nvs_manager_save_seq_number(*seq);
    }
    if (ret != sizeof(*seq))
        return ret < 0 ? ret : -EIO;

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

    if (current == UINT32_MAX)
        return -EOVERFLOW;
    current++;

    ret = nvs_manager_save_seq_number(current);
    if (ret < 0)
    {
        return ret;
    }

    *new_seq = current;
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
    if (ret == -ENOENT)
        return ret;
    if (ret < 0)
    {
        LOG_ERR("Failed to load server public key");
        return ret;
    }
    if (ret != len)
        return -EIO;

    LOG_INF("Server public key loaded (%d bytes)", len);
    return 0;
}

/* ─── Clear All ──────────────────────────── */
int nvs_manager_clear_all(void)
{
    LOG_WRN("Clearing all NVS data!");

    nvs_delete(&fs, NVS_ID_DEVICE_ID);
    nvs_delete(&fs, NVS_ID_MLDSA_SEED);
    nvs_delete(&fs, NVS_ID_KYBER_PK);
    nvs_delete(&fs, NVS_ID_KYBER_SK);
    nvs_delete(&fs, NVS_ID_SEQ_NUMBER);
    nvs_delete(&fs, NVS_ID_SERVER_PK);

    LOG_INF("NVS cleared");

    return 0;
}
