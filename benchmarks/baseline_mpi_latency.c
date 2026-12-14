/*
 * OpenMPI point-to-point baseline for the MPI-Q communication benchmark.
 * Rank 0 sends a payload to rank 1 and rank 1 echoes it.  The same payload
 * sizes and sample counts as benchmarks/bench_latency.c are used.
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
    if (size <= 64) return 2000;
    if (size <= 4096) return 500;
    return 200;
}

int main(int argc, char **argv)
{
    static const size_t sizes[] = {
        8, 64, 256, 1024, 4096, 16384, 65536, 262144, 1048576
    };
    int rank, size_n;
    unsigned char *sendbuf, *recvbuf;
    size_t si;
    size_t max_size = sizes[sizeof(sizes) / sizeof(sizes[0]) - 1];

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size_n);
    if (size_n != 2) {
        if (rank == 0) fprintf(stderr, "latency baseline needs 2 ranks\n");
        MPI_Finalize();
        return 1;
    }
    sendbuf = (unsigned char *)malloc(max_size);
    recvbuf = (unsigned char *)malloc(max_size);
    if (sendbuf == NULL || recvbuf == NULL) {
        MPI_Finalize();
        return 1;
    }
    memset(sendbuf, 0x5A, max_size);
    for (si = 0; si < sizeof(sizes) / sizeof(sizes[0]); si++) {
        size_t sz = sizes[si];
        int iters = iterations_for(sz);
        int i;
        double *rtts = (double *)malloc((size_t)iters * sizeof(double));
        if (rtts == NULL) break;
        for (i = 0; i < 20; i++) {
            if (rank == 0) {
                MPI_Send(sendbuf, (int)sz, MPI_BYTE, 1, TAG_REQ,
                         MPI_COMM_WORLD);
                MPI_Recv(recvbuf, (int)sz, MPI_BYTE, 1, TAG_REP,
                         MPI_COMM_WORLD, MPI_STATUS_IGNORE);
            } else {
                MPI_Recv(recvbuf, (int)sz, MPI_BYTE, 0, TAG_REQ,
                         MPI_COMM_WORLD, MPI_STATUS_IGNORE);
                MPI_Send(recvbuf, (int)sz, MPI_BYTE, 0, TAG_REP,
                         MPI_COMM_WORLD);
            }
        }
        MPI_Barrier(MPI_COMM_WORLD);
        for (i = 0; i < iters; i++) {
            if (rank == 0) {
                double t0 = now_us();
                MPI_Send(sendbuf, (int)sz, MPI_BYTE, 1, TAG_REQ,
                         MPI_COMM_WORLD);
                MPI_Recv(recvbuf, (int)sz, MPI_BYTE, 1, TAG_REP,
                         MPI_COMM_WORLD, MPI_STATUS_IGNORE);
                rtts[i] = now_us() - t0;
            } else {
                MPI_Recv(recvbuf, (int)sz, MPI_BYTE, 0, TAG_REQ,
                         MPI_COMM_WORLD, MPI_STATUS_IGNORE);
                MPI_Send(recvbuf, (int)sz, MPI_BYTE, 0, TAG_REP,
                         MPI_COMM_WORLD);
                rtts[i] = 0.0;
            }
        }
        MPI_Barrier(MPI_COMM_WORLD);
        if (rank == 0) {
            qsort(rtts, (size_t)iters, sizeof(double), cmp_double);
            printf("%zu,%.3f,%.3f,%.3f\n", sz, rtts[iters / 2],
                   rtts[(int)((double)iters * 0.99)], rtts[iters - 1]);
        }
        free(rtts);
    }
    free(sendbuf);
    free(recvbuf);
    MPI_Finalize();
    return 0;
}
