/*
 * MPI-Q multi-process integration test: point-to-point, collectives,
 * nonblocking requests, barrier, and communicator split.
 *
 * Run through scripts/launch.py with a multi-rank configuration.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mpiq/mpiq.h"

static int failures = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "rank %d FAIL: %s (%s:%d)\n", rank, msg, __FILE__,  \
                    __LINE__);                                                  \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static MPIQ_Rank rank_of(MPIQ_Comm *comm, int index)
{
    MPIQ_Rank r = MPIQ_CLASSICAL_RANK(-1);
    (void)MPIQ_Comm_index_to_rank(comm, index, &r);
    return r;
}

int main(int argc, char **argv)
{
    MPIQ_Comm *world;
    MPIQ_Comm *sub = NULL;
    int rank = -1;
    int size = -1;
    int rc;
    MPIQ_Rank root;
    int i;

    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "MPIQ_Init failed: %s (%s)\n",
                MPIQ_Error_string(rc), MPIQ_Get_error_detail());
        return 1;
    }
    world = MPIQ_Comm_world();
    (void)MPIQ_Comm_rank(world, &rank);
    (void)MPIQ_Comm_size(world, &size);
    CHECK(size == 4, "configured world size is 4");
    root = rank_of(world, 0);

    CHECK(MPIQ_Barrier(world) == MPIQ_SUCCESS, "initial barrier");

    /* Broadcast. */
    {
        int value = (rank == 0) ? 12345 : 0;
        rc = MPIQ_Bcast(&value, 1, MPIQ_INT32, root, world);
        CHECK(rc == MPIQ_SUCCESS, "bcast succeeds");
        CHECK(value == 12345, "bcast value");
    }

    /* Scatter. */
    {
        int sendbuf[4] = {100, 101, 102, 103};
        int recv = -1;
        rc = MPIQ_Scatter(sendbuf, 1, MPIQ_INT32, &recv, 1, MPIQ_INT32,
                          root, world);
        CHECK(rc == MPIQ_SUCCESS, "scatter succeeds");
        CHECK(recv == 100 + rank, "scatter value");
    }

    /* Gather. */
    {
        int sendval = 500 + rank;
        int recvbuf[4] = {0, 0, 0, 0};
        rc = MPIQ_Gather(&sendval, 1, MPIQ_INT32, recvbuf, 1, MPIQ_INT32,
                         root, world);
        CHECK(rc == MPIQ_SUCCESS, "gather succeeds");
        if (rank == 0) {
            for (i = 0; i < 4; i++) {
                CHECK(recvbuf[i] == 500 + i, "gather value");
            }
        }
    }

    /* Allgather. */
    {
        int sendval = 900 + rank;
        int recvbuf[4] = {0, 0, 0, 0};
        rc = MPIQ_Allgather(&sendval, 1, MPIQ_INT32, recvbuf, 1,
                            MPIQ_INT32, world);
        CHECK(rc == MPIQ_SUCCESS, "allgather succeeds");
        for (i = 0; i < 4; i++) {
            CHECK(recvbuf[i] == 900 + i, "allgather value");
        }
    }

    /* Root at index 2: verifies non-zero-root tree/linear paths. */
    {
        MPIQ_Rank root2 = rank_of(world, 2);
        int value = (rank == 2) ? 54321 : 0;
        int sendbuf[4] = {200, 201, 202, 203};
        int recv = -1;
        int sendval = 700 + rank;
        int recvbuf[4] = {0, 0, 0, 0};
        rc = MPIQ_Bcast(&value, 1, MPIQ_INT32, root2, world);
        CHECK(rc == MPIQ_SUCCESS, "bcast root2 succeeds");
        CHECK(value == 54321, "bcast root2 value");
        rc = MPIQ_Scatter(sendbuf, 1, MPIQ_INT32, &recv, 1, MPIQ_INT32,
                          root2, world);
        CHECK(rc == MPIQ_SUCCESS, "scatter root2 succeeds");
        CHECK(recv == 200 + rank, "scatter root2 value");
        rc = MPIQ_Gather(&sendval, 1, MPIQ_INT32, recvbuf, 1, MPIQ_INT32,
                         root2, world);
        CHECK(rc == MPIQ_SUCCESS, "gather root2 succeeds");
        if (rank == 2) {
            for (i = 0; i < 4; i++) {
                CHECK(recvbuf[i] == 700 + i, "gather root2 value");
            }
        }
    }

    /* Self send and wildcard receive. */
    {
        int sendval = 42;
        int recvval = 0;
        MPIQ_Status st;
        MPIQ_Rank self = rank_of(world, rank);
        rc = MPIQ_Send(&sendval, 1, MPIQ_INT32, self, 88, world);
        CHECK(rc == MPIQ_SUCCESS, "self send succeeds");
        rc = MPIQ_Recv(&recvval, 1, MPIQ_INT32, MPIQ_ANY_SOURCE,
                       MPIQ_ANY_TAG, world, &st);
        CHECK(rc == MPIQ_SUCCESS, "wildcard receive succeeds");
        CHECK(recvval == 42, "self send value");
        CHECK(st.source_kind == (int)self.kind && st.source_id == self.id,
              "wildcard status source");
    }
    /* All ranks must finish the wildcard test before any rank can start
     * sending the next test's user messages. */
    CHECK(MPIQ_Barrier(world) == MPIQ_SUCCESS, "barrier after self test");

    /* Nonblocking ring with Waitall. */
    {
        MPIQ_Request *send_req = NULL;
        MPIQ_Request *recv_req = NULL;
        MPIQ_Request *reqs[2] = {NULL, NULL};
        MPIQ_Status sts[2];
        int sendval = rank * 7;
        int recvval = -1;
        int next = (rank + 1) % size;
        int prev = (rank - 1 + size) % size;

        rc = MPIQ_Irecv(&recvval, 1, MPIQ_INT32, rank_of(world, prev), 77,
                        world, &recv_req);
        CHECK(rc == MPIQ_SUCCESS, "irecv succeeds");
        rc = MPIQ_Isend(&sendval, 1, MPIQ_INT32, rank_of(world, next), 77,
                        world, &send_req);
        CHECK(rc == MPIQ_SUCCESS, "isend succeeds");
        reqs[0] = send_req;
        reqs[1] = recv_req;
        if (send_req != NULL && recv_req != NULL) {
            rc = MPIQ_Waitall(2, reqs, sts);
            CHECK(rc == MPIQ_SUCCESS, "waitall succeeds");
            CHECK(sts[0].error == MPIQ_SUCCESS && sts[1].error == MPIQ_SUCCESS,
                  "waitall statuses");
            CHECK(recvval == prev * 7, "ring value");
            CHECK(MPIQ_Request_free(send_req) == MPIQ_SUCCESS,
                  "free send request");
            CHECK(MPIQ_Request_free(recv_req) == MPIQ_SUCCESS,
                  "free receive request");
        }
    }

    /* Communicator split by parity. */
    {
        int color = rank % 2;
        int key = rank;
        int sub_rank = -1;
        int sub_size = -1;
        int qrank_before = -2;
        int qrank_after = -2;
        CHECK(MPIQ_Comm_qrank(world, &qrank_before) == MPIQ_SUCCESS,
              "world qrank");
        rc = MPIQ_Comm_split(world, color, key, &sub);
        CHECK(rc == MPIQ_SUCCESS, "split succeeds");
        if (sub != NULL) {
            (void)MPIQ_Comm_rank(sub, &sub_rank);
            (void)MPIQ_Comm_size(sub, &sub_size);
            (void)MPIQ_Comm_qrank(sub, &qrank_after);
            CHECK(sub_size == 2, "split size");
            CHECK(sub_rank == rank / 2, "split local rank");
            CHECK(qrank_after == qrank_before, "qrank stable after split");
            CHECK(MPIQ_Barrier(sub) == MPIQ_SUCCESS, "split barrier");
            CHECK(MPIQ_Comm_free(sub) == MPIQ_SUCCESS, "free subcomm");
        }
    }

    /* Split with an excluded rank (negative color). */
    {
        int color2 = (rank == 0) ? -1 : 0;
        MPIQ_Comm *sub2 = NULL;
        rc = MPIQ_Comm_split(world, color2, rank, &sub2);
        CHECK(rc == MPIQ_SUCCESS, "split with undefined color succeeds");
        if (rank == 0) {
            CHECK(sub2 == NULL, "excluded rank gets no communicator");
        } else if (sub2 != NULL) {
            int sub2_size = -1;
            (void)MPIQ_Comm_size(sub2, &sub2_size);
            CHECK(sub2_size == 3, "excluded split size");
            CHECK(MPIQ_Barrier(sub2) == MPIQ_SUCCESS,
                  "excluded split barrier");
            CHECK(MPIQ_Comm_free(sub2) == MPIQ_SUCCESS,
                  "free excluded split comm");
        }
    }

    /* Explicit local communicator groups. */
    {
        int group[2] = {(rank / 2) * 2, (rank / 2) * 2 + 1};
        MPIQ_Comm *gcomm = NULL;
        int gsize = -1;
        int qrank_before = -2;
        int qrank_after = -2;
        (void)MPIQ_Comm_qrank(world, &qrank_before);
        rc = MPIQ_Comm_create_group(world, group, 2, &gcomm);
        CHECK(rc == MPIQ_SUCCESS, "create_group succeeds");
        if (gcomm != NULL) {
            (void)MPIQ_Comm_size(gcomm, &gsize);
            (void)MPIQ_Comm_qrank(gcomm, &qrank_after);
            CHECK(gsize == 2, "group size");
            CHECK(qrank_after == qrank_before, "qrank stable after group");
            CHECK(MPIQ_Barrier(gcomm) == MPIQ_SUCCESS, "group barrier");
            CHECK(MPIQ_Comm_free(gcomm) == MPIQ_SUCCESS, "free group comm");
        }
    }

    CHECK(MPIQ_Barrier(world) == MPIQ_SUCCESS, "final barrier");
    rc = MPIQ_Finalize();
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "rank %d finalize failed: %s\n", rank,
                MPIQ_Error_string(rc));
        failures++;
    }
    if (failures == 0) {
        printf("rank %d: all collective checks passed\n", rank);
    }
    return failures == 0 ? 0 : 1;
}
