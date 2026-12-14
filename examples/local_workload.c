/*
 * Local sampling/VQE workload used by the fixed-occupancy experiments.
 *
 * This binary deliberately never calls MPIQ_Init and never uses MPI-Q
 * communication.  With --iterations 0 it runs the local workload until
 * SIGTERM/SIGINT and is used as a shadow process; with a positive iteration
 * count it prints one measured local-workload result.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

#define SAMPLE_QUBITS 8u
#define VQE_QUBITS 6u
#define VQE_TERMS 11u

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int signo)
{
    (void)signo;
    g_stop = 1;
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static MPIQ_Circuit *build_ghz(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(SAMPLE_QUBITS);
    uint32_t i;

    if (c == NULL) {
        return NULL;
    }
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    for (i = 1; i < SAMPLE_QUBITS; i++) {
        if (MPIQ_Circuit_cnot(c, i - 1, i) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    if (MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    return c;
}

static MPIQ_Circuit *build_vqe(uint32_t n_terms)
{
    static const double coeff[VQE_TERMS] = {
        -1.0, -1.0, -1.0, -1.0, -1.0,
        -0.5, -0.5, -0.5, -0.5, -0.5, -0.5
    };
    static const char *pauli[VQE_TERMS] = {
        "ZZIIII", "IZZIII", "IIZZII", "IIIZZI", "IIIIZZ",
        "XIIIII", "IXIIII", "IIXIII", "IIIXII", "IIIIXI", "IIIIIX"
    };
    MPIQ_Circuit *c = MPIQ_Circuit_create(VQE_QUBITS);
    uint32_t q;

    if (c == NULL) {
        return NULL;
    }
    for (q = 0; q < VQE_QUBITS; q++) {
        if (MPIQ_Circuit_ry(c, q, 0.0) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    for (q = 0; q + 1 < VQE_QUBITS; q++) {
        if (MPIQ_Circuit_cnot(c, q, q + 1) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    for (q = 0; q < VQE_QUBITS; q++) {
        if (MPIQ_Circuit_ry(c, q, 0.0) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    for (q = 0; q + 1 < VQE_QUBITS; q++) {
        if (MPIQ_Circuit_cnot(c, q, q + 1) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    if (n_terms > VQE_TERMS) {
        n_terms = VQE_TERMS;
    }
    for (q = 0; q < n_terms; q++) {
        if (MPIQ_Circuit_add_pauli_term(c, coeff[q], pauli[q]) !=
            MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    return c;
}

int main(int argc, char **argv)
{
    const char *mode = "sampling";
    uint32_t shots = 1000000u;
    uint32_t terms = VQE_TERMS;
    unsigned long iterations = 0;
    MPIQ_Circuit *circuit;
    MPIQ_Result *result;
    double started;
    double elapsed;
    unsigned long i;
    int rc;

    for (i = 1; i < (unsigned long)argc; i++) {
        if (strcmp(argv[i], "--mode") == 0 && i + 1 < (unsigned long)argc) {
            mode = argv[++i];
        } else if (strcmp(argv[i], "--shots") == 0 &&
                   i + 1 < (unsigned long)argc) {
            shots = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--terms") == 0 &&
                   i + 1 < (unsigned long)argc) {
            terms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--iterations") == 0 &&
                   i + 1 < (unsigned long)argc) {
            iterations = strtoul(argv[++i], NULL, 10);
        } else {
            fprintf(stderr, "usage: %s --mode sampling|vqe "
                            "[--shots N] [--terms N] [--iterations N]\n",
                    argv[0]);
            return 2;
        }
    }
    if (strcmp(mode, "sampling") == 0) {
        circuit = build_ghz(shots);
    } else if (strcmp(mode, "vqe") == 0) {
        circuit = build_vqe(terms);
    } else {
        fprintf(stderr, "local_workload: unknown mode %s\n", mode);
        return 2;
    }
    if (circuit == NULL) {
        fprintf(stderr, "local_workload: cannot build circuit\n");
        return 1;
    }
    result = MPIQ_Result_create(1, (strcmp(mode, "sampling") == 0)
                                       ? SAMPLE_QUBITS : VQE_QUBITS);
    if (result == NULL) {
        fprintf(stderr, "local_workload: cannot allocate result\n");
        MPIQ_Circuit_free(circuit);
        return 1;
    }

    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);

    if (iterations == 0) {
        while (!g_stop) {
            rc = MPIQ_Sim_execute(circuit, result);
            if (rc != MPIQ_SUCCESS) {
                fprintf(stderr, "local_workload: execute failed: %s\n",
                        MPIQ_Error_string(rc));
                break;
            }
        }
        MPIQ_Result_free(result);
        MPIQ_Circuit_free(circuit);
        return rc == MPIQ_SUCCESS ? 0 : 1;
    }

    started = now_ms();
    for (i = 0; i < iterations && !g_stop; i++) {
        rc = MPIQ_Sim_execute(circuit, result);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "local_workload: execute failed: %s\n",
                    MPIQ_Error_string(rc));
            break;
        }
    }
    elapsed = now_ms() - started;
    printf("local_workload: mode=%s shots=%u terms=%u iterations=%lu "
           "elapsed_ms=%.3f per_iter_ms=%.6f\n",
           mode, shots, terms, i, elapsed,
           i ? elapsed / (double)i : 0.0);
    MPIQ_Result_free(result);
    MPIQ_Circuit_free(circuit);
    return rc == MPIQ_SUCCESS ? 0 : 1;
}
