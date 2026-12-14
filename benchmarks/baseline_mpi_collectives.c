/*
 * OpenMPI collective baseline for the MPI-Q collective benchmark.
 * Each operation-size pair uses 10 warm-ups and 200 measured operations.
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
    if (rank != 0) return;
    qsort(samples, (size_t)n, sizeof(double), cmp_double);
    printf("%s,%zu,%.3f,%.3f,%.3f\n", op, size, samples[n / 2],
           samples[(int)((double)n * 0.99)], samples[n - 1]);
}

int main(int argc, char **argv)
{
    static const size_t sizes[] = {
        8, 64, 256, 1024, 4096, 16384, 65536
    };
    int rank, size_n;
    unsigned char *buf, *recvbuf;
    size_t si;
    size_t max_size = sizes[sizeof(sizes) / sizeof(sizes[0]) - 1];

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size_n);
    buf = (unsigned char *)malloc(max_size);
    recvbuf = (unsigned char *)malloc(max_size * (size_t)size_n);
    if (buf == NULL || recvbuf == NULL) {
        MPI_Finalize();
        return 1;
    }
    memset(buf, 0x33, max_size);

    for (si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
        size_t sz = sizes[si];
        int iters = 200;
        int i;
        double *samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) break;

        for (i = 0; i < WARMUP_ITERS; i++)
            MPI_Bcast(buf, (int)sz, MPI_BYTE, 0, MPI_COMM_WORLD);
        MPI_Barrier(MPI_COMM_WORLD);
        for (i = 0; i < iters; i++) {
            double t0;
            MPI_Barrier(MPI_COMM_WORLD);
            t0 = now_us();
            MPI_Bcast(buf, (int)sz, MPI_BYTE, 0, MPI_COMM_WORLD);
            samples[i] = now_us() - t0;
        }
        MPI_Barrier(MPI_COMM_WORLD);
        report("bcast", sz, samples, iters, rank);
        free(samples);

        samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) break;
        for (i = 0; i < WARMUP_ITERS; i++)
            MPI_Scatter(recvbuf, (int)sz, MPI_BYTE, buf, (int)sz, MPI_BYTE,
                        0, MPI_COMM_WORLD);
        MPI_Barrier(MPI_COMM_WORLD);
        for (i = 0; i < iters; i++) {
            double t0;
            MPI_Barrier(MPI_COMM_WORLD);
            t0 = now_us();
            MPI_Scatter(recvbuf, (int)sz, MPI_BYTE, buf, (int)sz, MPI_BYTE,
                        0, MPI_COMM_WORLD);
            samples[i] = now_us() - t0;
        }
        MPI_Barrier(MPI_COMM_WORLD);
        report("scatter", sz, samples, iters, rank);
        free(samples);

        samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) break;
        for (i = 0; i < WARMUP_ITERS; i++)
            MPI_Gather(buf, (int)sz, MPI_BYTE, recvbuf, (int)sz, MPI_BYTE,
                       0, MPI_COMM_WORLD);
        MPI_Barrier(MPI_COMM_WORLD);
        for (i = 0; i < iters; i++) {
            double t0;
            memset(recvbuf, 0, sz * (size_t)size_n);
            MPI_Barrier(MPI_COMM_WORLD);
            t0 = now_us();
            MPI_Gather(buf, (int)sz, MPI_BYTE, recvbuf, (int)sz, MPI_BYTE,
                       0, MPI_COMM_WORLD);
            samples[i] = now_us() - t0;
        }
        MPI_Barrier(MPI_COMM_WORLD);
        report("gather", sz, samples, iters, rank);
        free(samples);

        samples = (double *)malloc((size_t)iters * sizeof(double));
        if (samples == NULL) break;
        for (i = 0; i < WARMUP_ITERS; i++)
            MPI_Allgather(buf, (int)sz, MPI_BYTE, recvbuf, (int)sz,
                          MPI_BYTE, MPI_COMM_WORLD);
        MPI_Barrier(MPI_COMM_WORLD);
        for (i = 0; i < iters; i++) {
            double t0;
            MPI_Barrier(MPI_COMM_WORLD);
            t0 = now_us();
            MPI_Allgather(buf, (int)sz, MPI_BYTE, recvbuf, (int)sz,
                          MPI_BYTE, MPI_COMM_WORLD);
            samples[i] = now_us() - t0;
        }
        MPI_Barrier(MPI_COMM_WORLD);
        report("allgather", sz, samples, iters, rank);
        free(samples);
    }

    {
        int iters = 200;
        double *samples = (double *)malloc((size_t)iters * sizeof(double));
        int i;
        if (samples != NULL) {
            for (i = 0; i < WARMUP_ITERS; i++) MPI_Barrier(MPI_COMM_WORLD);
            for (i = 0; i < iters; i++) {
                double t0;
                MPI_Barrier(MPI_COMM_WORLD);
                t0 = now_us();
                MPI_Barrier(MPI_COMM_WORLD);
                samples[i] = now_us() - t0;
            }
            MPI_Barrier(MPI_COMM_WORLD);
            report("barrier", 0, samples, iters, rank);
            free(samples);
        }
    }

    free(buf);
    free(recvbuf);
    MPI_Finalize();
    return 0;
}
