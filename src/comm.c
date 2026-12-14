/*
 * MPI-Q communicators and hybrid rank resolution.
 *
 * Each MPI-Q communicator owns an MPI_Comm duplicate plus a participant table
 * recording, for every communicator-local index, whether the participant is
 * classical or quantum and its qrank.  The table is constructed with one
 * collective exchange and is immutable afterwards.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <stdlib.h>
#include <string.h>

static void comm_free_storage(MPIQ_Comm *comm)
{
    if (comm == NULL) {
        return;
    }
    free(comm->kinds);
    free(comm->qranks);
    free(comm);
}

int mpiq_comm_wrap(MPI_Comm mpi, int is_world, int local_kind,
                   int local_qrank, MPIQ_Comm **out)
{
    MPIQ_Comm *comm;
    int *pairs = NULL;
    int *local_pair = NULL;
    int rc;
    int valid = 1;
    int i;
    int j;
    int rank;
    int size;

    if (out == NULL || mpi == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "invalid communicator to wrap");
    }
    *out = NULL;
    rc = MPI_Comm_rank(mpi, &rank);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_rank");
    }
    rc = MPI_Comm_size(mpi, &size);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_size");
    }
    if (size <= 0 || rank < 0 || rank >= size) {
        return mpiq_set_error(MPIQ_ERR_PROTOCOL,
                              "invalid MPI communicator geometry");
    }
    comm = (MPIQ_Comm *)calloc(1, sizeof(*comm));
    if (comm == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
    }
    comm->mpi = mpi;
    comm->rank = rank;
    comm->size = size;
    comm->is_world = is_world;
    atomic_init(&comm->refcount, 1);
    comm->kinds = (int *)calloc((size_t)size, sizeof(int));
    comm->qranks = (int *)calloc((size_t)size, sizeof(int));
    pairs = (int *)calloc((size_t)size * 2u, sizeof(int));
    if (comm->kinds == NULL || comm->qranks == NULL || pairs == NULL) {
        free(pairs);
        comm_free_storage(comm);
        return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
    }
    local_pair = pairs + (size_t)rank * 2u;
    local_pair[0] = local_kind;
    local_pair[1] = local_qrank;
    rc = MPI_Allgather(local_pair, 2, MPI_INT, pairs, 2, MPI_INT, mpi);
    if (rc != MPI_SUCCESS) {
        free(pairs);
        comm_free_storage(comm);
        return mpiq_set_mpi_error(rc, "MPI_Allgather(participant table)");
    }
    for (i = 0; i < size; i++) {
        int kind = pairs[(size_t)i * 2u];
        int qrank = pairs[(size_t)i * 2u + 1u];
        if (kind != MPIQ_RANK_CLASSICAL && kind != MPIQ_RANK_QUANTUM) {
            valid = 0;
        }
        if (kind == MPIQ_RANK_CLASSICAL && qrank != -1) {
            valid = 0;
        }
        if (kind == MPIQ_RANK_QUANTUM && qrank < 0) {
            valid = 0;
        }
        comm->kinds[i] = kind;
        comm->qranks[i] = qrank;
        if (kind == MPIQ_RANK_CLASSICAL) {
            comm->n_classical++;
        }
    }
    for (i = 0; i < size && valid; i++) {
        if (comm->kinds[i] != MPIQ_RANK_QUANTUM) {
            continue;
        }
        for (j = i + 1; j < size; j++) {
            if (comm->kinds[j] == MPIQ_RANK_QUANTUM &&
                comm->qranks[j] == comm->qranks[i]) {
                valid = 0;
                break;
            }
        }
    }
    {
        int global_valid = 0;
        int all_valid = 0;
        global_valid = valid ? 1 : 0;
        rc = MPI_Allreduce(&global_valid, &all_valid, 1, MPI_INT, MPI_MIN,
                           mpi);
        if (rc != MPI_SUCCESS) {
            free(pairs);
            comm_free_storage(comm);
            return mpiq_set_mpi_error(rc, "MPI_Allreduce(metadata check)");
        }
        valid = all_valid;
    }
    free(pairs);
    if (!valid) {
        comm_free_storage(comm);
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "inconsistent hybrid participant metadata across ranks");
    }
    (void)MPI_Comm_set_errhandler(mpi, MPI_ERRORS_RETURN);
    *out = comm;
    return MPIQ_SUCCESS;
}

void mpiq_comm_ref(MPIQ_Comm *comm)
{
    if (comm != NULL) {
        (void)atomic_fetch_add(&comm->refcount, 1);
    }
}

void mpiq_comm_release(MPIQ_Comm *comm)
{
    int old;

    if (comm == NULL) {
        return;
    }
    old = atomic_fetch_sub(&comm->refcount, 1);
    if (old != 1) {
        return;
    }
    if (comm->is_world) {
        return;
    }
    (void)MPI_Comm_free(&comm->mpi);
    comm_free_storage(comm);
}

int mpiq_comm_local_index(MPIQ_Comm *comm)
{
    return comm != NULL ? comm->rank : -1;
}

int mpiq_comm_index_rank(MPIQ_Comm *comm, int index, MPIQ_Rank *rank)
{
    if (comm == NULL || rank == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (index < 0 || index >= comm->size) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "communicator index %d is out of range", index);
    }
    rank->kind = (uint8_t)comm->kinds[index];
    rank->id = rank->kind == MPIQ_RANK_QUANTUM ? comm->qranks[index] : index;
    return MPIQ_SUCCESS;
}

int mpiq_comm_rank_from_local(MPIQ_Comm *comm, int local_index,
                              MPIQ_Rank *rank)
{
    return mpiq_comm_index_rank(comm, local_index, rank);
}

int mpiq_comm_resolve(MPIQ_Comm *comm, MPIQ_Rank rank, int *local_index)
{
    int i;

    if (comm == NULL || local_index == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (rank.kind == MPIQ_RANK_ANY) {
        *local_index = MPI_ANY_SOURCE;
        return MPIQ_SUCCESS;
    }
    if (rank.kind == MPIQ_RANK_QUANTUM) {
        for (i = 0; i < comm->size; i++) {
            if (comm->kinds[i] == MPIQ_RANK_QUANTUM &&
                comm->qranks[i] == rank.id) {
                *local_index = i;
                return MPIQ_SUCCESS;
            }
        }
        return mpiq_set_error(MPIQ_ERR_NOT_FOUND,
                              "quantum rank %d is not in the communicator",
                              rank.id);
    }
    if (rank.kind == MPIQ_RANK_CLASSICAL) {
        if (rank.id < 0 || rank.id >= comm->size ||
            comm->kinds[rank.id] != MPIQ_RANK_CLASSICAL) {
            return mpiq_set_error(MPIQ_ERR_NOT_FOUND,
                                  "classical rank %d is not in the communicator",
                                  rank.id);
        }
        *local_index = rank.id;
        return MPIQ_SUCCESS;
    }
    return mpiq_set_error(MPIQ_ERR_INVALID, "invalid rank kind %u",
                          (unsigned)rank.kind);
}

int MPIQ_Comm_rank(MPIQ_Comm *comm, int *rank)
{
    if (comm == NULL || rank == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    *rank = comm->rank;
    return MPIQ_SUCCESS;
}

int MPIQ_Comm_size(MPIQ_Comm *comm, int *size)
{
    if (comm == NULL || size == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    *size = comm->size;
    return MPIQ_SUCCESS;
}

int MPIQ_Comm_qrank(MPIQ_Comm *comm, int *qrank)
{
    if (comm == NULL || qrank == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (comm->kinds[comm->rank] == MPIQ_RANK_QUANTUM) {
        *qrank = comm->qranks[comm->rank];
    } else {
        *qrank = -1;
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Comm_index_to_rank(MPIQ_Comm *comm, int index, MPIQ_Rank *rank)
{
    return mpiq_comm_index_rank(comm, index, rank);
}

int MPIQ_Comm_split(MPIQ_Comm *comm, int color, int key, MPIQ_Comm **newcomm)
{
    MPI_Comm child = MPI_COMM_NULL;
    int rc;

    if (comm == NULL || newcomm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    *newcomm = NULL;
    rc = MPI_Comm_split(comm->mpi, color < 0 ? MPI_UNDEFINED : color, key,
                        &child);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_split");
    }
    if (child == MPI_COMM_NULL) {
        return MPIQ_SUCCESS;
    }
    rc = mpiq_comm_wrap(child, 0, comm->kinds[comm->rank],
                        comm->qranks[comm->rank], newcomm);
    if (rc != MPIQ_SUCCESS) {
        (void)MPI_Comm_free(&child);
        return rc;
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Comm_create_group(MPIQ_Comm *comm, const int *comm_ranks, int n,
                           MPIQ_Comm **newcomm)
{
    MPI_Group parent_group = MPI_GROUP_NULL;
    MPI_Group new_group = MPI_GROUP_NULL;
    MPI_Comm child = MPI_COMM_NULL;
    int *seen = NULL;
    int local;
    int contains = 0;
    int i;
    int rc;

    if (comm == NULL || newcomm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    *newcomm = NULL;
    if (comm_ranks == NULL || n <= 0) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "communicator group must be non-empty");
    }
    seen = (int *)calloc((size_t)comm->size, sizeof(int));
    if (seen == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
    }
    for (i = 0; i < n; i++) {
        int r = comm_ranks[i];
        if (r < 0 || r >= comm->size || seen[r]) {
            free(seen);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "communicator group has an invalid or duplicate rank");
        }
        seen[r] = 1;
        if (r == comm->rank) {
            contains = 1;
        }
    }
    free(seen);
    if (!contains) {
        return MPIQ_SUCCESS;
    }
    rc = MPI_Comm_group(comm->mpi, &parent_group);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_group");
    }
    rc = MPI_Group_incl(parent_group, n, comm_ranks, &new_group);
    if (rc != MPI_SUCCESS) {
        (void)MPI_Group_free(&parent_group);
        return mpiq_set_mpi_error(rc, "MPI_Group_incl");
    }
    local = comm->rank;
    (void)local;
    rc = MPI_Comm_create_group(comm->mpi, new_group, 0, &child);
    (void)MPI_Group_free(&new_group);
    (void)MPI_Group_free(&parent_group);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_create_group");
    }
    if (child == MPI_COMM_NULL) {
        return MPIQ_SUCCESS;
    }
    rc = mpiq_comm_wrap(child, 0, comm->kinds[comm->rank],
                        comm->qranks[comm->rank], newcomm);
    if (rc != MPIQ_SUCCESS) {
        (void)MPI_Comm_free(&child);
        return rc;
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Comm_free(MPIQ_Comm *comm)
{
    if (comm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (comm->is_world) {
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "the world communicator is owned by MPI-Q");
    }
    mpiq_comm_release(comm);
    return MPIQ_SUCCESS;
}

MPI_Comm MPIQ_Comm_mpi(MPIQ_Comm *comm)
{
    return comm != NULL ? comm->mpi : MPI_COMM_NULL;
}
