/*
 * MPI-Q logging.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <stdarg.h>
#include <string.h>
#include <time.h>

static pthread_mutex_t g_log_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_log_level = MPIQ_LOG_INFO;
static _Atomic int g_log_rank = -1;

void mpiq_log_set_level(int level)
{
    if (level < MPIQ_LOG_ERROR) {
        level = MPIQ_LOG_ERROR;
    }
    if (level > MPIQ_LOG_TRACE) {
        level = MPIQ_LOG_TRACE;
    }
    g_log_level = level;
}

int mpiq_log_get_level(void)
{
    return g_log_level;
}

void mpiq_log_set_rank(int rank)
{
    atomic_store(&g_log_rank, rank);
}

static const char *level_name(int level)
{
    switch (level) {
    case MPIQ_LOG_ERROR:
        return "ERROR";
    case MPIQ_LOG_WARN:
        return "WARN";
    case MPIQ_LOG_INFO:
        return "INFO";
    case MPIQ_LOG_DEBUG:
        return "DEBUG";
    case MPIQ_LOG_TRACE:
        return "TRACE";
    default:
        return "?";
    }
}

void mpiq_log(mpiq_log_level_t level, const char *file, int line,
              const char *fmt, ...)
{
    struct timespec ts;
    struct tm tm;
    char timebuf[32];
    va_list ap;
    int rank;

    if ((int)level > g_log_level) {
        return;
    }
    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &tm);
    (void)strftime(timebuf, sizeof(timebuf), "%H:%M:%S", &tm);
    rank = atomic_load(&g_log_rank);

    pthread_mutex_lock(&g_log_mutex);
    if (rank >= 0) {
        fprintf(stderr, "[%s.%03ld][%s][rank %d] ", timebuf,
                ts.tv_nsec / 1000000L, level_name(level), rank);
    } else {
        fprintf(stderr, "[%s.%03ld][%s] ", timebuf, ts.tv_nsec / 1000000L,
                level_name(level));
    }
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, " (%s:%d)\n", file, line);
    fflush(stderr);
    pthread_mutex_unlock(&g_log_mutex);
}
