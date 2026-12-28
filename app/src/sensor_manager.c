#include "measurement_gpio.h"
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <stdbool.h>
#include <string.h>

#include "sensor_manager.h"
#include "max30102.h"

LOG_MODULE_REGISTER(sensor_manager, LOG_LEVEL_INF);

/* ─── Tunables ───────────────────────────── */
#define FINGER_ON_IR       30000 /* IR must reach this to count as "finger on"   */
#define FINGER_OFF_IR      20000 /* below this ...                               */
#define FINGER_LOST_SAMPLES (MAX30102_SAMPLE_HZ * 3 / 10) /* ... for this many samples (~0.3 s) = removed */
#define SETTLE_SAMPLES   MAX30102_SAMPLE_HZ /* ~1 s ignored after the finger lands        */
#define WIN              (MAX30102_SAMPLE_HZ * 5) /* analysis window: ~5 s at ~100 Hz           */
#define MIN_BPM          40
#define MAX_BPM          180
#define ACF_MIN_QUALITY  0.40f   /* weaker periodicity than this = rejected    */
#define DETREND_SEC      1.5f    /* moving-average length for baseline removal */
#define LAG_CAP          (MAX30102_SAMPLE_HZ * 2)

/* ─── State ──────────────────────────────── */
static uint32_t ir_buf[WIN];
static uint32_t red_buf[WIN];
static uint16_t head;            /* next write position (= oldest when full)   */
static uint16_t filled;
static uint16_t settle_left;
static uint8_t  low_cnt;
static uint8_t search_count;
static bool search_mode;
static bool profile_retry;
static uint32_t since_analysis;

static float x_ir[WIN];
static float x_red[WIN];
static float prefix[WIN + 1];
static float acf[LAG_CAP];

static float    fs_est = MAX30102_SAMPLE_HZ; /* measured sample rate (the chip's clock is not exactly 100 Hz) */
static uint32_t fs_cnt;
static int64_t  fs_t0;
static bool     fs_skip;

static uint32_t last_red, last_ir;
static bool     finger;
static bool     result_valid;
static float    hr_f, spo2_f;

static int dbg_quality_x100, dbg_r_x100, dbg_pi_x100;

/* ─── Helpers ────────────────────────────── */
static float fsqrt(float v)
{
    if (v <= 0.0f)
    {
        return 0.0f;
    }

    float g = (v > 1.0f) ? v * 0.5f : 1.0f;

    for (int i = 0; i < 20; i++)
    {
        g = 0.5f * (g + v / g);
    }

    return g;
}

static void reset_window(void)
{
    head           = 0;
    filled         = 0;
    since_analysis = 0;
    settle_left    = SETTLE_SAMPLES;
    result_valid   = false;
    hr_f           = 0.0f;
    spo2_f         = 0.0f;
    dbg_quality_x100 = 0;
    dbg_r_x100       = 0;
    dbg_pi_x100      = 0;
}

/*
 * Copy the window in time order, remove its mean, then subtract a ~1.5 s
 * moving average (removes slow drift from finger pressure / movement).
 * Returns the DC (mean) level of the raw window.
 */
static float detrend(const uint32_t *buf, float *out)
{
    uint32_t isum = 0;

    for (int k = 0; k < WIN; k++)
    {
        isum += buf[(head + k) % WIN];
    }

    float mean = (float)isum / WIN;

    prefix[0] = 0.0f;
    for (int k = 0; k < WIN; k++)
    {
        out[k]        = (float)buf[(head + k) % WIN] - mean;
        prefix[k + 1] = prefix[k] + out[k];
    }

    int half = (int)(DETREND_SEC * fs_est * 0.5f);

    for (int k = 0; k < WIN; k++)
    {
        int lo = k - half;
        int hi = k + half + 1;

        if (lo < 0)   lo = 0;
        if (hi > WIN) hi = WIN;

        out[k] -= (prefix[hi] - prefix[lo]) / (float)(hi - lo);
    }

    return mean;
}

/* ─── One analysis pass over the last ~5 s ── */
static void analyze(void)
{
    float mean_ir  = detrend(ir_buf,  x_ir);
    float mean_red = detrend(red_buf, x_red);

    float e_ir = 0.0f, e_red = 0.0f;

    for (int k = 0; k < WIN; k++)
    {
        e_ir  += x_ir[k]  * x_ir[k];
        e_red += x_red[k] * x_red[k];
    }

    float ac_ir  = fsqrt(e_ir  / WIN);
    float ac_red = fsqrt(e_red / WIN);

    dbg_pi_x100 = (mean_ir > 0.0f) ? (int)(10000.0f * ac_ir / mean_ir) : 0;

    if (e_ir < 1.0f || mean_red <= 0.0f || ac_ir <= 0.0f)
    {
        result_valid = false;
        return;
    }

    /* ── Heart rate: autocorrelation of the IR pulse ── */
    int lmin = (int)(fs_est * 60.0f / MAX_BPM);
    int lmax = (int)(fs_est * 60.0f / MIN_BPM) + 1;

    if (lmin < 2)            lmin = 2;
    if (lmax > LAG_CAP - 2)  lmax = LAG_CAP - 2;

    float norm = e_ir / WIN;

    for (int L = lmin - 1; L <= lmax + 1; L++)
    {
        float s = 0.0f;

        for (int i = 0; i + L < WIN; i++)
        {
            s += x_ir[i] * x_ir[i + L];
        }

        acf[L] = (s / (float)(WIN - L)) / norm;
    }

    float best = -1.0f;

    for (int L = lmin; L <= lmax; L++)
    {
        if (acf[L] > best)
        {
            best = acf[L];
        }
    }

    dbg_quality_x100 = (best > 0.0f) ? (int)(best * 100.0f) : 0;

    if (best < ACF_MIN_QUALITY)
    {
        result_valid = false;
        return;
    }

    /* Take the first (shortest-lag) strong peak so we report the heart beat,
     * not a multiple of it. */
    int pick = -1;

    for (int L = lmin; L <= lmax; L++)
    {
        if (acf[L] >= acf[L - 1] && acf[L] >= acf[L + 1] &&
            acf[L] >= 0.85f * best)
        {
            pick = L;
            break;
        }
    }

    if (pick < 0)
    {
        result_valid = false;
        return;
    }

    float lag   = (float)pick;
    float denom = acf[pick - 1] - 2.0f * acf[pick] + acf[pick + 1];

    if (denom < -1e-6f)
    {
        lag += 0.5f * (acf[pick - 1] - acf[pick + 1]) / denom;
    }

    float bpm = 60.0f * fs_est / lag;

    /* ── SpO2: ratio of ratios, Maxim reference-design quadratic ── */
    float r = (ac_red / mean_red) / (ac_ir / mean_ir);

    dbg_r_x100 = (int)(r * 100.0f);

    if (r < 0.2f || r > 2.0f)
    {
        result_valid = false;
        return;
    }

    float spo2 = -45.060f * r * r + 30.354f * r + 94.845f;

    if (spo2 > 100.0f) spo2 = 100.0f;
    if (spo2 < 70.0f)  spo2 = 70.0f;

    /* Light smoothing so the numbers do not jump around */
    if (result_valid)
    {
        float d = bpm - hr_f;

        if (d < 0.0f) d = -d;
        hr_f   = (d < 20.0f) ? 0.5f * hr_f + 0.5f * bpm : bpm;
        spo2_f = 0.7f * spo2_f + 0.3f * spo2;
    }
    else
    {
        hr_f   = bpm;
        spo2_f = spo2;
    }

    result_valid = true;
}

/* ─── Per-sample intake ──────────────────── */
static void process_sample(uint32_t red, uint32_t ir)
{
    last_red = red;
    last_ir  = ir;

    if (!finger)
    {
        /* Waiting for a finger: need a clear signal to start */
        if (ir >= FINGER_ON_IR)
        {
            finger  = true;
            low_cnt = 0;
            reset_window();
        }

        return;
    }

    /* Finger is on: only a sustained drop counts as "removed", so a wobble
     * no longer throws away the whole window. The quality check rejects the
     * bad windows instead. */
    if (ir < FINGER_OFF_IR)
    {
        if (++low_cnt >= FINGER_LOST_SAMPLES)
        {
            finger  = false;
            low_cnt = 0;
            reset_window();
            return;
        }
    }
    else
    {
        low_cnt = 0;
    }

    if (settle_left > 0)
    {
        settle_left--;
        return;
    }

    ir_buf[head]  = ir;
    red_buf[head] = red;
    head = (head + 1) % WIN;

    if (filled < WIN)
    {
        filled++;
    }

    since_analysis++;
}

/* ─── Init ───────────────────────────────── */
int sensor_manager_init(void)
{
    int ret;

    LOG_INF("Initializing Sensor Manager...");

    ret = max30102_init();
    if (ret < 0)
    {
        LOG_ERR("MAX30102 init failed (%d)", ret);
        return ret;
    }

    low_cnt = 0;
    finger  = false;      /* start in "no finger" state */
    reset_window();

    fs_est  = MAX30102_SAMPLE_HZ;
    fs_cnt  = 0;
    fs_skip = false;
    fs_t0   = k_uptime_get();

    if (IS_ENABLED(CONFIG_WEARABLE_CONTACT_SEARCH)) {
        ret = max30102_set_search(true);
        if (ret < 0) return ret;
        search_mode = true;
    }

    LOG_INF("Sensor Manager Initialized");

    return 0;
}

/* ─── Signal Validity Check ──────────────── */
int sensor_manager_set_active(bool active)
{
    int ret = max30102_set_active(active);
    finger = false;
    low_cnt = 0;
    reset_window();
    fs_cnt = 0;
    fs_skip = false;
    fs_t0 = k_uptime_get();
    return ret;
}

bool sensor_manager_searching(void)
{
    return IS_ENABLED(CONFIG_WEARABLE_CONTACT_SEARCH) && (search_mode || profile_retry);
}

bool sensor_manager_data_valid(uint32_t ir)
{
    return (ir > FINGER_ON_IR);
}

/* ─── Read: drain FIFO, update, return latest result ─── */
sensor_data_t sensor_manager_read(void)
{
    sensor_data_t data = {0};
    uint32_t red = 0, ir = 0;
    uint32_t n = 0;

    if (IS_ENABLED(CONFIG_WEARABLE_CONTACT_SEARCH) && profile_retry) {
        profile_retry = max30102_set_search(search_mode) < 0;
        return data;
    }

    if (IS_ENABLED(CONFIG_WEARABLE_SENSOR_BURST)) {
        struct max30102_sample samples[MAX30102_FIFO_DEPTH - 1];

        if (IS_ENABLED(CONFIG_WEARABLE_SENSOR_IRQ)) {
            max30102_clear_interrupt();
        }
#ifdef CONFIG_WEARABLE_MEASUREMENT_SENSOR_DETAIL
        measurement_gpio_set(MEASUREMENT_SENSOR_BUS, true);
#endif
        int count = max30102_read_batch(samples);
#ifdef CONFIG_WEARABLE_MEASUREMENT_SENSOR_DETAIL
        measurement_gpio_set(MEASUREMENT_SENSOR_BUS, false);
#endif
        if (count < 0) {
            reset_window();
            search_count = 0;
            fs_skip = true;
            return data;
        }
        if (count == 0) {
            return data;
        }
        for (int i = 0; i < count; ++i) {
            if (IS_ENABLED(CONFIG_WEARABLE_CONTACT_SEARCH) && search_mode) {
                if (samples[i].ir >= CONFIG_WEARABLE_SEARCH_IR_THRESHOLD) {
                    search_count++;
                } else {
                    search_count = 0;
                }
                if (search_count < 3) continue;
                search_mode = false;
            } else {
                process_sample(samples[i].red, samples[i].ir);
                if (!IS_ENABLED(CONFIG_WEARABLE_CONTACT_SEARCH) || finger) continue;
                search_mode = true;
            }
            /* Remaining frames belong to the old optical profile. */
            profile_retry = max30102_set_search(search_mode) < 0;
            finger = !search_mode && !profile_retry;
#ifdef CONFIG_WEARABLE_MEASUREMENT_CONTACT_DETAIL
            measurement_gpio_set(MEASUREMENT_SENSOR_ESTIMATE, finger);
#endif
            if (profile_retry) search_mode = true;
            search_count = 0;
            low_cnt = 0;
            reset_window();
            fs_cnt = 0;
            fs_skip = false;
            fs_est = MAX30102_SAMPLE_HZ;
            fs_t0 = k_uptime_get();
            return data;
        }
        if (IS_ENABLED(CONFIG_WEARABLE_CONTACT_SEARCH) && search_mode) return data;
        n = count;
    } else {
        while (n < 64 && max30102_read_fifo(&red, &ir) == 0) {
            process_sample(red, ir);
            n++;
        }
    }

    /* Measure the real sample rate (skip windows where the FIFO may have overflowed) */
    if (!IS_ENABLED(CONFIG_WEARABLE_SENSOR_BURST) && n > 20)
    {
        fs_skip = true;
    }

    fs_cnt += n;

    int64_t now = k_uptime_get();

    if (now - fs_t0 >= 2000)
    {
        if (!fs_skip && fs_cnt > 0)
        {
            float inst = (float)fs_cnt * 1000.0f / (float)(now - fs_t0);

            if (inst > 0.8f * MAX30102_SAMPLE_HZ && inst < 1.2f * MAX30102_SAMPLE_HZ)
            {
                fs_est = 0.5f * fs_est + 0.5f * inst;
            }
        }

        fs_cnt  = 0;
        fs_skip = false;
        fs_t0   = now;
    }

    if (filled == WIN && since_analysis >= (uint32_t)(fs_est * CONFIG_WEARABLE_ANALYSIS_MS / 1000.0f))
    {
        since_analysis = 0;
#if defined(CONFIG_WEARABLE_MEASUREMENT_SENSOR_DETAIL) && !defined(CONFIG_WEARABLE_MEASUREMENT_CONTACT_DETAIL)
        measurement_gpio_set(MEASUREMENT_SENSOR_ESTIMATE, true);
#endif
        analyze();
#if defined(CONFIG_WEARABLE_MEASUREMENT_SENSOR_DETAIL) && !defined(CONFIG_WEARABLE_MEASUREMENT_CONTACT_DETAIL)
        measurement_gpio_set(MEASUREMENT_SENSOR_ESTIMATE, false);
#endif
    }

    data.raw_red = last_red;
    data.raw_ir  = last_ir;
    data.valid   = finger && result_valid;

    if (data.valid)
    {
        data.heart_rate = (int)(hr_f + 0.5f);
        data.spo2       = (int)(spo2_f + 0.5f);
    }

    return data;
}

/* ─── Debug numbers for bring-up ─────────── */
void sensor_manager_get_debug(sensor_debug_t *out)
{
    out->finger       = finger;
    out->warmup_pct   = (settle_left > 0) ? 0 : (uint8_t)((filled * 100) / WIN);
    out->quality_x100 = dbg_quality_x100;
    out->r_x100       = dbg_r_x100;
    out->pi_x100      = dbg_pi_x100;
    out->fs_x10       = (int)(fs_est * 10.0f);
}