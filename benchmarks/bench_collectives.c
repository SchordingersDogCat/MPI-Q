/*
 * MPI-Q collective and barrier benchmark on a four-rank world.
 *
 * Each operation-size pair runs WARMUP_ITERS untimed iterations before the
 * measured samples.  Output is CSV: operation,payload_bytes,median_us,
 * p99_us,max_us.  Only rank 0 prints; timings are measured on the root.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"

#define WARMUP_ITERS 10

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

static void report(const char *op, size_t size, double *samples, int n,
                   int rank)
{
    if (rank != 0) {
        return;
    }
    qsort(samples, (size_t)n, sizeof(double), cmp_double);
    printf("%s,%zu,%.3f,%.3f,%.3f\n", op, size, samples[n / 2],
           samples[(int)((double)n * 0.99)], samples[n - 1]);
}

int main(int argc, char **argv)
{
    static const size_t sizes[] = {
        8, 64, 256, 1024, 4096, 16384, 65536
    };
    MPIQ_Comm *world;
    MPIQ_Rank root;
    int rank = -1;
    int size_n = -1;
    int rc;
    unsigned char *buf = NULL;
    unsigned char *recvbuf = NULL;
    size_t max_size = sizes[sizeof(sizes) / sizeof(sizes[0]) - 1];
    size_t si;

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s\n", MPIQ_Error_string(rc));
        return 1;
    }
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_rank(world, &rank);
    (void)MPIQ_Comm_size(world, &size_n);
    (void)MPIQ_Comm_index_to_rank(world, 0, &root);
    buf = (unsigned char *)malloc(max_size);
    recvbuf = (unsigned char *)malloc(max_size * (size_t)size_n);
    if (buf == NULL || recvbuf == NULL) {
        fprintf(stderr, "out of memory\n");
        free(buf);
        free(recvbuf);
        (void)MPIQ_Finalize();
        return 1;
    }
    memset(buf, 0x33, max_size);

    for (si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
        size_t sz = sizes[si];
        int iters = 200; /* enough that the reported p99 is not the maximum */
        double *samples = (double *)malloc((size_t)iters * sizeof(double));
        int i;
        if (samples == NULL) {
            break;
        }
        for (i = 0; i < WARMUP_ITERS; i++) {
            (void)MPIQ_Bcast(buf, sz, MPIQ_BYTES, root, world);
        }
        (void)MPIQ_Barrier(world);
        for (i = 0; i < iters; i++) {
            double t0;
            (void)MPIQ_Barrier(world);
            t0 = now_us();
            rc = MPIQ_Bcast(buf, sz, MPIQ_BYTES, root, world);
            samples[i] = now_us() - t0;
            if (rc != MPIQ_SUCCESS && rank == 0) {
                fprintf(stderr, "bcast failed: %s\n", MPIQ_Error_string(rc));
            }
        }
        (void)MPIQ_Barrier(world);
        report("bcast", sz, samples, iters, rank);
        free(samples);

        samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) {
            break;
        }
        /*
         * Scatter is the partition counterpart of Bcast.  The root uses the
         * large recvbuf as n blocks of sz bytes; each rank receives one block
         * into buf.  Non-root sendbuf is ignored by MPI_Scatter.
         */
        for (i = 0; i < WARMUP_ITERS; i++) {
            (void)MPIQ_Scatter(recvbuf, sz, MPIQ_BYTES, buf, sz, MPIQ_BYTES,
                               root, world);
        }
        (void)MPIQ_Barrier(world);
        for (i = 0; i < iters; i++) {
            double t0;
            (void)MPIQ_Barrier(world);
            t0 = now_us();
            rc = MPIQ_Scatter(recvbuf, sz, MPIQ_BYTES, buf, sz, MPIQ_BYTES,
                              root, world);
            samples[i] = now_us() - t0;
            if (rc != MPIQ_SUCCESS && rank == 0) {
                fprintf(stderr, "scatter failed: %s\n", MPIQ_Error_string(rc));
            }
        }
        (void)MPIQ_Barrier(world);
        report("scatter", sz, samples, iters, rank);
        free(samples);

        samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) {
            break;
        }
        for (i = 0; i < WARMUP_ITERS; i++) {
            (void)MPIQ_Gather(buf, sz, MPIQ_BYTES, recvbuf, sz, MPIQ_BYTES,
                              root, world);
        }
        (void)MPIQ_Barrier(world);
        for (i = 0; i < iters; i++) {
            double t0;
            memset(recvbuf, 0, sz * (size_t)size_n);
            (void)MPIQ_Barrier(world);
            t0 = now_us();
            rc = MPIQ_Gather(buf, sz, MPIQ_BYTES, recvbuf, sz, MPIQ_BYTES,
                             root, world);
            samples[i] = now_us() - t0;
            if (rc != MPIQ_SUCCESS && rank == 0) {
                fprintf(stderr, "gather failed: %s\n", MPIQ_Error_string(rc));
            }
        }
        (void)MPIQ_Barrier(world);
        report("gather", sz, samples, iters, rank);
        free(samples);

        samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) {
            break;
        }
        for (i = 0; i < WARMUP_ITERS; i++) {
            (void)MPIQ_Allgather(buf, sz, MPIQ_BYTES, recvbuf, sz,
                                 MPIQ_BYTES, world);
        }
        (void)MPIQ_Barrier(world);
        for (i = 0; i < iters; i++) {
            double t0;
            (void)MPIQ_Barrier(world);
            t0 = now_us();
            rc = MPIQ_Allgather(buf, sz, MPIQ_BYTES, recvbuf, sz,
                                MPIQ_BYTES, world);
            samples[i] = now_us() - t0;
            if (rc != MPIQ_SUCCESS && rank == 0) {
                fprintf(stderr, "allgather failed: %s\n",
                        MPIQ_Error_string(rc));
            }
        }
        (void)MPIQ_Barrier(world);
        report("allgather", sz, samples, iters, rank);
        free(samples);
    }

    {
        int iters = 200;
        double *samples = (double *)malloc((size_t)iters * sizeof(double));
        int i;
        if (samples != NULL) {
            for (i = 0; i < WARMUP_ITERS; i++) {
                (void)MPIQ_Barrier(world);
            }
            for (i = 0; i < iters; i++) {
                double t0;
                (void)MPIQ_Barrier(world);
                t0 = now_us();
                rc = MPIQ_Barrier(world);
                samples[i] = now_us() - t0;
                if (rc != MPIQ_SUCCESS && rank == 0) {
                    fprintf(stderr, "barrier failed: %s\n",
                            MPIQ_Error_string(rc));
                }
            }
            (void)MPIQ_Barrier(world);
            report("barrier", 0, samples, iters, rank);
            free(samples);
        }
    }

    free(buf);
    free(recvbuf);
    rc = MPIQ_Finalize();
    return rc == MPIQ_SUCCESS ? 0 : 1;
}
