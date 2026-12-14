/*
 * MPI-Q MPI helpers: datatype mapping, tags, status conversion, and errors.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <limits.h>
#include <string.h>

int mpiq_set_mpi_error(int mpi_rc, const char *where)
{
    char text[MPI_MAX_ERROR_STRING];
    int len = 0;

    text[0] = '\0';
    (void)MPI_Error_string(mpi_rc, text, &len);
    if (len < 0) {
        len = 0;
    }
    if ((size_t)len >= sizeof(text)) {
        len = (int)sizeof(text) - 1;
    }
    text[len] = '\0';
    return mpiq_set_error(MPIQ_ERR_MPI, "%s failed: %s",
                          where != NULL ? where : "MPI call", text);
}

int mpiq_datatype_to_mpi(MPIQ_Datatype dtype, MPI_Datatype *mpi_type,
                         size_t *unit_size)
{
    if (mpi_type == NULL || unit_size == NULL) {
        return MPIQ_ERR_INVALID;
    }
    switch (dtype) {
    case MPIQ_CHAR:
        *mpi_type = MPI_CHAR;
        *unit_size = sizeof(char);
        return MPIQ_SUCCESS;
    case MPIQ_INT32:
        *mpi_type = MPI_INT32_T;
        *unit_size = sizeof(int32_t);
        return MPIQ_SUCCESS;
    case MPIQ_INT64:
        *mpi_type = MPI_INT64_T;
        *unit_size = sizeof(int64_t);
        return MPIQ_SUCCESS;
    case MPIQ_FLOAT:
        *mpi_type = MPI_FLOAT;
        *unit_size = sizeof(float);
        return MPIQ_SUCCESS;
    case MPIQ_DOUBLE:
        *mpi_type = MPI_DOUBLE;
        *unit_size = sizeof(double);
        return MPIQ_SUCCESS;
    case MPIQ_BYTES:
    case MPIQ_WAVEFORM:
    case MPIQ_CIRCUIT:
    case MPIQ_TASK:
    case MPIQ_RESULT:
        *mpi_type = MPI_BYTE;
        *unit_size = 1;
        return MPIQ_SUCCESS;
    default:
        return MPIQ_ERR_INVALID;
    }
}

size_t MPIQ_Datatype_size(MPIQ_Datatype dtype)
{
    MPI_Datatype type;
    size_t unit = 0;

    if (mpiq_datatype_to_mpi(dtype, &type, &unit) != MPIQ_SUCCESS) {
        return 0;
    }
    return unit;
}

int mpiq_check_count(size_t count, size_t unit_size)
{
    (void)unit_size;
    if (count > (size_t)INT_MAX) {
        return mpiq_set_error(MPIQ_ERR_OVERFLOW,
                              "message count %zu exceeds MPI count limit",
                              count);
    }
    return MPIQ_SUCCESS;
}

int mpiq_check_tag(int tag, int allow_any)
{
    mpiq_runtime_t *rt = mpiq_rt_current();
    int ub = 32767;

    if (tag == MPIQ_ANY_TAG && allow_any) {
        return MPIQ_SUCCESS;
    }
    if (tag < 0) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid message tag %d",
                              tag);
    }
    if (rt != NULL) {
        ub = rt->tag_ub;
    }
    if (tag > ub) {
        return mpiq_set_error(MPIQ_ERR_INVALID,
                              "message tag %d exceeds MPI_TAG_UB %d",
                              tag, ub);
    }
    return MPIQ_SUCCESS;
}

int mpiq_mpi_tag_ub(void)
{
    void *value = NULL;
    int flag = 0;
    int ub = 32767;

    if (MPI_Comm_get_attr(MPI_COMM_WORLD, MPI_TAG_UB, &value, &flag) ==
            MPI_SUCCESS &&
        flag && value != NULL) {
        ub = *(const int *)value;
    }
    return ub;
}

int mpiq_status_from_mpi(MPIQ_Comm *comm, const MPI_Status *mpi_status,
                         MPIQ_Datatype dtype, MPIQ_Status *status)
{
    MPI_Datatype mpi_type;
    size_t unit = 0;
    int count = 0;
    int source;
    int rc;

    if (comm == NULL || mpi_status == NULL || status == NULL) {
        return MPIQ_ERR_INVALID;
    }
    rc = mpiq_datatype_to_mpi(dtype, &mpi_type, &unit);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    (void)unit;
    source = mpi_status->MPI_SOURCE;
    if (source == MPI_ANY_SOURCE || source == MPI_PROC_NULL) {
        status->source_kind = MPIQ_RANK_ANY;
        status->source_id = -1;
    } else if (source < 0 || source >= comm->size) {
        return mpiq_set_error(MPIQ_ERR_PROTOCOL,
                              "MPI status source %d is outside communicator",
                              source);
    } else {
        status->source_kind = comm->kinds[source];
        status->source_id = comm->kinds[source] == MPIQ_RANK_QUANTUM
                                ? comm->qranks[source]
                                : source;
    }
    status->tag = mpi_status->MPI_TAG;
    status->error = MPIQ_SUCCESS;
    status->count = 0;
    if (source != MPI_ANY_SOURCE && source != MPI_PROC_NULL) {
        if (MPI_Get_count(mpi_status, mpi_type, &count) == MPI_SUCCESS &&
            count != MPI_UNDEFINED && count >= 0) {
            status->count = (size_t)count;
        }
    }
    return MPIQ_SUCCESS;
}
