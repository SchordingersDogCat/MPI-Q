/*
 * GHZ circuit and count-verification tests.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

#define N_QUBITS 8u
#define SHOTS 4096u

static int failures = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static MPIQ_Circuit *build_ghz(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(N_QUBITS);
    uint32_t i;

    if (c == NULL) {
        return NULL;
    }
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS ||
        MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    for (i = 1; i < N_QUBITS; i++) {
        if (MPIQ_Circuit_cnot(c, i - 1, i) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    return c;
}

int main(void)
{
    MPIQ_Circuit *c = build_ghz(SHOTS);
    MPIQ_Result *result;
    double fidelity = 0.0;
    uint64_t total = 0;
    uint64_t mask = (1ULL << N_QUBITS) - 1ULL;
    uint32_t i;

    CHECK(c != NULL, "create GHZ circuit");
    if (c == NULL) {
        return 1;
    }
    CHECK(MPIQ_Sim_ghz_fidelity(c, &fidelity) == MPIQ_SUCCESS,
          "compute GHZ fidelity");
    CHECK(fabs(fidelity - 1.0) < 1.0e-12,
          "GHZ statevector fidelity is one");

    result = MPIQ_Result_create(1, N_QUBITS);
    CHECK(result != NULL, "create result");
    if (result == NULL) {
        MPIQ_Circuit_free(c);
        return 1;
    }
    CHECK(MPIQ_Sim_execute(c, result) == MPIQ_SUCCESS,
          "execute GHZ circuit");
    CHECK(MPIQ_Result_n_shots(result) == SHOTS, "shot count");
    CHECK(MPIQ_Result_n_counts(result) >= 1, "has counts");
    for (i = 0; i < MPIQ_Result_n_counts(result); i++) {
        uint64_t bits = 0;
        uint64_t count = 0;
        CHECK(MPIQ_Result_count(result, i, &bits, &count) == MPIQ_SUCCESS,
              "query count");
        CHECK(bits == 0 || bits == mask, "count bitstring is GHZ basis state");
        total += count;
    }
    CHECK(total == SHOTS, "GHZ counts sum to shots");
    MPIQ_Result_free(result);
    MPIQ_Circuit_free(c);

    /* An orthogonal state must not pass the GHZ fidelity check. */
    c = build_ghz(0);
    CHECK(c != NULL, "create non-GHZ test circuit");
    if (c != NULL) {
        CHECK(MPIQ_Circuit_x(c, 0) == MPIQ_SUCCESS, "add X to GHZ");
        CHECK(MPIQ_Sim_ghz_fidelity(c, &fidelity) == MPIQ_SUCCESS,
              "compute non-GHZ fidelity");
        CHECK(fidelity < 1.0e-12, "orthogonal state has zero GHZ fidelity");
        MPIQ_Circuit_free(c);
    }

    if (failures != 0) {
        fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    printf("test_ghz: all checks passed\n");
    return 0;
}
