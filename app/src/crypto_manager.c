#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/crc.h>
#include <errno.h>
#include <string.h>

#include "crypto_manager.h"
#include "nvs_manager.h"
#include "measurement_gpio.h"
#include "fpga_bridge.h"
#include "fpga_timing.h"
#include "ntt_accelerator.h"

/* wolfSSL includes */
#include <wolfssl/wolfcrypt/wc_mlkem.h>
#include <wolfssl/wolfcrypt/wc_mldsa.h>
#include <wolfssl/wolfcrypt/random.h>
#include <wolfssl/wolfcrypt/hash.h>
#include <wolfssl/wolfcrypt/hmac.h>
#include <wolfssl/wolfcrypt/chacha20_poly1305.h>

LOG_MODULE_REGISTER(crypto_manager, LOG_LEVEL_INF);

/* ─── State ──────────────────────────────── */
static crypto_status_t crypto_status = CRYPTO_IDLE;

/* ─── wolfSSL Objects ────────────────────── */
static WC_RNG       rng;
static MlKemKey     kyber_key;
static wc_MlDsaKey  dsa_key;

/* ─── Key Buffers ────────────────────────── */
static uint8_t kyber_pk[WC_ML_KEM_768_PUBLIC_KEY_SIZE];
static uint8_t kyber_sk[WC_ML_KEM_768_PRIVATE_KEY_SIZE];
static uint8_t server_pk[WC_ML_KEM_768_PUBLIC_KEY_SIZE];

/* ─── Device State ───────────────────────── */
static uint32_t device_id;
static uint32_t seq_number;
static bool     server_pk_loaded = false;   /* true = paired (server key pinned) */
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
#include "mlkem_public_cache.h"
static K_MUTEX_DEFINE(server_key_lock);
static MlKemKey server_key_cache;
static bool server_key_cache_ready;
#endif

/* ─── Small helpers ──────────────────────── */
static void secure_zero(void *p, size_t n)
{
    volatile uint8_t *v = (volatile uint8_t *)p;

    while (n--)
    {
        *v++ = 0;
    }
}

static bool is_all_zero(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        if (p[i] != 0)
        {
            return false;
        }
    }
    return true;
}

/* Short fingerprint for log lines only (not a security function) */
static uint32_t pk_fp(const uint8_t *pk, size_t len)
{
    return crc32_ieee(pk, len);
}

static void put_le32(uint8_t *o, uint32_t v)
{
    o[0] = v & 0xFF;
    o[1] = (v >> 8) & 0xFF;
    o[2] = (v >> 16) & 0xFF;
    o[3] = (v >> 24) & 0xFF;
}

/* key(32) + nonce(12) from the ML-KEM shared secret.
 * The laptop derives the same values (HKDF-SHA256, salt "PQCW-v1"). */
static int derive_aead(const uint8_t *ss, uint32_t dev, uint32_t seq,
                       uint8_t key[32], uint8_t nonce[12])
{
    static const uint8_t salt[] = { 'P', 'Q', 'C', 'W', '-', 'v', '1' };
    uint8_t info[9 + 8];
    uint8_t okm[44];

    memcpy(info, "pqcw-aead", 9);
    put_le32(info + 9,  dev);
    put_le32(info + 13, seq);

    int ret = wc_HKDF(WC_SHA256, ss, 32, salt, sizeof(salt),
                      info, sizeof(info), okm, sizeof(okm));
    if (ret == 0)
    {
        memcpy(key, okm, 32);
        memcpy(nonce, okm + 32, 12);
    }

    secure_zero(okm, sizeof(okm));
    return ret;
}

/* ─── Private: Generate Kyber Keys ──────── */
static int generate_kyber_keys(void)
{
    int ret;

    LOG_INF("Generating ML-KEM-768 keypair...");

    ret = wc_MlKemKey_Init(&kyber_key,
                           WC_ML_KEM_768,
                           NULL,
                           INVALID_DEVID);
    if (ret != 0)
    {
        LOG_ERR("ML-KEM init failed: %d", ret);
        return ret;
    }

    ret = wc_MlKemKey_MakeKey(&kyber_key, &rng);
    if (ret != 0)
    {
        LOG_ERR("ML-KEM key generation failed: %d", ret);
        return ret;
    }

    ret = wc_MlKemKey_EncodePublicKey(&kyber_key,
                                      kyber_pk,
                                      KYBER768_PUBLIC_KEY_SIZE);
    if (ret != 0)
    {
        LOG_ERR("ML-KEM public key export failed: %d", ret);
        return ret;
    }

    ret = wc_MlKemKey_EncodePrivateKey(&kyber_key,
                                       kyber_sk,
                                       KYBER768_PRIVATE_KEY_SIZE);
    if (ret != 0)
    {
        LOG_ERR("ML-KEM private key export failed: %d", ret);
        return ret;
    }

    nvs_manager_save_kyber_pk(kyber_pk,
                              KYBER768_PUBLIC_KEY_SIZE);
    nvs_manager_save_kyber_sk(kyber_sk,
                              KYBER768_PRIVATE_KEY_SIZE);

    LOG_INF("ML-KEM-768 keypair generated and saved");
    return 0;
}

/* ─── Private: Generate DSA Keys ─────────── */
static int generate_dsa_keys(void)
{
    int ret;

    LOG_INF("Generating ML-DSA-65 keypair...");

    ret = wc_MlDsaKey_Init(&dsa_key, NULL, INVALID_DEVID);
    if (ret != 0)
    {
        LOG_ERR("ML-DSA init failed: %d", ret);
        return ret;
    }

    ret = wc_MlDsaKey_SetParams(&dsa_key, WC_ML_DSA_65);
    if (ret != 0)
    {
        LOG_ERR("ML-DSA set params failed: %d", ret);
        return ret;
    }

    ret = wc_MlDsaKey_MakeKey(&dsa_key, &rng);
    if (ret != 0)
    {
        LOG_ERR("ML-DSA key generation failed: %d", ret);
        return ret;
    }

    LOG_INF("ML-DSA-65 keypair generated");
    return 0;
}

/* ─── Private: Load or Generate Keys ─────── */
static int load_or_generate_keys(void)
{
    int ret;

    ret = nvs_manager_load_kyber_pk(kyber_pk,
                                    KYBER768_PUBLIC_KEY_SIZE);
    if (ret > 0)
    {
        LOG_INF("Loading ML-KEM keys from NVS...");

        nvs_manager_load_kyber_sk(kyber_sk,
                                  KYBER768_PRIVATE_KEY_SIZE);

        ret = wc_MlKemKey_Init(&kyber_key,
                               WC_ML_KEM_768,
                               NULL,
                               INVALID_DEVID);
        if (ret != 0)
        {
            LOG_WRN("Key init failed, regenerating...");
            ret = generate_kyber_keys();
        }
        else
        {
            ret = wc_MlKemKey_DecodePrivateKey(
                      &kyber_key,
                      kyber_sk,
                      KYBER768_PRIVATE_KEY_SIZE);

            if (ret != 0)
            {
                LOG_WRN("Key decode failed, regenerating...");
                ret = generate_kyber_keys();
            }
            else
            {
                LOG_INF("ML-KEM keys loaded from NVS");
            }
        }
    }
    else
    {
        ret = generate_kyber_keys();
    }

    if (ret != 0)
    {
        return ret;
    }

    ret = generate_dsa_keys();

    return ret;
}

/* ─── Private: load the pinned server key ── */
static void load_pinned_server_pk(void)
{
    static uint8_t tmp[KYBER768_PUBLIC_KEY_SIZE];

        int ret = nvs_manager_load_server_pk(tmp, KYBER768_PUBLIC_KEY_SIZE);

    if (ret >= 0 && !is_all_zero(tmp, sizeof(tmp)))     /* was: ret > 0 */
    {
        memcpy(server_pk, tmp, sizeof(tmp));
        server_pk_loaded = true;
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
        ret = wearable_mlkem_import_public(&server_key_cache, tmp, 1);
        if (ret != 0) {
            LOG_ERR("Stored server key could not be prepared (%d)", ret);
        } else {
            server_key_cache_ready = true;
        }
#endif
        LOG_INF("PAIRED: server key loaded from flash (fp 0x%08x)",
                pk_fp(tmp, sizeof(tmp)));
    }
    else
    {
        LOG_INF("NOT PAIRED: the first server key received will be pinned");
    }
}

/* ─── Init ───────────────────────────────── */
int crypto_manager_init(void)
{
    int ret;

    LOG_INF("Initializing Crypto Manager...");

    crypto_status = CRYPTO_IDLE;

    ret = wc_InitRng(&rng);
    if (ret != 0)
    {
        LOG_ERR("RNG init failed: %d", ret);
        return ret;
    }

    nvs_manager_load_device_id(&device_id);
    ret = nvs_manager_load_seq_number(&seq_number);
    if (ret < 0) {
        return ret;
    }

    LOG_INF("Device ID: %u  Seq: %u",
            device_id, seq_number);

    ret = IS_ENABLED(CONFIG_WEARABLE_SKIP_LOCAL_KEM) ?
          generate_dsa_keys() : load_or_generate_keys();
    if (ret != 0)
    {
        LOG_ERR("Key initialization failed: %d", ret);
        crypto_status = CRYPTO_ERROR;
        return ret;
    }

    load_pinned_server_pk();

    crypto_status = CRYPTO_IDLE;
    LOG_INF("Crypto Manager initialized successfully");

    return 0;
}

/* ─── Set Server Public Key (trust on first use) ─── */
static int set_server_pk_locked(const uint8_t *pk, size_t len)
{
    if (!pk || len != KYBER768_PUBLIC_KEY_SIZE || is_all_zero(pk, len))
    {
        LOG_ERR("Invalid server PK size: %d", (int)len);
        return -EINVAL;
    }

    if (server_pk_loaded)
    {
        if (memcmp(server_pk, pk, len) == 0)
        {
            LOG_INF("Server key matches the pinned key (fp 0x%08x)",
                    pk_fp(pk, len));
            return 0;
        }

        LOG_WRN("REJECTED server key (fp 0x%08x): watch is paired to 0x%08x. "
                "Hold Button 1 at boot to re-pair.",
                pk_fp(pk, len), pk_fp(server_pk, len));
        return -EPERM;
    }

#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    int ret = wearable_mlkem_import_public(&server_key_cache, pk, 1);
    if (ret) {
        return ret;
    }
    ret = nvs_manager_save_server_pk(pk, len);
    if (ret) {
        wc_MlKemKey_Free(&server_key_cache);
        return ret;
    }
    server_key_cache_ready = true;
#else
    int ret = nvs_manager_save_server_pk(pk, len);
    if (ret) {
        return ret;
    }
#endif
    memcpy(server_pk, pk, len);
    server_pk_loaded = true;

    LOG_INF("PAIRED: pinned server public key (fp 0x%08x)",
            pk_fp(pk, len));
    return 0;
}

int crypto_manager_set_server_pk(const uint8_t *pk, size_t len)
{
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    k_mutex_lock(&server_key_lock, K_FOREVER);
#endif
    int ret = set_server_pk_locked(pk, len);
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    k_mutex_unlock(&server_key_lock);
#endif
    return ret;
}

bool crypto_manager_has_server_pk(void)
{
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    k_mutex_lock(&server_key_lock, K_FOREVER);
    bool loaded = server_pk_loaded;
    k_mutex_unlock(&server_key_lock);
    return loaded;
#else
    return server_pk_loaded;
#endif
}

bool crypto_manager_is_paired(void)
{
    return crypto_manager_has_server_pk();
}

/* Clear the pairing: an all-zero stored key means "not paired" */
int crypto_manager_unpair(void)
{
    static const uint8_t zeros[KYBER768_PUBLIC_KEY_SIZE];

#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    k_mutex_lock(&server_key_lock, K_FOREVER);
#endif
    int ret = nvs_manager_save_server_pk(zeros, sizeof(zeros));
    if (ret == 0) {
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
        if (server_key_cache_ready) {
            wc_MlKemKey_Free(&server_key_cache);
            server_key_cache_ready = false;
        }
#endif
        secure_zero(server_pk, sizeof(server_pk));
        server_pk_loaded = false;
        LOG_INF("Pairing cleared. The next server key received will be pinned");
    }
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    k_mutex_unlock(&server_key_lock);
#endif

    return ret;
}

/* ─── Get Device Public Key ──────────────── */
void crypto_manager_get_device_public_key(uint8_t *pk_out,
                                          size_t  *len_out)
{
    if (IS_ENABLED(CONFIG_WEARABLE_SKIP_LOCAL_KEM)) {
        *len_out = 0;
        return;
    }
    memcpy(pk_out, kyber_pk, KYBER768_PUBLIC_KEY_SIZE);
    *len_out = KYBER768_PUBLIC_KEY_SIZE;
}

/* ─── Get ML-DSA Public Key (sent to the laptop on connect) ─── */
void crypto_manager_get_mldsa_public_key(uint8_t *pk_out,
                                         size_t  *len_out)
{
    word32 len = (word32)*len_out;

    int ret = wc_MlDsaKey_ExportPubRaw(&dsa_key, pk_out, &len);
    if (ret != 0)
    {
        LOG_ERR("ML-DSA public key export failed: %d", ret);
        *len_out = 0;
        return;
    }

    *len_out = len;
}

/* The mutex covers the key object and its matching pinned bytes. */
/* ─── Encrypt Sensor Data ──────────────────
 * ML-KEM encapsulate -> HKDF-SHA256 -> ChaCha20-Poly1305
 * AAD = header (device_id | seq | timestamp)
 * encrypted_data = 16 B ciphertext | 16 B Poly1305 tag
 */
int crypto_manager_encrypt_sensor_data(
    const sensor_data_t *data,
    crypto_packet_t     *packet)
{
    int ret;
    uint8_t shared_secret[KYBER_SS_SZ];
    uint8_t key[32];
    uint8_t nonce[12];
    uint8_t plain[16];
    crypto_status = CRYPTO_PROCESSING;
#ifdef CONFIG_WEARABLE_KEM_DIAGNOSTICS
    fpga_stats_reset();
    k_thread_runtime_stats_t thread_before, cpu_before;
    k_thread_runtime_stats_t thread_after, cpu_after;
    k_thread_runtime_stats_get(k_current_get(), &thread_before);
    k_thread_runtime_stats_cpu_get(0, &cpu_before);
    fpga_timestamp_t kem_begin = fpga_now();
#endif
    measurement_crypto_set(MEASUREMENT_CRYPTO_KEM, true);
#ifdef CONFIG_WEARABLE_MLKEM_PUBLIC_CACHE
    k_mutex_lock(&server_key_lock, K_FOREVER);
    if (!server_pk_loaded) {
        k_mutex_unlock(&server_key_lock);
        ret = -EACCES;
        goto kem_done;
    }
    crypto_status = CRYPTO_PROCESSING;
    ret = 0;
    if (!server_key_cache_ready) {
        ret = wearable_mlkem_import_public(&server_key_cache, server_pk, 1);
        server_key_cache_ready = ret == 0;
    }
    if (!ret) {
        ret = wc_MlKemKey_Encapsulate(&server_key_cache, packet->ciphertext,
                                     shared_secret, &rng);
    }
    k_mutex_unlock(&server_key_lock);
#else
    MlKemKey server_key;

    if (!server_pk_loaded)
    {
        LOG_ERR("Server public key not set");
        ret = -EACCES;
        goto kem_done;
    }

    crypto_status = CRYPTO_PROCESSING;

    ret = wc_MlKemKey_Init(&server_key,
                           WC_ML_KEM_768,
                           NULL,
                           INVALID_DEVID);
    if (ret != 0)
    {
        LOG_ERR("Server key init failed: %d", ret);
        goto kem_done;
    }

    ret = wc_MlKemKey_DecodePublicKey(&server_key,
                                      server_pk,
                                      KYBER768_PUBLIC_KEY_SIZE);
    if (ret != 0)
    {
        LOG_ERR("Server key decode failed: %d", ret);
        wc_MlKemKey_Free(&server_key);
        goto kem_done;
    }

    ret = wc_MlKemKey_Encapsulate(&server_key,
                                  packet->ciphertext,
                                  shared_secret,
                                  &rng);
    wc_MlKemKey_Free(&server_key);
#endif

kem_done:
    measurement_crypto_set(MEASUREMENT_CRYPTO_KEM, false);
#ifdef CONFIG_WEARABLE_KEM_DIAGNOSTICS
    uint64_t kem_ns = fpga_elapsed_ns(kem_begin);
    k_thread_runtime_stats_get(k_current_get(), &thread_after);
    k_thread_runtime_stats_cpu_get(0, &cpu_after);
    struct fpga_stats stats = fpga_stats_get();
    LOG_INF("KEM ret=%d wall_ns=%llu thread_cycles=%llu cpu_active_cycles=%llu",
            ret, kem_ns, thread_after.total_cycles - thread_before.total_cycles,
            cpu_after.total_cycles - cpu_before.total_cycles);
    LOG_INF("KEM FPGA attempts=%u jobs=%u hits=%u loads=%u errors=%u recoveries=%u",
            stats.full_attempts, stats.completed, stats.resident_hits,
            stats.resident_loads, stats.errors, stats.recoveries);
    LOG_INF("KEM SPI bytes=%llu frames=%u polls=%u frame_ns=%llu upload_ns=%llu ack_ns=%llu",
            stats.bytes, stats.frames, stats.status_frames, stats.spi_ns,
            stats.upload_ns, stats.load_ack_ns);
    LOG_INF("KEM FPGA cmd_ns=%llu first_status_ns=%llu wait_ns=%llu read_ns=%llu decode_ns=%llu cleanup_ns=%llu commit_ns=%llu",
            stats.command_ns, stats.accept_status_ns, stats.wait_ns, stats.readback_ns,
            stats.decode_ns, stats.cleanup_ns, stats.commit_ns);
#endif
    if (ret != 0) {
        LOG_ERR("Encapsulation failed: %d", ret);
        goto error;
    }

    /* Header first: it is authenticated (AAD) and signed */
    measurement_crypto_set(MEASUREMENT_CRYPTO_NVS, true);
    ret = nvs_manager_increment_seq(&seq_number);
    measurement_crypto_set(MEASUREMENT_CRYPTO_NVS, false);
    if (ret < 0) {
        LOG_ERR("Sequence persistence failed: %d", ret);
        goto error;
    }
    packet->device_id      = device_id;
    packet->seq_number     = seq_number;
    packet->timestamp      = k_uptime_get_32();
    packet->ciphertext_len = WC_ML_KEM_768_CIPHER_TEXT_SIZE;

    measurement_crypto_set(MEASUREMENT_CRYPTO_HKDF, true);
    ret = derive_aead(shared_secret, packet->device_id,
                      packet->seq_number, key, nonce);
    measurement_crypto_set(MEASUREMENT_CRYPTO_HKDF, false);
    if (ret != 0)
    {
        LOG_ERR("HKDF failed: %d", ret);
        goto error;
    }

    memset(plain, 0, sizeof(plain));
    plain[0] = (data->heart_rate >> 8) & 0xFF;
    plain[1] = (data->heart_rate)      & 0xFF;
    plain[2] = (data->spo2 >> 8)       & 0xFF;
    plain[3] = (data->spo2)            & 0xFF;
    plain[4] = (data->raw_ir >> 16)    & 0xFF;
    plain[5] = (data->raw_ir >> 8)     & 0xFF;
    plain[6] = (data->raw_ir)          & 0xFF;

    measurement_crypto_set(MEASUREMENT_CRYPTO_AEAD, true);
    ret = wc_ChaCha20Poly1305_Encrypt(key, nonce,
                                      (const uint8_t *)packet, 12,
                                      plain, sizeof(plain),
                                      packet->encrypted_data,        /* 16 B ciphertext */
                                      packet->encrypted_data + 16);  /* 16 B tag */
    measurement_crypto_set(MEASUREMENT_CRYPTO_AEAD, false);
    if (ret != 0)
    {
        LOG_ERR("ChaCha20-Poly1305 failed: %d", ret);
        goto error;
    }

    packet->data_len = 32;
    packet->valid    = true;

    secure_zero(shared_secret, sizeof(shared_secret));
    secure_zero(key, sizeof(key));
    secure_zero(nonce, sizeof(nonce));
    secure_zero(plain, sizeof(plain));

    crypto_status = CRYPTO_COMPLETE;
    LOG_INF("Sensor data encrypted, ChaCha20-Poly1305 (seq=%u)",
            seq_number);

    return 0;

error:
    secure_zero(shared_secret, sizeof(shared_secret));
    secure_zero(key, sizeof(key));
    secure_zero(nonce, sizeof(nonce));
    secure_zero(plain, sizeof(plain));
    crypto_status = CRYPTO_ERROR;
    packet->valid = false;
    return ret;
}

/* ─── Sign Packet ──────────────────────────
 * Signed message = header(12) | KEM ciphertext(1088) | encrypted_data(data_len)
 * FIPS 204 signing with an empty context.
 */
int crypto_manager_sign_packet(crypto_packet_t *packet)
{
    static uint8_t msg[12 + WC_ML_KEM_768_CIPHER_TEXT_SIZE +
                       MAX_SENSOR_PACKET_SIZE];
    word32 sig_len = WC_MLDSA_65_SIG_SIZE;
    size_t n = 0;
    int ret;

    memcpy(msg, packet, 12);
    n += 12;

    memcpy(msg + n, packet->ciphertext,
           WC_ML_KEM_768_CIPHER_TEXT_SIZE);
    n += WC_ML_KEM_768_CIPHER_TEXT_SIZE;

    memcpy(msg + n, packet->encrypted_data, packet->data_len);
    n += packet->data_len;

    measurement_crypto_set(MEASUREMENT_CRYPTO_SIGN, true);
    ret = wc_MlDsaKey_SignCtx(&dsa_key,
                              NULL, 0,
                              packet->signature,
                              &sig_len,
                              msg,
                              (word32)n,
                              &rng);
    measurement_crypto_set(MEASUREMENT_CRYPTO_SIGN, false);
    if (ret != 0)
    {
        LOG_ERR("ML-DSA signing failed: %d", ret);
        return ret;
    }

    packet->signature_len = (uint16_t)sig_len;

    LOG_INF("Packet signed with ML-DSA-65 (%u B message)", (unsigned)n);
    return 0;
}

/* ─── Get Status ─────────────────────────── */
crypto_status_t crypto_manager_get_status(void)
{
    return crypto_status;
}
