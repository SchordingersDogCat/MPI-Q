/*
 * MPI-Q point-to-point communication and nonblocking requests.
 *
 * Blocking, nonblocking, and wildcard receive semantics are MPI semantics;
 * the hybrid layer only resolves MPIQ_Rank values to communicator-local MPI
 * ranks and translates MPI status back to hybrid source identifiers.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static int prepare_datatype(MPIQ_Datatype dtype, size_t count,
                            MPI_Datatype *mpi_type, size_t *unit_size,
                            const char *what)
{
    int rc = mpiq_datatype_to_mpi(dtype, mpi_type, unit_size);
    if (rc != MPIQ_SUCCESS) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "%s has an invalid data type", what);
    }
    return mpiq_check_count(count, *unit_size);
}

static int resolve_destination(MPIQ_Comm *comm, MPIQ_Rank dest, int *index)
{
    int rc;

    if (comm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (dest.kind == MPIQ_RANK_ANY) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "MPIQ_ANY_SOURCE is not valid as a destination");
    }
    rc = mpiq_comm_resolve(comm, dest, index);
    return rc;
}

static int resolve_source(MPIQ_Comm *comm, MPIQ_Rank src, int *index)
{
    if (comm == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    if (src.kind == MPIQ_RANK_ANY) {
        *index = MPI_ANY_SOURCE;
        return MPIQ_SUCCESS;
    }
    return mpiq_comm_resolve(comm, src, index);
}

static void request_send_status(MPIQ_Request *req)
{
    memset(&req->status, 0, sizeof(req->status));
    req->status.error = MPIQ_SUCCESS;
    req->status.source_kind = MPIQ_RANK_ANY;
    req->status.source_id = -1;
    req->status.tag = req->tag;
    req->status.count = req->count;
}

static int request_complete(MPIQ_Request *req, const MPI_Status *mpi_status,
                            int mpi_rc, const char *where)
{
    int rc;

    if (req->kind == 0) {
        request_send_status(req);
        req->state = 1;
        req->error = MPIQ_SUCCESS;
        req->mpi = MPI_REQUEST_NULL;
        if (mpi_rc != MPI_SUCCESS) {
            int cls = MPI_SUCCESS;
            (void)MPI_Error_class(mpi_rc, &cls);
            if (cls == MPI_ERR_TRUNCATE) {
                req->error = mpiq_set_error(MPIQ_ERR_OVERFLOW,
                                            "%s: message truncated", where);
            } else {
                req->error = mpiq_set_mpi_error(mpi_rc, where);
            }
            req->state = 2;
        }
        return req->error;
    }
    rc = mpiq_status_from_mpi(req->comm, mpi_status, req->dtype,
                              &req->status);
    if (rc != MPIQ_SUCCESS) {
        req->state = 2;
        req->error = rc;
        req->mpi = MPI_REQUEST_NULL;
        return rc;
    }
    if (mpi_rc != MPI_SUCCESS) {
        int cls = MPI_SUCCESS;
        int status_rc = mpi_rc;
        (void)MPI_Error_class(status_rc, &cls);
        if (cls == MPI_ERR_TRUNCATE) {
            req->error = mpiq_set_error(MPIQ_ERR_OVERFLOW,
                                        "%s: receive buffer too small", where);
        } else {
            req->error = mpiq_set_mpi_error(status_rc, where);
        }
        req->state = 2;
        req->status.error = req->error;
        req->mpi = MPI_REQUEST_NULL;
        return req->error;
    }
    req->error = MPIQ_SUCCESS;
    req->state = 1;
    req->status.error = MPIQ_SUCCESS;
    req->mpi = MPI_REQUEST_NULL;
    return MPIQ_SUCCESS;
}

int MPIQ_Send(const void *buf, size_t count, MPIQ_Datatype dtype,
              MPIQ_Rank dest, int tag, MPIQ_Comm *comm)
{
    MPI_Datatype mpi_type;
    size_t unit = 0;
    int index = MPI_PROC_NULL;
    int rc;

    rc = prepare_datatype(dtype, count, &mpi_type, &unit, "send");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    (void)unit;
    rc = mpiq_check_tag(tag, 0);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = resolve_destination(comm, dest, &index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (comm == NULL || comm->mpi == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    rc = MPI_Send(buf, (int)count, mpi_type, index, tag, comm->mpi);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Send");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Recv(void *buf, size_t count, MPIQ_Datatype dtype,
              MPIQ_Rank src, int tag, MPIQ_Comm *comm, MPIQ_Status *status)
{
    MPI_Datatype mpi_type;
    MPI_Status mpi_status;
    size_t unit = 0;
    int index = MPI_PROC_NULL;
    int rc;

    rc = prepare_datatype(dtype, count, &mpi_type, &unit, "receive");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    (void)unit;
    rc = mpiq_check_tag(tag, 1);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = resolve_source(comm, src, &index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (comm == NULL || comm->mpi == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid communicator");
    }
    rc = MPI_Recv(buf, (int)count, mpi_type, index,
                  tag == MPIQ_ANY_TAG ? MPI_ANY_TAG : tag, comm->mpi,
                  &mpi_status);
    if (rc != MPI_SUCCESS) {
        int cls = MPI_SUCCESS;
        (void)MPI_Error_class(rc, &cls);
        if (cls == MPI_ERR_TRUNCATE) {
            return mpiq_set_error(MPIQ_ERR_OVERFLOW,
                                  "receive buffer too small for incoming message");
        }
        return mpiq_set_mpi_error(rc, "MPI_Recv");
    }
    if (status != NULL) {
        rc = mpiq_status_from_mpi(comm, &mpi_status, dtype, status);
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }
    return MPIQ_SUCCESS;
}

static int request_create(MPIQ_Comm *comm, MPIQ_Datatype dtype, size_t count,
                          int tag, int kind, MPIQ_Request **out)
{
    MPIQ_Request *req;

    *out = NULL;
    req = (MPIQ_Request *)calloc(1, sizeof(*req));
    if (req == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
    }
    req->mpi = MPI_REQUEST_NULL;
    req->kind = kind;
    req->tag = tag;
    req->count = count;
    req->dtype = dtype;
    req->capacity = count;
    req->comm = comm;
    mpiq_comm_ref(comm);
    if (kind == 0) {
        request_send_status(req);
    } else {
        memset(&req->status, 0, sizeof(req->status));
        req->status.error = MPIQ_SUCCESS;
        req->status.source_kind = MPIQ_RANK_ANY;
        req->status.source_id = -1;
        req->status.tag = tag;
    }
    *out = req;
    return MPIQ_SUCCESS;
}

static void request_abandon(MPIQ_Request *req)
{
    if (req == NULL) {
        return;
    }
    mpiq_comm_release(req->comm);
    free(req);
}

int MPIQ_Isend(const void *buf, size_t count, MPIQ_Datatype dtype,
               MPIQ_Rank dest, int tag, MPIQ_Comm *comm, MPIQ_Request **req)
{
    MPI_Datatype mpi_type;
    size_t unit = 0;
    int index = MPI_PROC_NULL;
    int rc;

    if (req == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "request pointer is NULL");
    }
    *req = NULL;
    rc = prepare_datatype(dtype, count, &mpi_type, &unit, "nonblocking send");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    (void)unit;
    rc = mpiq_check_tag(tag, 0);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = resolve_destination(comm, dest, &index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = request_create(comm, dtype, count, tag, 0, req);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = MPI_Isend(buf, (int)count, mpi_type, index, tag, comm->mpi,
                   &(*req)->mpi);
    if (rc != MPI_SUCCESS) {
        request_abandon(*req);
        *req = NULL;
        return mpiq_set_mpi_error(rc, "MPI_Isend");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Irecv(void *buf, size_t count, MPIQ_Datatype dtype,
               MPIQ_Rank src, int tag, MPIQ_Comm *comm, MPIQ_Request **req)
{
    MPI_Datatype mpi_type;
    size_t unit = 0;
    int index = MPI_PROC_NULL;
    int rc;

    if (req == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "request pointer is NULL");
    }
    *req = NULL;
    rc = prepare_datatype(dtype, count, &mpi_type, &unit, "nonblocking receive");
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    (void)unit;
    rc = mpiq_check_tag(tag, 1);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = resolve_source(comm, src, &index);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = request_create(comm, dtype, count, tag, 1, req);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = MPI_Irecv(buf, (int)count, mpi_type, index,
                   tag == MPIQ_ANY_TAG ? MPI_ANY_TAG : tag, comm->mpi,
                   &(*req)->mpi);
    if (rc != MPI_SUCCESS) {
        request_abandon(*req);
        *req = NULL;
        return mpiq_set_mpi_error(rc, "MPI_Irecv");
    }
    return MPIQ_SUCCESS;
}

int MPIQ_Wait(MPIQ_Request *req, MPIQ_Status *status)
{
    MPI_Status mpi_status;
    int rc;

    if (req == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "request is NULL");
    }
    if (req->state == 0) {
        rc = MPI_Wait(&req->mpi, &mpi_status);
        rc = request_complete(req, &mpi_status, rc, "MPI_Wait");
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }
    if (status != NULL) {
        *status = req->status;
    }
    return req->error;
}

int MPIQ_Test(MPIQ_Request *req, int *completed, MPIQ_Status *status)
{
    MPI_Status mpi_status;
    int flag = 0;
    int rc;

    if (req == NULL || completed == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid request");
    }
    *completed = 0;
    if (req->state == 0) {
        rc = MPI_Test(&req->mpi, &flag, &mpi_status);
        if (rc != MPI_SUCCESS) {
            req->state = 2;
            req->error = mpiq_set_mpi_error(rc, "MPI_Test");
            return req->error;
        }
        if (flag) {
            rc = request_complete(req, &mpi_status, MPI_SUCCESS, "MPI_Test");
            *completed = 1;
            if (status != NULL) {
                *status = req->status;
            }
            return rc;
        }
    } else {
        *completed = 1;
        if (status != NULL) {
            *status = req->status;
        }
    }
    return req->error;
}

int MPIQ_Waitall(size_t n, MPIQ_Request **reqs, MPIQ_Status *statuses)
{
    MPI_Request *mpi_reqs = NULL;
    MPI_Status *mpi_statuses = NULL;
    unsigned char *active = NULL;
    int rc;
    int result = MPIQ_SUCCESS;
    size_t i;

    if (n == 0) {
        return MPIQ_SUCCESS;
    }
    if (reqs == NULL || n > (size_t)INT_MAX) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid request array");
    }
    mpi_reqs = (MPI_Request *)calloc(n, sizeof(*mpi_reqs));
    mpi_statuses = (MPI_Status *)calloc(n, sizeof(*mpi_statuses));
    active = (unsigned char *)calloc(n, sizeof(*active));
    if (mpi_reqs == NULL || mpi_statuses == NULL || active == NULL) {
        free(mpi_reqs);
        free(mpi_statuses);
        free(active);
        return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
    }
    for (i = 0; i < n; i++) {
        if (reqs[i] == NULL) {
            free(mpi_reqs);
            free(mpi_statuses);
            free(active);
            return mpiq_set_error(MPIQ_ERR_INVALID,
                                  "request %zu is NULL", i);
        }
        if (reqs[i]->state == 0) {
            mpi_reqs[i] = reqs[i]->mpi;
            active[i] = 1;
        } else {
            mpi_reqs[i] = MPI_REQUEST_NULL;
        }
    }
    rc = MPI_Waitall((int)n, mpi_reqs, mpi_statuses);
    {
        int cls = MPI_SUCCESS;
        if (rc != MPI_SUCCESS) {
            (void)MPI_Error_class(rc, &cls);
            if (cls != MPI_ERR_IN_STATUS) {
                result = mpiq_set_mpi_error(rc, "MPI_Waitall");
            }
        }
    }
    for (i = 0; i < n; i++) {
        if (!active[i]) {
            if (statuses != NULL) {
                statuses[i] = reqs[i]->status;
            }
            if (result == MPIQ_SUCCESS && reqs[i]->error != MPIQ_SUCCESS) {
                result = reqs[i]->error;
            }
            continue;
        }
        {
            int one_rc = MPI_SUCCESS;
            {
                int cls = MPI_SUCCESS;
                if (rc != MPI_SUCCESS) {
                    (void)MPI_Error_class(rc, &cls);
                }
                if (cls == MPI_ERR_IN_STATUS) {
                    one_rc = mpi_statuses[i].MPI_ERROR;
                }
            }
            int one = request_complete(reqs[i], &mpi_statuses[i], one_rc,
                                       "MPI_Waitall");
            if (one != MPIQ_SUCCESS && result == MPIQ_SUCCESS) {
                result = one;
            }
            if (statuses != NULL) {
                statuses[i] = reqs[i]->status;
            }
        }
    }
    free(mpi_reqs);
    free(mpi_statuses);
    free(active);
    return result;
}

int MPIQ_Request_free(MPIQ_Request *req)
{
    if (req == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "request is NULL");
    }
    if (req->state == 0) {
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "cannot free a pending request; wait or test it first");
    }
    mpiq_comm_release(req->comm);
    free(req);
    return MPIQ_SUCCESS;
}
