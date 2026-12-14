/*
 * VQE phase microbenchmark: per-worker state preparation versus Pauli-term
 * expectation evaluation for the 10-qubit, 12-layer ansatz used by suite_vqe.
 * This is a local diagnostic; it does not replace the end-to-end VQE run.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_task.h"
#include "mpiq/mpiq_sim.h"

#define N_QUBITS 10
#define N_QUBITS_TERMS (N_QUBITS - 1)
#define N_TERMS (2 * N_QUBITS - 1)
#define N_LAYERS 12
#define N_PARAMS (N_QUBITS * N_LAYERS)
#define ITERS 200

static void term_string(int term, char *buf)
{
    int i;
    memset(buf, 'I', N_QUBITS);
    buf[N_QUBITS] = '\0';
    if (term < N_QUBITS_TERMS) {
        buf[term] = 'Z';
        buf[term + 1] = 'Z';
    } else {
        buf[term - N_QUBITS_TERMS] = 'X';
    }
    (void)i;
}

static MPIQ_Circuit *ansatz(int terms)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(N_QUBITS);
    char pauli[N_QUBITS + 1];
    int layer, q, t;

    if (c == NULL) return NULL;
    for (layer = 0; layer < N_LAYERS; layer++) {
        for (q = 0; q < N_QUBITS; q++) {
            double theta = 0.01 * (double)(layer * N_QUBITS + q + 1);
            if (MPIQ_Circuit_ry(c, (uint32_t)q, theta) != MPIQ_SUCCESS) {
                MPIQ_Circuit_free(c);
                return NULL;
            }
        }
        for (q = 0; q < N_QUBITS - 1; q++) {
            if (MPIQ_Circuit_cnot(c, (uint32_t)q, (uint32_t)(q + 1)) !=
                MPIQ_SUCCESS) {
                MPIQ_Circuit_free(c);
                return NULL;
            }
        }
    }
    for (t = 0; t < terms; t++) {
        term_string(t, pauli);
        if (MPIQ_Circuit_add_pauli_term(c, 1.0, pauli) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    return c;
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

static double measure(int terms)
{
    MPIQ_Circuit *c = ansatz(terms);
    MPIQ_Result *r;
    double samples[ITERS];
    int i;
    int rc = MPIQ_SUCCESS;

    if (c == NULL) return -1.0;
    r = MPIQ_Result_create(0, N_QUBITS);
    if (r == NULL) {
        MPIQ_Circuit_free(c);
        return -1.0;
    }
    for (i = 0; i < 5; i++) {
        if (MPIQ_Sim_execute(c, r) != MPIQ_SUCCESS) rc = MPIQ_ERR_STATE;
    }
    for (i = 0; i < ITERS && rc == MPIQ_SUCCESS; i++) {
        double start = now_ms();
        if (MPIQ_Sim_execute(c, r) != MPIQ_SUCCESS) {
            rc = MPIQ_ERR_STATE;
            break;
        }
        samples[i] = now_ms() - start;
    }
    MPIQ_Result_free(r);
    MPIQ_Circuit_free(c);
    if (rc != MPIQ_SUCCESS) return -1.0;
    qsort(samples, ITERS, sizeof(double), cmp_double);
    return samples[ITERS / 2];
}

int main(void)
{
    int terms[] = {0, 1, 3, 19};
    size_t i;
    double prep;

    prep = measure(0);
    if (prep < 0.0) {
        fprintf(stderr, "vqe_phase: measurement failed\n");
        return 1;
    }
    printf("ansatz_qubits=%d layers=%d iters=%d\n", N_QUBITS, N_LAYERS, ITERS);
    printf("state_prep_ms=%.6f\n", prep);
    for (i = 0; i < sizeof(terms) / sizeof(terms[0]); i++) {
        double total = measure(terms[i]);
        if (total < 0.0) return 1;
        printf("terms=%d total_ms=%.6f term_ms=%.6f\n", terms[i], total,
               total - prep);
    }
    return 0;
}
