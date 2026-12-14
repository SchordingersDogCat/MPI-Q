/*
 * MPI-Q collective operations.
 *
 * Collectives are collective over the hybrid communicator; every member must
 * call them.  Typed and opaque payloads are converted to the corresponding
 * MPI datatype, and roots are specified with hybrid MPIQ_Rank identifiers.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <limits.h>

static int collective_type(MPIQ_Datatype dtype, size_t count,
                           MPI_Datatype *mpi_type, const char *what)
{
    size_t unit = 0;
    int rc = mpiq_datatype_to_mpi(dtype, mpi_type, &unit);

    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "%s has an invalid data type", what);
    }
    return mpiq_check_count(count, unit);
}

static int collective_root(MPIQ_Comm *comm, MPIQ_Rank root, int *index)
{
    if (comm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (root.kind == MPIQ_RANK_ANY) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "MPIQ_ANY_SOURCE is not a valid collective root");
    }
    return mpiq_comm_resolve(comm, root, index);
}

int MPIQ_Bcast(void *buf, size_t count, MPIQ_Datatype dtype,
               MPIQ_Rank root, MPIQ_Comm *comm)
{
    MPI_Datatype mpi_type;
    int root_index = MPI_PROC_NULL;
    int rc;

    rc = collective_type(dtype, count, &mpi_type, "broadcast");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = collective_root(comm, root, &root_index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (comm->mpi == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    rc = MPI_Bcast(buf, (int)count, mpi_type, root_index, comm->mpi);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Bcast");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Scatter(const void *sendbuf, size_t sendcount, MPIQ_Datatype sendtype,
                 void *recvbuf, size_t recvcount, MPIQ_Datatype recvtype,
                 MPIQ_Rank root, MPIQ_Comm *comm)
{
    MPI_Datatype mpi_sendtype;
    MPI_Datatype mpi_recvtype;
    int root_index = MPI_PROC_NULL;
    int rc;

    rc = collective_type(sendtype, sendcount, &mpi_sendtype, "scatter send");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = collective_type(recvtype, recvcount, &mpi_recvtype, "scatter receive");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = collective_root(comm, root, &root_index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = MPI_Scatter(sendbuf, (int)sendcount, mpi_sendtype,
                     recvbuf, (int)recvcount, mpi_recvtype,
                     root_index, comm->mpi);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Scatter");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Gather(const void *sendbuf, size_t sendcount, MPIQ_Datatype sendtype,
                void *recvbuf, size_t recvcount, MPIQ_Datatype recvtype,
                MPIQ_Rank root, MPIQ_Comm *comm)
{
    MPI_Datatype mpi_sendtype;
    MPI_Datatype mpi_recvtype;
    int root_index = MPI_PROC_NULL;
    int rc;

    rc = collective_type(sendtype, sendcount, &mpi_sendtype, "gather send");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = collective_type(recvtype, recvcount, &mpi_recvtype, "gather receive");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = collective_root(comm, root, &root_index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = MPI_Gather(sendbuf, (int)sendcount, mpi_sendtype,
                    recvbuf, (int)recvcount, mpi_recvtype,
                    root_index, comm->mpi);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Gather");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Allgather(const void *sendbuf, size_t sendcount,
                   MPIQ_Datatype sendtype, void *recvbuf,
                   size_t recvcount, MPIQ_Datatype recvtype,
                   MPIQ_Comm *comm)
{
    MPI_Datatype mpi_sendtype;
    MPI_Datatype mpi_recvtype;
    int rc;

    if (comm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    rc = collective_type(sendtype, sendcount, &mpi_sendtype,
                         "allgather send");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = collective_type(recvtype, recvcount, &mpi_recvtype,
                         "allgather receive");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = MPI_Allgather(sendbuf, (int)sendcount, mpi_sendtype,
                       recvbuf, (int)recvcount, mpi_recvtype, comm->mpi);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Allgather");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Barrier(MPIQ_Comm *comm)
{
    int rc;

    if (comm == NULL || comm->mpi == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    rc = MPI_Barrier(comm->mpi);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Barrier");
    }
    return MPIQ_SUCCESS;
}
