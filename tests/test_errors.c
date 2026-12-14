/*
 * MPI-Q negative-path tests: invalid objects, bad serialization, and calls
 * before initialization.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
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

int main(void)
{
    MPIQ_Circuit *c;
    MPIQ_Waveform *w;
    unsigned char garbage[64];

    CHECK(MPIQ_Circuit_create(0) == NULL, "zero-qubit circuit rejected");
    CHECK(MPIQ_Get_last_error() == MPIQ_ERR_INVALID,
          "circuit error is INVALID");
    c = MPIQ_Circuit_create(2);
    CHECK(c != NULL, "valid circuit created");
    if (c != NULL) {
        CHECK(MPIQ_Circuit_add_pauli_term(c, 1.0, "Z") == MPIQ_ERR_INVALID,
              "short Pauli string rejected");
        CHECK(MPIQ_Circuit_add_pauli_term(c, 1.0, "ZA") == MPIQ_ERR_INVALID,
              "invalid Pauli character rejected");
        CHECK(MPIQ_Circuit_h(c, 5) == MPIQ_ERR_INVALID,
              "out-of-range qubit rejected");
        MPIQ_Circuit_free(c);
    }
    CHECK(MPIQ_Waveform_create(0, 2, 2, 0, 1.0e9) == NULL,
          "zero-sample waveform rejected");
    CHECK(MPIQ_Waveform_create(0, 2, 2, 8, 0.0) == NULL,
          "zero sample rate rejected");
    w = MPIQ_Waveform_create(0, 2, 2, 8, 1.0e9);
    CHECK(w != NULL, "valid waveform created");
    if (w != NULL) {
        CHECK(MPIQ_Waveform_set(w, 2, 0, 1.0f) == MPIQ_ERR_INVALID,
              "waveform channel out of range");
        MPIQ_Waveform_free(w);
    }

    memset(garbage, 0xAB, sizeof(garbage));
    CHECK(MPIQ_Task_deserialize(garbage, sizeof(garbage)) == NULL,
          "garbage task rejected");
    CHECK(MPIQ_Waveform_deserialize(garbage, sizeof(garbage)) == NULL,
          "garbage waveform rejected");

    CHECK(MPIQ_Finalize() == MPIQ_ERR_NOT_INIT,
          "finalize before init rejected");
    CHECK(MPIQ_Comm_world() == NULL, "no world communicator before init");
    CHECK(strcmp(MPIQ_Error_string(MPIQ_ERR_TIMEOUT), "timeout") == 0,
          "error string");

    CHECK(MPIQ_Init_ex(NULL, NULL, "configs/does_not_exist.json") !=
              MPIQ_SUCCESS,
          "missing configuration rejected");
    CHECK(MPIQ_Comm_world() == NULL,
          "failed init leaves no world communicator");
    /* The process remains usable after failed initialization. */
    CHECK(MPIQ_Init_ex(NULL, NULL, "configs/world1.json") == MPIQ_SUCCESS,
          "valid init after failed init");
    CHECK(MPIQ_Comm_world() != NULL, "world exists after valid init");
    CHECK(MPIQ_Finalize() == MPIQ_SUCCESS, "valid finalize");

    if (failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("test_errors: all checks passed\n");
    return 0;
}
