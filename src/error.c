/*
 * MPI-Q error reporting.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static _Thread_local int g_last_error = MPIQ_SUCCESS;
static _Thread_local char g_error_detail[512];

int mpiq_set_error(int error, const char *fmt, ...)
{
    va_list ap;

    g_last_error = error;
    if (fmt != NULL) {
        va_start(ap, fmt);
        (void)vsnprintf(g_error_detail, sizeof(g_error_detail), fmt, ap);
        va_end(ap);
    } else {
        g_error_detail[0] = '\0';
    }
    if (error != MPIQ_SUCCESS) {
        MPIQ_LOG_DEBUG("error %d: %s", error, g_error_detail);
    }
    return error;
}

void mpiq_clear_error(void)
{
    g_last_error = MPIQ_SUCCESS;
    g_error_detail[0] = '\0';
}

int MPIQ_Get_last_error(void)
{
    return g_last_error;
}

const char *MPIQ_Get_error_detail(void)
{
    return g_error_detail;
}

const char *MPIQ_Error_string(int error)
{
    switch (error) {
    case MPIQ_SUCCESS:
        return "success";
    case MPIQ_ERR_INVALID:
        return "invalid argument";
    case MPIQ_ERR_NOMEM:
        return "out of memory";
    case MPIQ_ERR_IO:
        return "I/O error";
    case MPIQ_ERR_TIMEOUT:
        return "timeout";
    case MPIQ_ERR_NOT_FOUND:
        return "not found";
    case MPIQ_ERR_STATE:
        return "invalid state";
    case MPIQ_ERR_PROTOCOL:
        return "protocol error";
    case MPIQ_ERR_OVERFLOW:
        return "overflow";
    case MPIQ_ERR_UNSUPPORTED:
        return "unsupported operation";
    case MPIQ_ERR_DEVICE:
        return "device error";
    case MPIQ_ERR_CALIBRATION:
        return "calibration error";
    case MPIQ_ERR_INTERRUPTED:
        return "interrupted";
    case MPIQ_ERR_ALREADY_INIT:
        return "already initialized";
    case MPIQ_ERR_NOT_INIT:
        return "not initialized";
    case MPIQ_ERR_PEER:
        return "peer failure";
    default:
        return "unknown error";
    }
}
