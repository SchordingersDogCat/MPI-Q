/*
 * Embedding test: MPI is initialized and finalized by the application, while
 * MPI-Q runs on a subcommunicator and must not finalize MPI.
 *
 * Run with four MPI ranks; ranks are split into two two-rank subcommunicators
 * that each use configs/world2_sim.json.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>

#include "mpiq/mpiq.h"

int main(int argc, char **argv)
{
    MPI_Comm sub = MPI_COMM_NULL;
    MPIQ_Comm *world = NULL;
    int rank = -1;
    int size = -1;
    int sub_rank = -1;
    int sub_size = -1;
    int qrank = -1;
    int mpq_rank = -1;
    int initialized = 0;
    int rc;

    rc = MPI_Init(&argc, &argv);
    if (rc != MPI_SUCCESS) {
        fprintf(stderr, "MPI_Init failed\n");
        return 1;
    }
    (void)MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    (void)MPI_Comm_size(MPI_COMM_WORLD, &size);
    if (size != 4) {
        fprintf(stderr, "test_embedding requires four MPI ranks\n");
        (void)MPI_Finalize();
        return 1;
    }
    rc = MPI_Comm_split(MPI_COMM_WORLD, rank % 2, rank, &sub);
    if (rc != MPI_SUCCESS) {
        fprintf(stderr, "MPI_Comm_split failed\n");
        (void)MPI_Finalize();
        return 1;
    }
    rc = MPIQ_Init_mpi(sub, MPIQ_BACKEND_DEFAULT, "configs/world2_sim.json");
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d: MPIQ_Init_mpi failed: %s (%s)\n", rank,
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        (void)MPI_Comm_free(&sub);
        (void)MPI_Finalize();
        return 1;
    }
    world = MPIQ_Comm_world();
    if (world == NULL) {
        fprintf(stderr, "rank %d: no world\n", rank);
        return 1;
    }
    (void)MPIQ_Comm_rank(world, &mpq_rank);
    (void)MPIQ_Comm_size(world, &sub_size);
    (void)MPIQ_Comm_qrank(world, &qrank);
    rc = MPI_Comm_rank(sub, &sub_rank);
    if (rc != MPI_SUCCESS || sub_size != 2 || mpq_rank != sub_rank) {
        fprintf(stderr, "rank %d: bad embedded world geometry\n", rank);
        return 1;
    }
    if ((sub_rank == 0 && qrank != -1) ||
        (sub_rank == 1 && qrank != 0)) {
        fprintf(stderr, "rank %d: unexpected qrank %d in embedded world\n",
                rank, qrank);
        return 1;
    }
    if (MPIQ_Barrier(world) != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d: embedded barrier failed\n", rank);
        return 1;
    }
    if (MPIQ_Finalize() != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d: MPIQ_Finalize failed\n", rank);
        return 1;
    }
    (void)MPI_Initialized(&initialized);
    if (!initialized) {
        fprintf(stderr, "MPI was finalized by MPIQ_Finalize\n");
        return 1;
    }
    if (MPI_Barrier(MPI_COMM_WORLD) != MPI_SUCCESS) {
        fprintf(stderr, "rank %d: MPI is unusable after MPIQ_Finalize\n", rank);
        return 1;
    }
    (void)MPI_Comm_free(&sub);
    (void)MPI_Finalize();
    if (rank == 0) {
        printf("test_embedding: all checks passed\n");
    }
    return 0;
}
