/*
 * MPI-Q point-to-point latency/bandwidth benchmark.
 *
 * Rank 0 sends a payload of a given size to rank 1; rank 1 echoes it back.
 * The reported value is the round-trip time.  Each size runs 20 untimed
 * warm-up round trips followed by at least 200 measured ones, so the p99
 * column is a sample order statistic rather than the maximum.  Output is
 * CSV on stdout.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"

#define TAG_REQ 100
#define TAG_REP 101

static double now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1.0e6 + (double)ts.tv_nsec / 1000.0;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

static int iterations_for(size_t size)
{
    if (size <= 64) {
        return 2000;
    }
    if (size <= 4096) {
        return 500;
    }
    return 200;
}

int main(int argc, char **argv)
{
    static const size_t sizes[] = {
        8, 64, 256, 1024, 4096, 16384, 65536, 262144, 1048576
    };
    MPIQ_Comm *world;
    int rank = -1;
    int rc;
    size_t si;
    unsigned char *sendbuf = NULL;
    unsigned char *recvbuf = NULL;
    MPIQ_Rank peer;
    size_t max_size = sizes[sizeof(sizes) / sizeof(sizes[0]) - 1];

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s\n", MPIQ_Error_string(rc));
        return 1;
    }
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_rank(world, &rank);
    sendbuf = (unsigned char *)malloc(max_size);
    recvbuf = (unsigned char *)malloc(max_size);
    if (sendbuf == NULL || recvbuf == NULL) {
        fprintf(stderr, "out of memory\n");
        free(sendbuf);
        free(recvbuf);
        (void)MPIQ_Finalize();
        return 1;
    }
    memset(sendbuf, 0x5A, max_size);
    (void)MPIQ_Comm_index_to_rank(world, 1 - rank, &peer);

    for (si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
        size_t size = sizes[si];
        int iters = iterations_for(size);
        double *rtts = (double *)malloc((size_t)iters * sizeof(double));
        int i;
        if (rtts == NULL) {
            break;
        }
        for (i = 0; i < 20; i++) {
            if (rank == 0) {
                (void)MPIQ_Send(sendbuf, size, MPIQ_BYTES, peer, TAG_REQ,
                                world);
                (void)MPIQ_Recv(recvbuf, size, MPIQ_BYTES, peer, TAG_REP,
                                world, NULL);
            } else {
                (void)MPIQ_Recv(recvbuf, size, MPIQ_BYTES, peer, TAG_REQ,
                                world, NULL);
                (void)MPIQ_Send(recvbuf, size, MPIQ_BYTES, peer, TAG_REP,
                                world);
            }
        }
        (void)MPIQ_Barrier(world);
        for (i = 0; i < iters; i++) {
            if (rank == 0) {
                double t0 = now_us();
                (void)MPIQ_Send(sendbuf, size, MPIQ_BYTES, peer, TAG_REQ,
                                world);
                (void)MPIQ_Recv(recvbuf, size, MPIQ_BYTES, peer, TAG_REP,
                                world, NULL);
                rtts[i] = now_us() - t0;
            } else {
                (void)MPIQ_Recv(recvbuf, size, MPIQ_BYTES, peer, TAG_REQ,
                                world, NULL);
                (void)MPIQ_Send(recvbuf, size, MPIQ_BYTES, peer, TAG_REP,
                                world);
                rtts[i] = 0.0;
            }
        }
        (void)MPIQ_Barrier(world);
        if (rank == 0) {
            qsort(rtts, (size_t)iters, sizeof(double), cmp_double);
            printf("%zu,%.3f,%.3f,%.3f\n", size, rtts[iters / 2],
                   rtts[(int)((double)iters * 0.99)],
                   rtts[iters - 1]);
        }
        free(rtts);
    }
    free(sendbuf);
    free(recvbuf);
    rc = MPIQ_Finalize();
    return rc == MPIQ_SUCCESS ? 0 : 1;
}
