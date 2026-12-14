/*
 * MPI-Q runtime lifecycle.
 *
 * MPIQ_Init() provides an MPI-Q-owned MPI lifetime; MPIQ_Init_mpi() embeds
 * MPI-Q in a caller-owned communicator.  Both paths build one hybrid
 * participant table over the instance world.  Communication itself is
 * delegated to MPI.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <stdlib.h>
#include <string.h>

static mpiq_runtime_t *g_runtime = NULL;
static int g_pending_owned_mpi = 0;

mpiq_runtime_t *mpiq_rt_current(void)
{
    return g_runtime;
}

void mpiq_rt_set_current(mpiq_runtime_t *rt)
{
    g_runtime = rt;
}

int mpiq_runtime_owned(void)
{
    return g_pending_owned_mpi;
}

static const char *override_backend_name(MPIQ_BackendType type)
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
    default:
        return NULL;
    }
}

static const char *top_level_config(const mpiq_config_t *cfg,
                                    const char *backend_name)
{
    if (cfg == NULL || backend_name == NULL) {
        return NULL;
    }
    if (strcmp(backend_name, "sim") == 0) {
        return cfg->sim_config_json;
    }
    if (strcmp(backend_name, "mock_device") == 0) {
        return cfg->mock_config_json;
    }
    if (strcmp(backend_name, "device") == 0) {
        return cfg->device_config_json;
    }
    return NULL;
}

static int runtime_configure_backend(mpiq_runtime_t *rt,
                                     MPIQ_BackendType override)
{
    const mpiq_participant_config_t *p;
    const char *name;
    const char *config_json = NULL;
    const MPIQ_BackendOps *ops;

    p = mpiq_config_participant(rt->config, rt->rank);
    if (p == NULL) {
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "no participant configuration for rank %d",
                              rt->rank);
    }
    name = override == MPIQ_BACKEND_DEFAULT
               ? p->backend
               : override_backend_name(override);
    if (name == NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid backend selection");
    }
    if (strcmp(name, "none") == 0) {
        rt->backend = NULL;
        return MPIQ_SUCCESS;
    }
    mpiq_backend_register_builtins();
    ops = MPIQ_Backend_lookup(name);
    if (ops == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOT_FOUND,
                              "backend '%s' is not registered", name);
    }
    if (override == MPIQ_BACKEND_DEFAULT && p->backend_config_json != NULL) {
        config_json = p->backend_config_json;
    } else {
        config_json = top_level_config(rt->config, name);
    }
    if (config_json != NULL) {
        rt->backend_config_json = strdup(config_json);
        if (rt->backend_config_json == NULL) {
            return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
        }
    }
    if (ops->init != NULL) {
        int rc = ops->init(rt->backend_config_json);
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }
    rt->backend = ops;
    rt->backend_inited = 1;
    return MPIQ_SUCCESS;
}

int mpiq_runtime_init(MPI_Comm comm, int owns_mpi,
                      MPIQ_BackendType backend_override,
                      const char *config_path, mpiq_runtime_t **out)
{
    mpiq_runtime_t *rt = NULL;
    MPI_Comm duplicated = MPI_COMM_NULL;
    int rank;
    int size;
    int rc;
    char err[512];

    if (out == NULL) {
        return MPIQ_ERR_INVALID;
    }
    *out = NULL;
    if (comm == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid MPI communicator");
    }
    rc = MPI_Comm_rank(comm, &rank);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_rank");
    }
    rc = MPI_Comm_size(comm, &size);
    if (rc != MPI_SUCCESS) {
        return mpiq_set_mpi_error(rc, "MPI_Comm_size");
    }
    rt = (mpiq_runtime_t *)calloc(1, sizeof(*rt));
    if (rt == NULL) {
        return mpiq_set_error(MPIQ_ERR_NOMEM, "out of memory");
    }
    rt->rank = rank;
    rt->size = size;
    rt->owns_mpi = owns_mpi;
    rt->base_comm = comm;
    rt->tag_ub = mpiq_mpi_tag_ub();
    err[0] = '\0';
    rc = mpiq_config_load(config_path, size, &rt->config, err, sizeof(err));
    if (rc != MPIQ_SUCCESS) {
        mpiq_set_error(rc, "%s", err[0] != '\0' ? err : "configuration error");
        goto fail;
    }
    {
        const mpiq_participant_config_t *p =
            mpiq_config_participant(rt->config, rank);
        if (p == NULL) {
            mpiq_set_error(MPIQ_ERR_STATE,
                           "configuration has no participant for rank %d",
                           rank);
            goto fail;
        }
        rt->kind = p->kind;
        rt->qrank = p->qrank;
    }
    if (rt->config->log_level >= 0) {
        mpiq_log_set_level(rt->config->log_level);
    } else {
        mpiq_log_set_level(MPIQ_LOG_WARN);
    }
    mpiq_log_set_rank(size > 1 ? rank : 0);
    rc = MPI_Comm_dup(comm, &duplicated);
    if (rc != MPI_SUCCESS) {
        mpiq_set_mpi_error(rc, "MPI_Comm_dup");
        goto fail;
    }
    (void)MPI_Comm_set_errhandler(duplicated, MPI_ERRORS_RETURN);
    rc = mpiq_comm_wrap(duplicated, 1, rt->kind, rt->qrank, &rt->world);
    if (rc != MPIQ_SUCCESS) {
        (void)MPI_Comm_free(&duplicated);
        goto fail;
    }
    duplicated = MPI_COMM_NULL; /* owned by the world wrapper now */
    rc = runtime_configure_backend(rt, backend_override);
    if (rc != MPIQ_SUCCESS) {
        goto fail;
    }
    if (rt->qrank >= 0) {
        (void)MPIQ_Sim_set_stream_id((uint64_t)rt->qrank);
    } else {
        (void)MPIQ_Sim_set_stream_id((uint64_t)rank);
    }
    *out = rt;
    return MPIQ_SUCCESS;

fail:
    if (rt->backend_inited && rt->backend != NULL && rt->backend->finalize) {
        (void)rt->backend->finalize();
    }
    free(rt->backend_config_json);
    if (rt->world != NULL) {
        if (rt->world->mpi != MPI_COMM_NULL) {
            (void)MPI_Comm_free(&rt->world->mpi);
        }
        free(rt->world->kinds);
        free(rt->world->qranks);
        free(rt->world);
    } else if (duplicated != MPI_COMM_NULL) {
        (void)MPI_Comm_free(&duplicated);
    }
    mpiq_config_free(rt->config);
    free(rt);
    return rc;
}

int MPIQ_Init(int *argc, char ***argv, MPIQ_BackendType backend,
              const char *config_path)
{
    int initialized = 0;
    int finalized = 0;
    int owns = 0;
    int provided = MPI_THREAD_SINGLE;
    int rc;
    int dummy_argc = 1;
    char *dummy_argv_data[] = { (char *)"mpiq", NULL };
    char **dummy_argv = dummy_argv_data;
    int *use_argc = argc != NULL ? argc : &dummy_argc;
    char ***use_argv = argv != NULL ? argv : &dummy_argv;

    if (g_runtime != NULL) {
        return mpiq_set_error(MPIQ_ERR_ALREADY_INIT,
                              "MPI-Q is already initialized");
    }
    (void)MPI_Initialized(&initialized);
    (void)MPI_Finalized(&finalized);
    if (finalized) {
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "MPI has already been finalized");
    }
    owns = initialized ? g_pending_owned_mpi : 0;
    if (!initialized) {
        rc = MPI_Init_thread(use_argc, use_argv, MPI_THREAD_MULTIPLE,
                             &provided);
        if (rc != MPI_SUCCESS) {
            return mpiq_set_mpi_error(rc, "MPI_Init_thread");
        }
        g_pending_owned_mpi = 1;
        owns = 1;
    }
    if (provided < MPI_THREAD_SINGLE) {
        return mpiq_set_error(MPIQ_ERR_MPI,
                              "MPI reported no usable thread support");
    }
    rc = mpiq_runtime_init(MPI_COMM_WORLD, owns, backend, config_path,
                           &g_runtime);
    if (rc != MPIQ_SUCCESS) {
        /* Keep a pending MPI-Q-owned MPI alive so a corrected initialization
         * can be attempted in the same process. */
        return rc;
    }
    g_pending_owned_mpi = 0;
    return MPIQ_SUCCESS;
}

int MPIQ_Init_ex(int *argc, char ***argv, const char *config_path)
{
    return MPIQ_Init(argc, argv, MPIQ_BACKEND_DEFAULT, config_path);
}

int MPIQ_Init_mpi(MPI_Comm comm, MPIQ_BackendType backend,
                  const char *config_path)
{
    int initialized = 0;
    int finalized = 0;

    if (g_runtime != NULL) {
        return mpiq_set_error(MPIQ_ERR_ALREADY_INIT,
                              "MPI-Q is already initialized");
    }
    if (g_pending_owned_mpi) {
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "MPI-Q owns the MPI lifetime; use MPIQ_Init");
    }
    (void)MPI_Initialized(&initialized);
    (void)MPI_Finalized(&finalized);
    if (!initialized || finalized) {
        return mpiq_set_error(MPIQ_ERR_STATE,
                              "MPI_Init_mpi requires an initialized MPI process");
    }
    if (comm == MPI_COMM_NULL) {
        return mpiq_set_error(MPIQ_ERR_INVALID, "invalid MPI communicator");
    }
    {
        int is_inter = 0;
        int irc = MPI_Comm_test_inter(comm, &is_inter);
        if (irc != MPI_SUCCESS) {
            return mpiq_set_mpi_error(irc, "MPI_Comm_test_inter");
        }
        if (is_inter) {
            return mpiq_set_error(MPIQ_ERR_UNSUPPORTED,
                                  "MPIQ_Init_mpi requires an intracommunicator");
        }
    }
    return mpiq_runtime_init(comm, 0, backend, config_path, &g_runtime);
}

int MPIQ_Finalize(void)
{
    mpiq_runtime_t *rt = g_runtime;
    int result = MPIQ_SUCCESS;
    int rc;

    if (rt == NULL) {
        if (g_pending_owned_mpi) {
            int initialized = 0;
            (void)MPI_Initialized(&initialized);
            if (initialized) {
                rc = MPI_Finalize();
                g_pending_owned_mpi = 0;
                if (rc != MPI_SUCCESS) {
                    return mpiq_set_error(MPIQ_ERR_MPI,
                                          "MPI_Finalize after failed MPI-Q initialization failed");
                }
                return MPIQ_SUCCESS;
            }
        }
        return mpiq_set_error(MPIQ_ERR_NOT_INIT,
                              "MPI-Q is not initialized");
    }
    if (rt->world != NULL) {
        rc = MPI_Barrier(rt->world->mpi);
        if (rc != MPI_SUCCESS) {
            result = mpiq_set_mpi_error(rc, "MPI_Barrier(finalize)");
        }
        if (rt->backend_inited && rt->backend != NULL &&
            rt->backend->finalize != NULL) {
            rc = rt->backend->finalize();
            if (rc != MPIQ_SUCCESS && result == MPIQ_SUCCESS) {
                result = rc;
            }
        }
        if (rt->world->mpi != MPI_COMM_NULL) {
            rc = MPI_Comm_free(&rt->world->mpi);
            if (rc != MPI_SUCCESS && result == MPIQ_SUCCESS) {
                result = mpiq_set_mpi_error(rc, "MPI_Comm_free(world)");
            }
        }
        free(rt->world->kinds);
        free(rt->world->qranks);
        free(rt->world);
        rt->world = NULL;
    }
    mpiq_config_free(rt->config);
    free(rt->backend_config_json);
    g_runtime = NULL;
    if (rt->owns_mpi) {
        rc = MPI_Finalize();
        if (rc != MPI_SUCCESS && result == MPIQ_SUCCESS) {
            result = mpiq_set_error(MPIQ_ERR_MPI,
                                    "MPI_Finalize failed with code %d", rc);
        }
        g_pending_owned_mpi = 0;
    }
    free(rt);
    return result;
}

int MPIQ_Abort(int error_code)
{
    int rc;

    if (g_runtime != NULL && g_runtime->world != NULL &&
        g_runtime->world->mpi != MPI_COMM_NULL) {
        rc = MPI_Abort(g_runtime->world->mpi, error_code);
        if (rc != MPI_SUCCESS) {
            return mpiq_set_mpi_error(rc, "MPI_Abort");
        }
        return MPIQ_ERR_INTERRUPTED;
    }
    {
        int initialized = 0;
        (void)MPI_Initialized(&initialized);
        if (initialized) {
            rc = MPI_Abort(MPI_COMM_WORLD, error_code);
            if (rc != MPI_SUCCESS) {
                return mpiq_set_mpi_error(rc, "MPI_Abort");
            }
        }
    }
    return MPIQ_ERR_NOT_INIT;
}

MPIQ_Comm *MPIQ_Comm_world(void)
{
    return g_runtime != NULL ? g_runtime->world : NULL;
}

int MPIQ_Initialized(void)
{
    return g_runtime != NULL ? 1 : 0;
}

int MPIQ_Mpi_owned(void)
{
    if (g_runtime != NULL) {
        return g_runtime->owns_mpi;
    }
    return g_pending_owned_mpi;
}
