/*
 * Attach test: the application owns MPI, calls MPIQ_Init(), and verifies that
 * MPIQ_Finalize() leaves MPI initialized.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>

#include "mpiq/mpiq.h"

int main(int argc, char **argv)
{
    int rank = -1;
    int initialized = 0;
    int rc;

    rc = MPI_Init(&argc, &argv);
    if (rc != MPI_SUCCESS) {
        fprintf(stderr, "MPI_Init failed\n");
        return 1;
    }
    (void)MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT,
                   "configs/world2_sim.json");
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d: MPIQ_Init failed: %s (%s)\n", rank,
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        (void)MPI_Finalize();
        return 1;
    }
    if (MPIQ_Mpi_owned() != 0) {
        fprintf(stderr, "rank %d: MPI-Q incorrectly reports MPI ownership\n",
                rank);
        return 1;
    }
    if (MPIQ_Barrier(MPIQ_Comm_world()) != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d: barrier failed\n", rank);
        return 1;
    }
    if (MPIQ_Finalize() != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d: MPIQ_Finalize failed\n", rank);
        return 1;
    }
    (void)MPI_Initialized(&initialized);
    if (!initialized) {
        fprintf(stderr, "MPI was finalized by an attaching MPIQ_Finalize\n");
        return 1;
    }
    if (MPI_Barrier(MPI_COMM_WORLD) != MPI_SUCCESS) {
        fprintf(stderr, "rank %d: MPI is unusable after MPIQ_Finalize\n", rank);
        return 1;
    }
    (void)MPI_Finalize();
    if (rank == 0) {
        printf("test_attach: all checks passed\n");
    }
    return 0;
}
