/*
 * MPI-Q mock-device waveform demo.
 *
 * The controller builds a device-native waveform task and sends it to a
 * quantum worker whose backend is the protocol-level mock device.  The
 * worker executes it, returns synthetic measurement counts, and reports the
 * mock device's payload/service statistics.  This exercises the device path
 * without physical hardware.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_mock_device.h"
#include "mpiq/mpiq_task.h"
#include "mpiq/mpiq_waveform.h"

#define TAG_WAVE_TASK 31
#define TAG_WAVE_RESULT 32
#define MAX_BYTES (8u * 1024u * 1024u)

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static int run_controller(MPIQ_Comm *world)
{
    MPIQ_Waveform *w;
    MPIQ_Task *task;
    void *task_buf = NULL;
    size_t task_len = 0;
    char *result_buf = (char *)malloc(MAX_BYTES);
    MPIQ_Status status;
    double start;
    double elapsed;
    int rc;

    w = MPIQ_Waveform_create(1, 8, 8, 1024, 1.0e9);
    if (w == NULL) {
        fprintf(stderr, "cannot create waveform\n");
        free(result_buf);
        return 1;
    }
    for (uint32_t ch = 0; ch < MPIQ_Waveform_n_channels(w); ch++) {
        for (uint32_t s = 0; s < MPIQ_Waveform_n_samples(w); s++) {
            double t = (double)s / MPIQ_Waveform_sample_rate(w);
            (void)MPIQ_Waveform_set(w, ch, s,
                                    (float)(0.1 * sin(2.0 * M_PI *
                                                      (5.0e6 + 1.0e6 * ch) * t)));
        }
    }
    task = MPIQ_Task_create_waveform(w, 2001);
    MPIQ_Waveform_free(w);
    if (task == NULL) {
        fprintf(stderr, "cannot create waveform task\n");
        free(result_buf);
        return 1;
    }
    rc = MPIQ_Task_serialize(task, &task_buf, &task_len);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot serialize task: %s\n", MPIQ_Error_string(rc));
        free(result_buf);
        return 1;
    }
    printf("controller: waveform task bytes=%zu\n", task_len);
    start = now_ms();
    rc = MPIQ_Send(task_buf, task_len, MPIQ_TASK, MPIQ_QUANTUM_RANK(0),
                   TAG_WAVE_TASK, world);
    free(task_buf);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot send task: %s\n", MPIQ_Error_string(rc));
        free(result_buf);
        return 1;
    }
    rc = MPIQ_Recv(result_buf, MAX_BYTES, MPIQ_RESULT, MPIQ_QUANTUM_RANK(0),
                   TAG_WAVE_RESULT, world, &status);
    elapsed = now_ms() - start;
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "cannot receive result: %s\n", MPIQ_Error_string(rc));
        free(result_buf);
        return 1;
    }
    {
        MPIQ_Result *result = MPIQ_Result_deserialize(result_buf, status.count);
        if (result == NULL) {
            fprintf(stderr, "cannot deserialize result\n");
            free(result_buf);
            return 1;
        }
        printf("controller: round trip %.3f ms shots=%llu counts=%u\n",
               elapsed, (unsigned long long)MPIQ_Result_n_shots(result),
               MPIQ_Result_n_counts(result));
        MPIQ_Result_free(result);
    }
    free(result_buf);
    return 0;
}

static int run_worker(MPIQ_Comm *world)
{
    char *task_buf = (char *)malloc(MAX_BYTES);
    MPIQ_Status status;
    MPIQ_Task *task;
    MPIQ_Result *result;
    const MPIQ_BackendOps *backend = MPIQ_Backend_current();
    void *result_buf = NULL;
    size_t result_len = 0;
    MPIQ_MockDeviceStats stats;
    int rc;

    if (task_buf == NULL) {
        return 1;
    }
    rc = MPIQ_Recv(task_buf, MAX_BYTES, MPIQ_TASK,
                   MPIQ_CLASSICAL_RANK(0), TAG_WAVE_TASK, world, &status);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "worker: recv failed: %s\n", MPIQ_Error_string(rc));
        free(task_buf);
        return 1;
    }
    task = MPIQ_Task_deserialize(task_buf, status.count);
    free(task_buf);
    if (task == NULL) {
        fprintf(stderr, "worker: cannot deserialize task\n");
        return 1;
    }
    if (backend == NULL || strcmp(backend->name, "mock_device") != 0) {
        fprintf(stderr, "worker: mock_device backend is not selected\n");
        MPIQ_Task_free(task);
        return 1;
    }
    {
        const MPIQ_Waveform *w = MPIQ_Task_waveform(task);
        if (w == NULL) {
            fprintf(stderr, "worker: task is not a waveform\n");
            MPIQ_Task_free(task);
            return 1;
        }
        result = MPIQ_Result_create(MPIQ_Task_id(task),
                                    MPIQ_Waveform_n_qubits(w));
    }
    if (result == NULL) {
        MPIQ_Task_free(task);
        return 1;
    }
    rc = backend->execute(task, result);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "worker: mock device failed: %s\n",
                MPIQ_Error_string(rc));
        MPIQ_Result_free(result);
        MPIQ_Task_free(task);
        return 1;
    }
    MPIQ_MockDevice_get_stats(&stats);
    printf("worker: mock_device tasks=%llu payload_bytes=%llu "
           "total_service_us=%.1f max_service_us=%.1f\n",
           (unsigned long long)stats.tasks,
           (unsigned long long)stats.payload_bytes, stats.total_service_us,
           stats.max_service_us);
    rc = MPIQ_Result_serialize(result, &result_buf, &result_len);
    MPIQ_Result_free(result);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "worker: cannot serialize result\n");
        return 1;
    }
    rc = MPIQ_Send(result_buf, result_len, MPIQ_RESULT,
                   MPIQ_CLASSICAL_RANK(0), TAG_WAVE_RESULT, world);
    free(result_buf);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "worker: cannot send result: %s\n",
                MPIQ_Error_string(rc));
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    MPIQ_Comm *world;
    int qrank = -1;
    int rc;
    int local_rc;

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        return 1;
    }
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_qrank(world, &qrank);
    if (qrank < 0) {
        local_rc = run_controller(world);
    } else if (qrank == 0) {
        local_rc = run_worker(world);
    } else {
        local_rc = 0;
    }
    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "mock demo barrier failed: %s\n",
                MPIQ_Error_string(rc));
        local_rc = 1;
    }
    rc = MPIQ_Finalize();
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "mock demo finalize failed: %s\n",
                MPIQ_Error_string(rc));
        local_rc = 1;
    }
    return local_rc;
}
