/* JSON export test for external backend adapters. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_task.h"

static int check(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "test_json: %s\n", message);
        return 0;
    }
    return 1;
}

int main(void)
{
    MPIQ_Circuit *circuit = MPIQ_Circuit_create(2);
    MPIQ_Task *task;
    char *json = NULL;
    size_t len = 0;
    int ok = 1;

    if (circuit == NULL) return 1;
    ok &= check(MPIQ_Circuit_h(circuit, 0) == MPIQ_SUCCESS, "h");
    ok &= check(MPIQ_Circuit_cnot(circuit, 0, 1) == MPIQ_SUCCESS, "cnot");
    ok &= check(MPIQ_Circuit_add_pauli_term(circuit, 1.0, "ZZ") == MPIQ_SUCCESS,
                "pauli");
    ok &= check(MPIQ_Circuit_set_shots(circuit, 128) == MPIQ_SUCCESS, "shots");
    task = MPIQ_Task_create_circuit(circuit, 7);
    MPIQ_Circuit_free(circuit);
    if (task == NULL) return 1;
    ok &= check(MPIQ_Task_write_json(task, &json, &len) == MPIQ_SUCCESS,
                "write_json");
    if (json != NULL) {
        ok &= check(len > 0 && strlen(json) == len, "json length");
        ok &= check(strstr(json, "\"kind\":\"circuit\"") != NULL, "kind");
        ok &= check(strstr(json, "\"n_qubits\":2") != NULL, "qubits");
        ok &= check(strstr(json, "\"type\":\"cnot\"") != NULL, "gate");
        ok &= check(strstr(json, "\"pauli\":\"ZZ\"") != NULL, "pauli");
        free(json);
    }
    MPIQ_Task_free(task);
    return ok ? 0 : 1;
}
