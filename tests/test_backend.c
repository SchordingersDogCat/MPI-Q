/*
 * MPI-Q waveform, mock-device, and backend unit tests.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_mock_device.h"
#include "mpiq/mpiq_task.h"
#include "mpiq/mpiq_waveform.h"

static int failures = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static void test_waveform_roundtrip(void)
{
    MPIQ_Waveform *w = MPIQ_Waveform_create(3, 4, 2, 16, 1.0e9);
    MPIQ_Waveform *v;
    void *buf = NULL;
    size_t len = 0;
    float value = 0.0f;

    CHECK(w != NULL, "create waveform");
    if (w == NULL) {
        return;
    }
    CHECK(MPIQ_Waveform_set(w, 1, 7, 0.25f) == MPIQ_SUCCESS, "set sample");
    CHECK(MPIQ_Waveform_payload_bytes(w) == 2u * 16u * sizeof(float),
          "payload bytes");
    CHECK(MPIQ_Waveform_serialize(w, &buf, &len) == MPIQ_SUCCESS,
          "serialize waveform");
    v = MPIQ_Waveform_deserialize(buf, len);
    CHECK(v != NULL, "deserialize waveform");
    if (v != NULL) {
        CHECK(MPIQ_Waveform_device_id(v) == 3, "device id");
        CHECK(MPIQ_Waveform_n_qubits(v) == 4, "qubit count");
        CHECK(MPIQ_Waveform_n_channels(v) == 2, "channel count");
        CHECK(MPIQ_Waveform_n_samples(v) == 16, "sample count");
        CHECK(MPIQ_Waveform_get(v, 1, 7, &value) == MPIQ_SUCCESS,
              "get sample");
        CHECK(fabsf(value - 0.25f) < 1e-7f, "sample value");
        MPIQ_Waveform_free(v);
    }
    free(buf);
    MPIQ_Waveform_free(w);
}

static void test_mock_device(void)
{
    MPIQ_MockDeviceConfig cfg;
    MPIQ_Waveform *w;
    MPIQ_Task *task;
    MPIQ_Result *result;
    MPIQ_MockDeviceStats stats;
    uint64_t total = 0;
    uint32_t i;
    int rc;

    MPIQ_MockDevice_config_default(&cfg);
    cfg.latency_us = 1000.0;
    cfg.jitter_us = 0.0;
    cfg.bandwidth_mbps = 0.0;
    cfg.error_rate = 0.0;
    cfg.use_simulator = 1;
    cfg.n_qubits = 4;
    CHECK(MPIQ_MockDevice_configure(&cfg) == MPIQ_SUCCESS,
          "configure mock device");
    MPIQ_MockDevice_reset_stats();

    w = MPIQ_Waveform_create(1, 4, 4, 32, 1.0e9);
    CHECK(w != NULL, "create waveform");
    if (w == NULL) {
        return;
    }
    task = MPIQ_Task_create_waveform(w, 55);
    MPIQ_Waveform_free(w);
    CHECK(task != NULL, "create waveform task");
    if (task == NULL) {
        return;
    }
    result = MPIQ_Result_create(MPIQ_Task_id(task), 4);
    CHECK(result != NULL, "create result");
    if (result == NULL) {
        MPIQ_Task_free(task);
        return;
    }
    rc = MPIQ_MockDevice_execute(task, result);
    CHECK(rc == MPIQ_SUCCESS, "mock device execute");
    CHECK(MPIQ_Result_n_shots(result) == 1024, "synthetic shots");
    for (i = 0; i < MPIQ_Result_n_counts(result); i++) {
        uint64_t bits = 0;
        uint64_t count = 0;
        CHECK(MPIQ_Result_count(result, i, &bits, &count) == MPIQ_SUCCESS,
              "count query");
        total += count;
    }
    CHECK(total == 1024, "synthetic counts sum");
    MPIQ_MockDevice_get_stats(&stats);
    CHECK(stats.tasks == 1, "mock device task count");
    CHECK(stats.payload_bytes > 0, "mock device payload bytes");
    CHECK(stats.total_service_us >= 1000.0, "mock device latency");
    MPIQ_Result_free(result);
    MPIQ_Task_free(task);

    cfg.error_rate = 1.0;
    cfg.latency_us = 0.0;
    CHECK(MPIQ_MockDevice_configure(&cfg) == MPIQ_SUCCESS,
          "configure error injection");
    w = MPIQ_Waveform_create(1, 4, 4, 32, 1.0e9);
    task = MPIQ_Task_create_waveform(w, 56);
    MPIQ_Waveform_free(w);
    result = MPIQ_Result_create(56, 4);
    CHECK(MPIQ_MockDevice_execute(task, result) == MPIQ_ERR_DEVICE,
          "mock device reports injected error");
    CHECK(MPIQ_Result_status(result) == MPIQ_ERR_DEVICE,
          "result carries device error");
    MPIQ_Result_free(result);
    MPIQ_Task_free(task);

    cfg.error_rate = 0.0;
    (void)MPIQ_MockDevice_configure(&cfg);
}

int main(void)
{
    test_waveform_roundtrip();
    test_mock_device();
    if (failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("test_backend: all checks passed\n");
    return 0;
}
