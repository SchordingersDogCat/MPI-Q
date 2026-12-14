/*
 * MPI-Q hello world: a classical controller exchanges messages with the
 * first quantum worker.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>

#include "mpiq/mpiq.h"

int main(int argc, char **argv)
{
    MPIQ_Comm *world;
    int rank = -1;
    int qrank = -1;
    int rc;

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        return 1;
    }
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_rank(world, &rank);
    (void)MPIQ_Comm_qrank(world, &qrank);

    if (qrank < 0) {
        char reply[256];
        MPIQ_Status status;
        const char *message = "hello from the classical controller";
        rc = MPIQ_Send(message, strlen(message) + 1, MPIQ_BYTES,
                       MPIQ_QUANTUM_RANK(0), 1, world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "controller send failed: %s\n",
                    MPIQ_Error_string(rc));
            (void)MPIQ_Finalize();
            return 1;
        }
        rc = MPIQ_Recv(reply, sizeof(reply), MPIQ_BYTES,
                       MPIQ_QUANTUM_RANK(0), 2, world, &status);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "controller recv failed: %s\n",
                    MPIQ_Error_string(rc));
            (void)MPIQ_Finalize();
            return 1;
        }
        printf("controller: received '%s' from qrank %d\n", reply,
               status.source_id);
    } else if (qrank == 0) {
        char message[256];
        MPIQ_Status status;
        const char *reply = "hello from the quantum worker";
        rc = MPIQ_Recv(message, sizeof(message), MPIQ_BYTES,
                       MPIQ_CLASSICAL_RANK(0), 1, world, &status);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "worker recv failed: %s\n",
                    MPIQ_Error_string(rc));
            (void)MPIQ_Finalize();
            return 1;
        }
        printf("worker: received '%s' from classical rank %d\n", message,
               status.source_id);
        rc = MPIQ_Send(reply, strlen(reply) + 1, MPIQ_BYTES,
                       MPIQ_CLASSICAL_RANK(0), 2, world);
        if (rc != MPIQ_SUCCESS) {
            fprintf(stderr, "worker send failed: %s\n",
                    MPIQ_Error_string(rc));
            (void)MPIQ_Finalize();
            return 1;
        }
    }

    rc = MPIQ_Barrier(world);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "barrier failed: %s\n", MPIQ_Error_string(rc));
    }
    (void)MPIQ_Finalize();
    return rc == MPIQ_SUCCESS ? 0 : 1;
}
