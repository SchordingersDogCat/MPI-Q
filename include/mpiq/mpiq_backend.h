/*
 * MPI-Q backend interface.
 *
 * A backend executes quantum tasks for one quantum worker.  The library
 * ships with a statevector simulation backend, a protocol-level mock-device
 * backend, and a device-plugin loader validated by a test adapter.  Vendors
 * can implement the same interface for real control electronics.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_BACKEND_H
#define MPIQ_BACKEND_H

#include <stddef.h>
#include <stdint.h>

#include "mpiq/mpiq_task.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPIQ_CAP_CIRCUIT 0x1u
#define MPIQ_CAP_WAVEFORM 0x2u
#define MPIQ_CAP_EXPECTATION 0x4u
#define MPIQ_CAP_COUNTS 0x8u

typedef struct {
    char name[32];
    char version[32];
    uint32_t max_qubits;
    uint32_t max_shots;
    uint32_t capabilities; /* bitmask of MPIQ_CAP_* */
} MPIQ_Capabilities;

typedef struct MPIQ_BackendOps {
    const char *name;

    /* Initialize with the backend-specific JSON object (may be NULL). */
    int (*init)(const char *config_json);

    /* Report static capabilities. */
    int (*capabilities)(MPIQ_Capabilities *caps);

    /*
     * Execute a task.  The result object is allocated by the caller and
     * filled by the backend.  The backend must be thread-safe if it is used
     * by more than one worker thread; the built-in backends are.
     */
    int (*execute)(const MPIQ_Task *task, MPIQ_Result *result);

    /*
     * Optional: compile a circuit task into a device-native waveform.
     * Set to NULL if the backend does not support compilation.
     */
    int (*compile)(const MPIQ_Task *task, MPIQ_Waveform **waveform);

    /* Optional: refresh calibration data.  May be NULL. */
    int (*calibrate)(const char *calibration_json);

    /* Release backend resources. */
    int (*finalize)(void);
} MPIQ_BackendOps;

/*
 * Register a backend implementation.  The name is copied.  Registration is
 * process-global and should be performed before MPIQ_Init().  Built-in
 * backends are registered automatically.
 */
int MPIQ_Backend_register(const char *name, const MPIQ_BackendOps *ops);

/* Look up a registered backend by name.  Returns NULL if not found. */
const MPIQ_BackendOps *MPIQ_Backend_lookup(const char *name);

/* The backend selected for the current process, or NULL for a classical one. */
const MPIQ_BackendOps *MPIQ_Backend_current(void);

/* Human-readable name of a backend type. */
const char *MPIQ_Backend_type_name(MPIQ_BackendType type);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_BACKEND_H */
