/*
 * JSON export for external backend adapters.
 *
 * This is a read-only representation of a circuit task.  It is used by the
 * optional Qiskit Aer adapter, which runs in a Python helper process.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "circuit_internal.h"

#include <stdlib.h>
#include <string.h>

#include "third_party/cJSON.h"

static const char *gate_name(uint16_t type)
{
    switch (type) {
    case MPIQ_GATE_H: return "h";
    case MPIQ_GATE_X: return "x";
    case MPIQ_GATE_Y: return "y";
    case MPIQ_GATE_Z: return "z";
    case MPIQ_GATE_S: return "s";
    case MPIQ_GATE_T: return "t";
    case MPIQ_GATE_RX: return "rx";
    case MPIQ_GATE_RY: return "ry";
    case MPIQ_GATE_RZ: return "rz";
    case MPIQ_GATE_CNOT: return "cnot";
    case MPIQ_GATE_CZ: return "cz";
    case MPIQ_GATE_SWAP: return "swap";
    case MPIQ_GATE_MEASURE: return "measure";
    default: return "unknown";
    }
}

int MPIQ_Task_write_json(const MPIQ_Task *task, char **buf, size_t *len)
{
    cJSON *root = NULL;
    cJSON *gates = NULL;
    cJSON *pauli = NULL;
    char *text = NULL;
    uint32_t i;

    if (task == NULL || buf == NULL || len == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "task_json: invalid argument");
    }
    *buf = NULL;
    *len = 0;
    if (task->kind != MPIQ_TASK_CIRCUIT || task->circuit == NULL) {
        return mpiq_set_error(MPIQ_ERR_UNSUPPORTED,
                              "task_json: only circuit tasks can be exported");
    }
    root = cJSON_CreateObject();
    gates = cJSON_CreateArray();
    pauli = cJSON_CreateArray();
    if (root == NULL || gates == NULL || pauli == NULL) {
        cJSON_Delete(root);
        cJSON_Delete(gates);
        cJSON_Delete(pauli);
        return mpiq_set_error(MPIQ_ERR_NOMEM, "task_json: out of memory");
    }
    cJSON_AddStringToObject(root, "kind", "circuit");
    cJSON_AddNumberToObject(root, "task_id", (double)task->id);
    cJSON_AddNumberToObject(root, "n_qubits", task->circuit->n_qubits);
    cJSON_AddNumberToObject(root, "shots", task->circuit->shots);
    for (i = 0; i < task->circuit->n_gates; i++) {
        const mpiq_gate_t *g = &task->circuit->gates[i];
        cJSON *item = cJSON_CreateObject();
        if (item == NULL) {
            cJSON_Delete(root); cJSON_Delete(gates); cJSON_Delete(pauli);
            return mpiq_set_error(MPIQ_ERR_NOMEM, "task_json: out of memory");
        }
        cJSON_AddStringToObject(item, "type", gate_name(g->type));
        cJSON_AddNumberToObject(item, "target", g->target);
        cJSON_AddNumberToObject(item, "control", g->control);
        cJSON_AddNumberToObject(item, "param", g->param);
        cJSON_AddItemToArray(gates, item);
    }
    for (i = 0; i < task->circuit->n_pauli; i++) {
        cJSON *item = cJSON_CreateObject();
        if (item == NULL) {
            cJSON_Delete(root); cJSON_Delete(gates); cJSON_Delete(pauli);
            return mpiq_set_error(MPIQ_ERR_NOMEM, "task_json: out of memory");
        }
        cJSON_AddNumberToObject(item, "coefficient",
                                task->circuit->pauli[i].coefficient);
        cJSON_AddStringToObject(item, "pauli",
                                task->circuit->pauli[i].pauli != NULL
                                    ? task->circuit->pauli[i].pauli : "");
        cJSON_AddItemToArray(pauli, item);
    }
    cJSON_AddItemToObject(root, "gates", gates);
    cJSON_AddItemToObject(root, "pauli_terms", pauli);
    text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "task_json: cannot render JSON");
    }
    *buf = text;
    *len = strlen(text);
    return MPIQ_SUCCESS;
}
