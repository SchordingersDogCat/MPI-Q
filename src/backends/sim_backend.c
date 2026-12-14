/*
 * MPI-Q simulation backend.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "../mpiq_internal.h"

#include <stdlib.h>
#include <string.h>

#include "third_party/cJSON.h"

static int sim_init(const char *config_json)
{
    cJSON *root;
    cJSON *j;

    if (config_json == NULL || config_json[0] == '\0') {
        return MPIQ_SUCCESS;
    }
    root = cJSON_Parse(config_json);
    if (root == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "sim backend configuration is not valid JSON");
    }
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "sim backend configuration must be an object");
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "max_qubits");
    if (j != NULL) {
        if (!cJSON_IsNumber(j) || j->valueint < 1 ||
            j->valueint > (int)MPIQ_SIM_HARD_MAX_QUBITS) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "sim.max_qubits must be in 1..%u",
                                  MPIQ_SIM_HARD_MAX_QUBITS);
        }
        (void)MPIQ_Sim_set_limits((uint32_t)j->valueint);
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "seed");
    if (j != NULL) {
        if (!cJSON_IsNumber(j) || cJSON_GetNumberValue(j) < 0) {
            cJSON_Delete(root);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "sim.seed must be a non-negative integer");
        }
        (void)MPIQ_Sim_set_seed((uint64_t)cJSON_GetNumberValue(j));
    }
    cJSON_Delete(root);
    return MPIQ_SUCCESS;
}

static int sim_capabilities(MPIQ_Capabilities *caps)
{
    if (caps == NULL) {
        return MPIQ_ERR_INVALID;
    }
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->name, sizeof(caps->name), "%s", "sim");
    (void)snprintf(caps->version, sizeof(caps->version), "%s",
                   MPIQ_VERSION_STRING);
    caps->max_qubits = MPIQ_Sim_max_qubits();
    caps->max_shots = UINT32_MAX;
    caps->capabilities = MPIQ_CAP_CIRCUIT | MPIQ_CAP_EXPECTATION |
                         MPIQ_CAP_COUNTS;
    return MPIQ_SUCCESS;
}

static int sim_execute(const MPIQ_Task *task, MPIQ_Result *result)
{
    const MPIQ_Circuit *circuit;

    if (task == NULL || result == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "task or result is NULL");
    }
    if (MPIQ_Task_kind(task) != MPIQ_TASK_CIRCUIT) {
        return mpiq_set_error(MPIQ_ERR_UNSUPPORTED,
                              "sim backend only accepts circuit tasks");
    }
    circuit = MPIQ_Task_circuit(task);
    if (circuit == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "task has no circuit");
    }
    if (MPIQ_Result_n_qubits(result) != MPIQ_Circuit_n_qubits(circuit)) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "result width does not match circuit width");
    }
    return MPIQ_Sim_execute(circuit, result);
}

static int sim_calibrate(const char *calibration_json)
{
    (void)calibration_json;
    return MPIQ_SUCCESS;
}

static int sim_finalize(void)
{
    return MPIQ_SUCCESS;
}

const MPIQ_BackendOps mpiq_sim_backend_ops = {
    .name = "sim",
    .init = sim_init,
    .capabilities = sim_capabilities,
    .execute = sim_execute,
    .compile = NULL,
    .calibrate = sim_calibrate,
    .finalize = sim_finalize
};
