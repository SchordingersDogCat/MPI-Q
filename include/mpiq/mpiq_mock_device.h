/*
 * MPI-Q protocol-level mock device backend.
 *
 * The mock device is a digital twin of the control path, not of the physics.
 * It accepts waveform or circuit tasks, records the payload size, simulates
 * a configurable latency/jitter/bandwidth/error model, and returns synthetic
 * measurement results.  It exists so that application code, task protocols, and experiments can run
 * without physical hardware.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_MOCK_DEVICE_H
#define MPIQ_MOCK_DEVICE_H

#include <stdint.h>

#include "mpiq/mpiq_task.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double latency_us;      /* base one-way latency */
    double jitter_us;       /* uniform +/- jitter */
    double bandwidth_mbps;  /* payload transfer rate; <= 0 disables */
    double error_rate;      /* probability of a device error, 0..1 */
    uint32_t seed;          /* RNG seed; 0 uses a fixed default */
    int use_simulator;      /* if 1, circuit tasks use the statevector sim */
    uint32_t n_qubits;      /* synthetic result width for waveform tasks */
} MPIQ_MockDeviceConfig;

/* Fill a configuration with defaults. */
void MPIQ_MockDevice_config_default(MPIQ_MockDeviceConfig *config);

/* Configure the mock-device backend globally (thread-safe). */
int MPIQ_MockDevice_configure(const MPIQ_MockDeviceConfig *config);

/* Current configuration (copy). */
void MPIQ_MockDevice_get_config(MPIQ_MockDeviceConfig *config);

/* Statistics for the mock device. */
typedef struct {
    uint64_t tasks;
    uint64_t errors;
    uint64_t payload_bytes;
    double total_service_us;
    double max_service_us;
} MPIQ_MockDeviceStats;

void MPIQ_MockDevice_reset_stats(void);
void MPIQ_MockDevice_get_stats(MPIQ_MockDeviceStats *stats);

/* Execute a task directly with the mock device (used by the backend). */
int MPIQ_MockDevice_execute(const MPIQ_Task *task, MPIQ_Result *result);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_MOCK_DEVICE_H */
