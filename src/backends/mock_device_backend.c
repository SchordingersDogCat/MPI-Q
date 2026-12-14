/*
 * MPI-Q protocol-level mock device backend.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "../mpiq_internal.h"

#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "third_party/cJSON.h"

static pthread_mutex_t g_mock_mutex = PTHREAD_MUTEX_INITIALIZER;
static MPIQ_MockDeviceConfig g_mock_config = {
    100.0, 0.0, 0.0, 0.0, 0, 1, 8
};
static MPIQ_MockDeviceStats g_mock_stats;
static uint64_t g_mock_counter = 0;

void MPIQ_MockDevice_config_default(MPIQ_MockDeviceConfig *config)
{
    if (config == NULL) {
        return;
    }
    config->latency_us = 100.0;
    config->jitter_us = 0.0;
    config->bandwidth_mbps = 0.0;
    config->error_rate = 0.0;
    config->seed = 0;
    config->use_simulator = 1;
    config->n_qubits = 8;
}

static int mock_config_valid(const MPIQ_MockDeviceConfig *c)
{
    if (c == NULL) {
        return 0;
    }
    if (!isfinite(c->latency_us) || c->latency_us < 0.0) {
        return 0;
    }
    if (!isfinite(c->jitter_us) || c->jitter_us < 0.0) {
        return 0;
    }
    if (!isfinite(c->bandwidth_mbps) || c->bandwidth_mbps < 0.0) {
        return 0;
    }
    if (!isfinite(c->error_rate) || c->error_rate < 0.0 ||
        c->error_rate > 1.0) {
        return 0;
    }
    if (c->n_qubits == 0 || c->n_qubits > 64) {
        return 0;
    }
    return 1;
}

int MPIQ_MockDevice_configure(const MPIQ_MockDeviceConfig *config)
{
    if (!mock_config_valid(config)) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "invalid mock-device configuration");
    }
    pthread_mutex_lock(&g_mock_mutex);
    g_mock_config = *config;
    pthread_mutex_unlock(&g_mock_mutex);
    return MPIQ_SUCCESS;
}

void MPIQ_MockDevice_get_config(MPIQ_MockDeviceConfig *config)
{
    if (config == NULL) {
        return;
    }
    pthread_mutex_lock(&g_mock_mutex);
    *config = g_mock_config;
    pthread_mutex_unlock(&g_mock_mutex);
}

void MPIQ_MockDevice_reset_stats(void)
{
    pthread_mutex_lock(&g_mock_mutex);
    memset(&g_mock_stats, 0, sizeof(g_mock_stats));
    pthread_mutex_unlock(&g_mock_mutex);
}

void MPIQ_MockDevice_get_stats(MPIQ_MockDeviceStats *stats)
{
    if (stats == NULL) {
        return;
    }
    pthread_mutex_lock(&g_mock_mutex);
    *stats = g_mock_stats;
    pthread_mutex_unlock(&g_mock_mutex);
}

static uint64_t mock_splitmix64(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static double mock_unit(uint64_t *state)
{
    uint64_t v = mock_splitmix64(state);
    return (double)(v >> 11) * (1.0 / 9007199254740992.0);
}

static int payload_bytes_for_task(const MPIQ_Task *task, size_t *bytes)
{
    void *buf = NULL;
    size_t len = 0;
    int rc;

    rc = MPIQ_Task_serialize(task, &buf, &len);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    free(buf);
    *bytes = len;
    return MPIQ_SUCCESS;
}

int MPIQ_MockDevice_execute(const MPIQ_Task *task, MPIQ_Result *result)
{
    MPIQ_MockDeviceConfig cfg;
    uint64_t rng;
    uint64_t counter;
    size_t bytes = 0;
    double service_us;
    double jitter = 0.0;
    int rc;
    uint32_t n_qubits;
    uint64_t shots;
    int simulated_error = 0;

    if (task == NULL || result == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "task or result is NULL");
    }
    pthread_mutex_lock(&g_mock_mutex);
    cfg = g_mock_config;
    counter = ++g_mock_counter;
    pthread_mutex_unlock(&g_mock_mutex);

    rc = payload_bytes_for_task(task, &bytes);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    service_us = cfg.latency_us;
    if (cfg.bandwidth_mbps > 0.0) {
        service_us += (double)bytes * 8.0 / cfg.bandwidth_mbps;
    }
    if (cfg.jitter_us > 0.0) {
        rng = (cfg.seed == 0 ? 0x123456789ABCDEF0ULL : cfg.seed) ^
              MPIQ_Task_id(task) ^ counter;
        jitter = (mock_unit(&rng) * 2.0 - 1.0) * cfg.jitter_us;
        if (service_us + jitter < 0.0) {
            jitter = -service_us;
        }
    }
    service_us += jitter;
    if (service_us > 0.0) {
        mpiq_sleep_us((uint64_t)service_us);
    }

    rng = (cfg.seed == 0 ? 0x9E3779B97F4A7C15ULL : cfg.seed) ^
          MPIQ_Task_id(task) ^ (counter * 0xD1B54A32D192ED03ULL);
    if (cfg.error_rate > 0.0 && mock_unit(&rng) < cfg.error_rate) {
        simulated_error = 1;
    }

    n_qubits = MPIQ_Result_n_qubits(result);
    if (MPIQ_Task_kind(task) == MPIQ_TASK_CIRCUIT) {
        const MPIQ_Circuit *c = MPIQ_Task_circuit(task);
        if (c == NULL || n_qubits != MPIQ_Circuit_n_qubits(c)) {
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "result width does not match circuit");
        }
        shots = MPIQ_Circuit_shots(c);
        if (!simulated_error && cfg.use_simulator) {
            rc = MPIQ_Sim_execute(c, result);
            if (rc != MPIQ_SUCCESS) {
                return rc;
            }
        } else {
            shots = shots == 0 ? 1024 : shots;
        }
    } else if (MPIQ_Task_kind(task) == MPIQ_TASK_WAVEFORM) {
        const MPIQ_Waveform *w = MPIQ_Task_waveform(task);
        if (w == NULL || n_qubits != MPIQ_Waveform_n_qubits(w)) {
            /* The result width may have been chosen from the config; accept
             * it if it is consistent with the configured synthetic width. */
            if (n_qubits != cfg.n_qubits) {
                return mpiq_set_error(MPIQ_ERR_INVALID,
                                      "result width does not match waveform");
            }
        }
        shots = 1024;
    } else {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid task kind");
    }

    if (simulated_error) {
        (void)MPIQ_Result_set_status(result, MPIQ_ERR_DEVICE);
    } else if (MPIQ_Task_kind(task) == MPIQ_TASK_WAVEFORM ||
               (MPIQ_Task_kind(task) == MPIQ_TASK_CIRCUIT &&
                !cfg.use_simulator)) {
        uint64_t half = shots / 2;
        uint64_t mask = n_qubits >= 64 ? UINT64_MAX
                                       : (((uint64_t)1 << n_qubits) - 1);
        (void)MPIQ_Result_set_status(result, MPIQ_SUCCESS);
        (void)MPIQ_Result_add_count(result, 0, half);
        if (shots - half > 0) {
            (void)MPIQ_Result_add_count(result, mask, shots - half);
        }
        MPIQ_Result_set_n_shots(result, shots);
    }

    pthread_mutex_lock(&g_mock_mutex);
    g_mock_stats.tasks++;
    g_mock_stats.payload_bytes += (uint64_t)bytes;
    g_mock_stats.total_service_us += service_us;
    if (service_us > g_mock_stats.max_service_us) {
        g_mock_stats.max_service_us = service_us;
    }
    if (simulated_error) {
        g_mock_stats.errors++;
    }
    pthread_mutex_unlock(&g_mock_mutex);

    if (simulated_error) {
        return mpiq_set_error(MPIQ_ERR_DEVICE,
                              "mock device injected an error");
    }
    return MPIQ_SUCCESS;
}

/* ------------------------------------------------------------------------- */
/* Backend registration                                                      */
/* ------------------------------------------------------------------------- */

static int mock_init(const char *config_json)
{
    cJSON *root;
    cJSON *j;
    MPIQ_MockDeviceConfig cfg;

    MPIQ_MockDevice_config_default(&cfg);
    if (config_json == NULL || config_json[0] == '\0') {
        return MPIQ_MockDevice_configure(&cfg);
    }
    root = cJSON_Parse(config_json);
    if (root == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "mock_device configuration is not valid JSON");
    }
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "mock_device configuration must be an object");
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "latency_us");
    if (j != NULL) {
        if (!cJSON_IsNumber(j)) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.latency_us must be a number");
        }
        cfg.latency_us = cJSON_GetNumberValue(j);
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "jitter_us");
    if (j != NULL) {
        if (!cJSON_IsNumber(j)) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.jitter_us must be a number");
        }
        cfg.jitter_us = cJSON_GetNumberValue(j);
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "bandwidth_mbps");
    if (j != NULL) {
        if (!cJSON_IsNumber(j)) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.bandwidth_mbps must be a "
                                  "number");
        }
        cfg.bandwidth_mbps = cJSON_GetNumberValue(j);
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "error_rate");
    if (j != NULL) {
        if (!cJSON_IsNumber(j)) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.error_rate must be a number");
        }
        cfg.error_rate = cJSON_GetNumberValue(j);
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "seed");
    if (j != NULL) {
        if (!cJSON_IsNumber(j) || cJSON_GetNumberValue(j) < 0) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.seed must be non-negative");
        }
        cfg.seed = (uint32_t)cJSON_GetNumberValue(j);
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "use_simulator");
    if (j != NULL) {
        if (!cJSON_IsBool(j)) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.use_simulator must be a bool");
        }
        cfg.use_simulator = cJSON_IsTrue(j) ? 1 : 0;
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "n_qubits");
    if (j != NULL) {
        if (!cJSON_IsNumber(j) || j->valueint < 1 || j->valueint > 64) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "mock_device.n_qubits must be in 1..64");
        }
        cfg.n_qubits = (uint32_t)j->valueint;
    }
    cJSON_Delete(root);
    return MPIQ_MockDevice_configure(&cfg);
}

static int mock_capabilities(MPIQ_Capabilities *caps)
{
    MPIQ_MockDeviceConfig cfg;
    if (caps == NULL) {
        return MPIQ_ERR_INVALID;
    }
    MPIQ_MockDevice_get_config(&cfg);
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->name, sizeof(caps->name), "%s", "mock_device");
    (void)snprintf(caps->version, sizeof(caps->version), "%s",
                   MPIQ_VERSION_STRING);
    caps->max_qubits = 64;
    caps->max_shots = UINT32_MAX;
    caps->capabilities = MPIQ_CAP_WAVEFORM | MPIQ_CAP_COUNTS |
                         MPIQ_CAP_CIRCUIT;
    if (cfg.use_simulator) {
        caps->capabilities |= MPIQ_CAP_EXPECTATION;
    }
    return MPIQ_SUCCESS;
}

static int mock_execute_backend(const MPIQ_Task *task, MPIQ_Result *result)
{
    return MPIQ_MockDevice_execute(task, result);
}

static int mock_calibrate(const char *calibration_json)
{
    (void)calibration_json;
    return MPIQ_SUCCESS;
}

static int mock_finalize(void)
{
    return MPIQ_SUCCESS;
}

const MPIQ_BackendOps mpiq_mock_device_backend_ops = {
    .name = "mock_device",
    .init = mock_init,
    .capabilities = mock_capabilities,
    .execute = mock_execute_backend,
    .compile = NULL,
    .calibrate = mock_calibrate,
    .finalize = mock_finalize
};
