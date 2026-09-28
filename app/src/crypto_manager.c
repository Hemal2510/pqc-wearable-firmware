#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "crypto_manager.h"
#include "nvs_manager.h"
#include "ntt_accelerator.h"

/* wolfSSL includes */
#include <wolfssl/wolfcrypt/wc_mlkem.h>
#include <wolfssl/wolfcrypt/wc_mldsa.h>
#include <wolfssl/wolfcrypt/random.h>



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
static bool     server_pk_loaded = false;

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

    /* Pass size as value not pointer */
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

    /* Save to NVS using constants directly */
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
    nvs_manager_load_seq_number(&seq_number);

    LOG_INF("Device ID: %u  Seq: %u",
            device_id, seq_number);

    ret = load_or_generate_keys();
    if (ret != 0)
    {
        LOG_ERR("Key initialization failed: %d", ret);
        crypto_status = CRYPTO_ERROR;
        return ret;
    }

    crypto_status = CRYPTO_IDLE;
    LOG_INF("Crypto Manager initialized successfully");

    return 0;
}

/* ─── Set Server Public Key ──────────────── */
int crypto_manager_set_server_pk(const uint8_t *pk,
                                  size_t         len)
{
    if (len != KYBER768_PUBLIC_KEY_SIZE)
    {
        LOG_ERR("Invalid server PK size: %d", len);
        return -EINVAL;
    }

    memcpy(server_pk, pk, len);
    server_pk_loaded = true;

    nvs_manager_save_server_pk(pk, len);

    LOG_INF("Server public key set");
    return 0;
}

/* ─── Get Device Public Key ──────────────── */
void crypto_manager_get_device_public_key(uint8_t *pk_out,
                                           size_t  *len_out)
{
    memcpy(pk_out, kyber_pk, KYBER768_PUBLIC_KEY_SIZE);
    *len_out = KYBER768_PUBLIC_KEY_SIZE;
}

/* ─── Encrypt Sensor Data ────────────────── */
int crypto_manager_encrypt_sensor_data(
    const sensor_data_t *data,
    crypto_packet_t     *packet)
{
    int ret;
    uint8_t shared_secret[KYBER_SS_SZ];

    if (!server_pk_loaded)
    {
        LOG_ERR("Server public key not set");
        return -EACCES;
    }

    crypto_status = CRYPTO_PROCESSING;

    MlKemKey server_key;
    ret = wc_MlKemKey_Init(&server_key,
                           WC_ML_KEM_768,
                           NULL,
                           INVALID_DEVID);
    if (ret != 0)
    {
        LOG_ERR("Server key init failed: %d", ret);
        goto error;
    }

    ret = wc_MlKemKey_DecodePublicKey(&server_key,
                                      server_pk,
                                      KYBER768_PUBLIC_KEY_SIZE);
    if (ret != 0)
    {
        LOG_ERR("Server key decode failed: %d", ret);
        wc_MlKemKey_Free(&server_key);
        goto error;
    }

    ret = wc_MlKemKey_Encapsulate(&server_key,
                                   packet->ciphertext,
                                   shared_secret,
                                   &rng);
    wc_MlKemKey_Free(&server_key);

    if (ret != 0)
    {
        LOG_ERR("Encapsulation failed: %d", ret);
        goto error;
    }

    uint8_t plain[16];
    memset(plain, 0, sizeof(plain));

    plain[0] = (data->heart_rate >> 8) & 0xFF;
    plain[1] = (data->heart_rate)      & 0xFF;
    plain[2] = (data->spo2 >> 8)       & 0xFF;
    plain[3] = (data->spo2)            & 0xFF;
    plain[4] = (data->raw_ir >> 16)    & 0xFF;
    plain[5] = (data->raw_ir >> 8)     & 0xFF;
    plain[6] = (data->raw_ir)          & 0xFF;

    for (int i = 0; i < 16; i++)
    {
        packet->encrypted_data[i] = plain[i] ^
                                    shared_secret[i];
    }

    packet->device_id      = device_id;
    packet->data_len       = 16;
    packet->ciphertext_len = WC_ML_KEM_768_CIPHER_TEXT_SIZE;
    packet->valid          = true;

    nvs_manager_increment_seq(&seq_number);
    packet->seq_number = seq_number;
    packet->timestamp  = (uint32_t)k_uptime_get_32();

    crypto_status = CRYPTO_COMPLETE;
    LOG_INF("Sensor data encrypted (seq=%u)", seq_number);

    return 0;

error:
    crypto_status = CRYPTO_ERROR;
    packet->valid = false;
    return ret;
}

/* ─── Sign Packet ────────────────────────── */
int crypto_manager_sign_packet(crypto_packet_t *packet)
{
    int ret;
    word32 sig_len = WC_MLDSA_65_SIG_SIZE;

    uint8_t to_sign[28];
    memset(to_sign, 0, sizeof(to_sign));

    memcpy(to_sign, packet->encrypted_data, 16);

    to_sign[16] = (packet->seq_number >> 24) & 0xFF;
    to_sign[17] = (packet->seq_number >> 16) & 0xFF;
    to_sign[18] = (packet->seq_number >> 8)  & 0xFF;
    to_sign[19] = (packet->seq_number)       & 0xFF;
    to_sign[20] = (packet->timestamp >> 24)  & 0xFF;
    to_sign[21] = (packet->timestamp >> 16)  & 0xFF;
    to_sign[22] = (packet->timestamp >> 8)   & 0xFF;
    to_sign[23] = (packet->timestamp)        & 0xFF;
    to_sign[24] = (packet->device_id >> 24)  & 0xFF;
    to_sign[25] = (packet->device_id >> 16)  & 0xFF;
    to_sign[26] = (packet->device_id >> 8)   & 0xFF;
    to_sign[27] = (packet->device_id)        & 0xFF;

    ret = wc_MlDsaKey_Sign(&dsa_key,
                            packet->signature,
                            &sig_len,
                            to_sign,
                            sizeof(to_sign),
                            &rng);
    if (ret != 0)
    {
        LOG_ERR("ML-DSA signing failed: %d", ret);
        return ret;
    }

    packet->signature_len = (uint16_t)sig_len;

    LOG_INF("Packet signed with ML-DSA-65");
    return 0;
}

/* ─── Get Status ─────────────────────────── */
crypto_status_t crypto_manager_get_status(void)
{
    return crypto_status;
}