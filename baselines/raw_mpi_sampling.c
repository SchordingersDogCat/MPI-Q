/*
 * Raw-MPI GHZ-8 application control.
 *
 * This control uses only MPI for communication: the controller broadcasts a
 * small task descriptor and workers return compact count blocks with
 * MPI_Gather.  It does not use MPI-Q hybrid ranks, tasks, serialization, or
 * communicator wrappers.  The statevector kernel is the same as the MPI-Q
 * sampling example so the comparison isolates communication and runtime
 * plumbing rather than the quantum state preparation.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <mpi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

#define N_QUBITS 8u
#define MAX_COUNTS 16u

typedef struct {
    uint32_t qubits;
    uint32_t shots;
    uint64_t task_id;
} task_desc_t;

typedef struct {
    uint64_t n_counts;
    struct {
        uint64_t bitstring;
        uint64_t count;
    } counts[MAX_COUNTS];
} sample_block_t;

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static MPIQ_Circuit *build_ghz(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(N_QUBITS);
    uint32_t i;
    if (c == NULL) return NULL;
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS) goto fail;
    for (i = 1; i < N_QUBITS; i++) {
        if (MPIQ_Circuit_cnot(c, i - 1, i) != MPIQ_SUCCESS) goto fail;
    }
    if (MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) goto fail;
    return c;
fail:
    MPIQ_Circuit_free(c);
    return NULL;
}

static int sample_ghz(uint32_t shots, sample_block_t *out)
{
    MPIQ_Circuit *c = build_ghz(shots);
    MPIQ_Result *r;
    uint32_t i;
    int rc = MPIQ_SUCCESS;

    if (c == NULL) return MPIQ_ERR_NOMEM;
    r = MPIQ_Result_create(0, N_QUBITS);
    if (r == NULL) {
        MPIQ_Circuit_free(c);
        return MPIQ_ERR_NOMEM;
    }
    if (MPIQ_Sim_execute(c, r) != MPIQ_SUCCESS) rc = MPIQ_ERR_STATE;
    if (rc == MPIQ_SUCCESS) {
        memset(out, 0, sizeof(*out));
        out->n_counts = MPIQ_Result_n_counts(r);
        if (out->n_counts > MAX_COUNTS) out->n_counts = MAX_COUNTS;
        for (i = 0; i < (uint32_t)out->n_counts; i++) {
            (void)MPIQ_Result_count(r, i, &out->counts[i].bitstring,
                                    &out->counts[i].count);
        }
    }
    MPIQ_Result_free(r);
    MPIQ_Circuit_free(c);
    return rc;
}

static uint32_t env_u32(const char *name, uint32_t fallback)
{
    const char *v = getenv(name);
    char *end = NULL;
    unsigned long long x;
    if (v == NULL || v[0] == '\0') return fallback;
    x = strtoull(v, &end, 10);
    if (end == NULL || *end != '\0' || x == 0 || x > UINT32_MAX) return fallback;
    return (uint32_t)x;
}

int main(int argc, char **argv)
{
    int rank, size, round;
    int rounds = (int)env_u32("MPIQ_SAMPLING_ROUNDS", 4);
    uint32_t weak_shots = env_u32("MPIQ_SAMPLING_SHOTS", 1000000);
    uint64_t strong_total = 0;
    sample_block_t *blocks = NULL;
    int rc = 0;

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);
    if (argv[0] != NULL) {
        const char *v = getenv("MPIQ_SAMPLING_STRONG_TOTAL");
        if (v != NULL && v[0] != '\0') strong_total = strtoull(v, NULL, 10);
    }
    if (size < 2) {
        if (rank == 0) fprintf(stderr, "raw_mpi_sampling needs at least two ranks\n");
        MPI_Finalize();
        return 1;
    }
    if (rank == 0) {
        blocks = calloc((size_t)size, sizeof(*blocks));
        if (blocks == NULL) rc = 1;
    }
    if (rc != 0) {
        MPI_Abort(MPI_COMM_WORLD, 1);
    }
    MPI_Barrier(MPI_COMM_WORLD);
    for (round = 0; round < rounds; round++) {
        task_desc_t d;
        sample_block_t local;
        double start, elapsed;
        if (strong_total > 0 && strong_total % (uint64_t)(size - 1) != 0) {
            if (rank == 0) fprintf(stderr, "strong total must divide workers\n");
            MPI_Abort(MPI_COMM_WORLD, 1);
        }
        d.qubits = N_QUBITS;
        d.shots = (strong_total > 0)
                    ? (uint32_t)(strong_total / (uint64_t)(size - 1))
                    : weak_shots;
        d.task_id = (uint64_t)round + 1;
        MPI_Barrier(MPI_COMM_WORLD);
        start = now_ms();
        MPI_Bcast(&d, (int)sizeof(d), MPI_BYTE, 0, MPI_COMM_WORLD);
        memset(&local, 0, sizeof(local));
        if (rank != 0) {
            if (sample_ghz(d.shots, &local) != MPIQ_SUCCESS) {
                rc = 1;
            }
        }
        MPI_Gather(&local, (int)sizeof(local), MPI_BYTE, blocks,
                   (int)sizeof(local), MPI_BYTE, 0, MPI_COMM_WORLD);
        elapsed = now_ms() - start;
        if (rank == 0) {
            uint64_t total = 0;
            int i;
            for (i = 1; i < size; i++) {
                uint32_t c;
                for (c = 0; c < blocks[i].n_counts; c++) {
                    total += blocks[i].counts[c].count;
                }
            }
            printf("raw sampling round %d: total=%llu expected=%llu task_bytes=0 "
                   "distinct=%u elapsed=%.3fms\n",
                   round, (unsigned long long)total,
                   (unsigned long long)(d.shots * (uint32_t)(size - 1)),
                   size > 1 ? 2u : 0u, elapsed);
        }
        MPI_Barrier(MPI_COMM_WORLD);
    }
    free(blocks);
    MPI_Finalize();
    return rc;
}
