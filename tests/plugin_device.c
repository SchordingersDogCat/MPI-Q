/*
 * Test device plugin for MPI-Q.  It exercises the device-backend ABI by
 * executing circuit tasks with the built-in simulator.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

static int plugin_init(const char *config_json)
{
    (void)config_json;
    return MPIQ_SUCCESS;
}

static int plugin_capabilities(MPIQ_Capabilities *caps)
{
    if (caps == NULL) {
        return MPIQ_ERR_INVALID;
    }
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->name, sizeof(caps->name), "%s", "test_device");
    (void)snprintf(caps->version, sizeof(caps->version), "%s", "1.0");
    caps->max_qubits = 12;
    caps->max_shots = 100000;
    caps->capabilities = MPIQ_CAP_CIRCUIT | MPIQ_CAP_COUNTS |
                         MPIQ_CAP_EXPECTATION;
    return MPIQ_SUCCESS;
}

static int plugin_execute(const MPIQ_Task *task, MPIQ_Result *result)
{
    const MPIQ_Circuit *circuit;
    if (task == NULL || result == NULL) {
        return MPIQ_ERR_INVALID;
    }
    if (MPIQ_Task_kind(task) != MPIQ_TASK_CIRCUIT) {
        return MPIQ_ERR_UNSUPPORTED;
    }
    circuit = MPIQ_Task_circuit(task);
    if (circuit == NULL) {
        return MPIQ_ERR_INVALID;
    }
    if (MPIQ_Result_n_qubits(result) != MPIQ_Circuit_n_qubits(circuit)) {
        return MPIQ_ERR_INVALID;
    }
    return MPIQ_Sim_execute(circuit, result);
}

static int plugin_finalize(void)
{
    return MPIQ_SUCCESS;
}

static const MPIQ_BackendOps g_ops = {
    .name = "test_device",
    .init = plugin_init,
    .capabilities = plugin_capabilities,
    .execute = plugin_execute,
    .compile = NULL,
    .calibrate = NULL,
    .finalize = plugin_finalize
};

const MPIQ_BackendOps *mpiq_device_get_ops(void)
{
    return &g_ops;
}
