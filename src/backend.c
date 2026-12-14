/*
 * MPI-Q backend registry.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

typedef struct backend_entry {
    char *name;
    const MPIQ_BackendOps *ops;
    struct backend_entry *next;
} backend_entry_t;

static pthread_mutex_t g_backend_mutex = PTHREAD_MUTEX_INITIALIZER;
static backend_entry_t *g_backends = NULL;
static int g_builtins_registered = 0;

static int register_locked(const char *name, const MPIQ_BackendOps *ops)
{
    backend_entry_t *e;
    backend_entry_t *it;

    if (name == NULL || ops == NULL || name[0] == '\0') {
        return MPIQ_ERR_INVALID;
    }
    for (it = g_backends; it != NULL; it = it->next) {
        if (strcmp(it->name, name) == 0) {
            return MPIQ_ERR_STATE;
        }
    }
    e = (backend_entry_t *)calloc(1, sizeof(*e));
    if (e == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    e->name = strdup(name);
    if (e->name == NULL) {
        free(e);
        return MPIQ_ERR_NOMEM;
    }
    e->ops = ops;
    e->next = g_backends;
    g_backends = e;
    return MPIQ_SUCCESS;
}

int MPIQ_Backend_register(const char *name, const MPIQ_BackendOps *ops)
{
    int rc;
    pthread_mutex_lock(&g_backend_mutex);
    rc = register_locked(name, ops);
    pthread_mutex_unlock(&g_backend_mutex);
    return rc;
}

const MPIQ_BackendOps *MPIQ_Backend_lookup(const char *name)
{
    backend_entry_t *it;
    const MPIQ_BackendOps *ops = NULL;

    if (name == NULL) {
        return NULL;
    }
    pthread_mutex_lock(&g_backend_mutex);
    for (it = g_backends; it != NULL; it = it->next) {
        if (strcmp(it->name, name) == 0) {
            ops = it->ops;
            break;
        }
    }
    pthread_mutex_unlock(&g_backend_mutex);
    return ops;
}

const MPIQ_BackendOps *MPIQ_Backend_current(void)
{
    mpiq_runtime_t *rt = mpiq_rt_current();
    return rt != NULL ? rt->backend : NULL;
}

const char *MPIQ_Backend_type_name(MPIQ_BackendType type)
{
    switch (type) {
    case MPIQ_BACKEND_NONE:
        return "none";
    case MPIQ_BACKEND_SIM:
        return "sim";
    case MPIQ_BACKEND_MOCK_DEVICE:
        return "mock_device";
    case MPIQ_BACKEND_DEVICE:
        return "device";
    case MPIQ_BACKEND_DEFAULT:
        return "default";
    default:
        return "unknown";
    }
}

void mpiq_backend_register_builtins(void)
{
    pthread_mutex_lock(&g_backend_mutex);
    if (!g_builtins_registered) {
        (void)register_locked("sim", &mpiq_sim_backend_ops);
        (void)register_locked("mock_device", &mpiq_mock_device_backend_ops);
        (void)register_locked("device", &mpiq_device_stub_ops);
        g_builtins_registered = 1;
    }
    pthread_mutex_unlock(&g_backend_mutex);
}
