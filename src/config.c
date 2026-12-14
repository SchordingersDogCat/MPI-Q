/*
 * MPI-Q configuration loading.
 *
 * A configuration assigns each rank in the MPI-Q instance world a hybrid
 * role (classical or quantum), a qrank for quantum participants, and a
 * backend.  World ranks are MPI ranks in the communicator passed to
 * MPIQ_Init_mpi() or in MPI_COMM_WORLD for MPIQ_Init().  The file format is
 * independent of any transport; MPI provides communication.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "mpiq_internal.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "third_party/cJSON.h"

#define MPIQ_CONFIG_MAX_BYTES (16u * 1024u * 1024u)

static int config_error(char *err, size_t err_cap, const char *fmt, ...)
{
    va_list ap;

    if (err != NULL && err_cap > 0) {
        va_start(ap, fmt);
        (void)vsnprintf(err, err_cap, fmt, ap);
        va_end(ap);
    }
    return MPIQ_ERR_INVALID;
}

static void participant_free(mpiq_participant_config_t *p)
{
    if (p == NULL) {
        return;
    }
    free(p->backend_config_json);
    p->backend_config_json = NULL;
}

void mpiq_config_free(mpiq_config_t *cfg)
{
    int i;

    if (cfg == NULL) {
        return;
    }
    if (cfg->participants != NULL) {
        for (i = 0; i < cfg->world_size; i++) {
            participant_free(&cfg->participants[i]);
        }
        free(cfg->participants);
    }
    free(cfg->sim_config_json);
    free(cfg->mock_config_json);
    free(cfg->device_config_json);
    free(cfg);
}

const mpiq_participant_config_t *mpiq_config_participant(
    const mpiq_config_t *cfg, int rank)
{
    if (cfg == NULL || rank < 0 || rank >= cfg->world_size) {
        return NULL;
    }
    return &cfg->participants[rank];
}

static int backend_name_known(const char *name)
{
    return strcmp(name, "none") == 0 || strcmp(name, "sim") == 0 ||
           strcmp(name, "mock_device") == 0 ||
           strcmp(name, "device") == 0;
}

static int parse_log_level(const cJSON *item, int *level)
{
    if (item == NULL) {
        *level = -1;
        return MPIQ_SUCCESS;
    }
    if (cJSON_IsNumber(item)) {
        int v = item->valueint;
        if (v < 0 || v > 4) {
            return MPIQ_ERR_INVALID;
        }
        *level = v;
        return MPIQ_SUCCESS;
    }
    if (cJSON_IsString(item) && item->valuestring != NULL) {
        const char *s = item->valuestring;
        if (strcmp(s, "error") == 0) {
            *level = 0;
        } else if (strcmp(s, "warn") == 0 || strcmp(s, "warning") == 0) {
            *level = 1;
        } else if (strcmp(s, "info") == 0) {
            *level = 2;
        } else if (strcmp(s, "debug") == 0) {
            *level = 3;
        } else if (strcmp(s, "trace") == 0) {
            *level = 4;
        } else {
            return MPIQ_ERR_INVALID;
        }
        return MPIQ_SUCCESS;
    }
    return MPIQ_ERR_INVALID;
}

static char *json_item_to_string(const cJSON *item)
{
    if (item == NULL || cJSON_IsNull(item)) {
        return NULL;
    }
    if (cJSON_IsString(item)) {
        return item->valuestring != NULL ? strdup(item->valuestring) : NULL;
    }
    if (cJSON_IsObject(item) || cJSON_IsArray(item)) {
        return cJSON_PrintUnformatted(item);
    }
    return NULL;
}

static void auto_fill_participants(mpiq_config_t *cfg)
{
    int i;

    if (cfg->world_size == 1) {
        cfg->participants[0].kind = MPIQ_RANK_QUANTUM;
        cfg->participants[0].qrank = 0;
        (void)snprintf(cfg->participants[0].backend,
                       sizeof(cfg->participants[0].backend), "%s", "sim");
        return;
    }
    cfg->participants[0].kind = MPIQ_RANK_CLASSICAL;
    cfg->participants[0].qrank = -1;
    (void)snprintf(cfg->participants[0].backend,
                   sizeof(cfg->participants[0].backend), "%s", "none");
    for (i = 1; i < cfg->world_size; i++) {
        cfg->participants[i].kind = MPIQ_RANK_QUANTUM;
        cfg->participants[i].qrank = i - 1;
        (void)snprintf(cfg->participants[i].backend,
                       sizeof(cfg->participants[i].backend), "%s", "sim");
    }
}

static int config_auto(int world_size, mpiq_config_t **out,
                       char *err, size_t err_cap)
{
    mpiq_config_t *cfg;

    cfg = (mpiq_config_t *)calloc(1, sizeof(*cfg));
    if (cfg == NULL) {
        return config_error(err, err_cap, "out of memory");
    }
    cfg->world_size = world_size;
    cfg->log_level = -1;
    cfg->participants = (mpiq_participant_config_t *)calloc(
        (size_t)world_size, sizeof(*cfg->participants));
    if (cfg->participants == NULL) {
        mpiq_config_free(cfg);
        return config_error(err, err_cap, "out of memory");
    }
    auto_fill_participants(cfg);
    *out = cfg;
    return MPIQ_SUCCESS;
}

static int read_file(const char *path, char **out, size_t *len,
                     char *err, size_t err_cap)
{
    FILE *f;
    long size;
    char *buf;
    size_t got;

    *out = NULL;
    *len = 0;
    f = fopen(path, "rb");
    if (f == NULL) {
        return config_error(err, err_cap, "cannot open configuration '%s': %s",
                            path, strerror(errno));
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return config_error(err, err_cap,
                            "cannot seek configuration '%s'", path);
    }
    size = ftell(f);
    if (size < 0 || (unsigned long)size > MPIQ_CONFIG_MAX_BYTES) {
        fclose(f);
        return config_error(err, err_cap,
                            "configuration '%s' is too large", path);
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return config_error(err, err_cap,
                            "cannot seek configuration '%s'", path);
    }
    buf = (char *)malloc((size_t)size + 1u);
    if (buf == NULL) {
        fclose(f);
        return config_error(err, err_cap, "out of memory");
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        return config_error(err, err_cap,
                            "cannot read configuration '%s'", path);
    }
    buf[got] = '\0';
    *out = buf;
    *len = got;
    return MPIQ_SUCCESS;
}

static int parse_participants(const cJSON *root, int world_size,
                              mpiq_config_t *cfg, char *err, size_t err_cap)
{
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "participants");
    int *seen;
    int i;

    seen = (int *)calloc((size_t)world_size, sizeof(int));
    if (seen == NULL) {
        return config_error(err, err_cap, "out of memory");
    }
    if (arr == NULL) {
        auto_fill_participants(cfg);
        free(seen);
        return MPIQ_SUCCESS;
    }
    if (!cJSON_IsArray(arr) || cJSON_GetArraySize(arr) != world_size) {
        free(seen);
        return config_error(err, err_cap,
                            "participants must be an array of world_size=%d entries",
                            world_size);
    }
    for (i = 0; i < world_size; i++) {
        const cJSON *p = cJSON_GetArrayItem(arr, i);
        const cJSON *rank_item;
        const cJSON *kind_item;
        const cJSON *qrank_item;
        const cJSON *backend_item;
        const cJSON *backend_config;
        int rank = i;
        int qrank = -1;
        int kind;
        const char *backend = NULL;

        if (!cJSON_IsObject(p)) {
            free(seen);
            return config_error(err, err_cap,
                                "participants[%d] must be an object", i);
        }
        rank_item = cJSON_GetObjectItemCaseSensitive(p, "rank");
        if (rank_item != NULL) {
            if (!cJSON_IsNumber(rank_item) || rank_item->valueint < 0 ||
                rank_item->valueint >= world_size) {
                free(seen);
                return config_error(err, err_cap,
                                    "participants[%d].rank is out of range", i);
            }
            rank = rank_item->valueint;
        }
        if (seen[rank]) {
            free(seen);
            return config_error(err, err_cap,
                                "participant rank %d is duplicated", rank);
        }
        seen[rank] = 1;

        kind_item = cJSON_GetObjectItemCaseSensitive(p, "kind");
        if (kind_item == NULL || !cJSON_IsString(kind_item) ||
            kind_item->valuestring == NULL) {
            free(seen);
            return config_error(err, err_cap,
                                "participants[%d].kind must be 'classical' or 'quantum'",
                                i);
        }
        if (strcmp(kind_item->valuestring, "classical") == 0) {
            kind = MPIQ_RANK_CLASSICAL;
        } else if (strcmp(kind_item->valuestring, "quantum") == 0) {
            kind = MPIQ_RANK_QUANTUM;
        } else {
            free(seen);
            return config_error(err, err_cap,
                                "participants[%d].kind must be 'classical' or 'quantum'",
                                i);
        }
        qrank_item = cJSON_GetObjectItemCaseSensitive(p, "qrank");
        if (kind == MPIQ_RANK_CLASSICAL) {
            if (qrank_item != NULL) {
                if (!cJSON_IsNumber(qrank_item) || qrank_item->valueint != -1) {
                    free(seen);
                    return config_error(err, err_cap,
                                        "classical rank %d must not have a qrank",
                                        rank);
                }
            }
            qrank = -1;
        } else {
            if (qrank_item != NULL) {
                if (!cJSON_IsNumber(qrank_item) || qrank_item->valueint < 0 ||
                    qrank_item->valueint > 1048576) {
                    free(seen);
                    return config_error(err, err_cap,
                                        "quantum rank %d has an invalid qrank", rank);
                }
                qrank = qrank_item->valueint;
            }
        }
        backend_item = cJSON_GetObjectItemCaseSensitive(p, "backend");
        if (backend_item != NULL) {
            if (!cJSON_IsString(backend_item) ||
                backend_item->valuestring == NULL) {
                free(seen);
                return config_error(err, err_cap,
                                    "participants[%d].backend must be a string", i);
            }
            backend = backend_item->valuestring;
        } else {
            backend = kind == MPIQ_RANK_CLASSICAL ? "none" : "sim";
        }
        if (!backend_name_known(backend)) {
            free(seen);
            return config_error(err, err_cap,
                                "participants[%d] uses unknown backend '%s'",
                                i, backend);
        }
        backend_config = cJSON_GetObjectItemCaseSensitive(p,
                                                          "backend_config");
        if (backend_config != NULL && !cJSON_IsNull(backend_config)) {
            cfg->participants[rank].backend_config_json =
                json_item_to_string(backend_config);
            if (cfg->participants[rank].backend_config_json == NULL) {
                free(seen);
                return config_error(err, err_cap,
                                    "participants[%d].backend_config is invalid",
                                    i);
            }
        }
        cfg->participants[rank].kind = kind;
        cfg->participants[rank].qrank = qrank;
        (void)snprintf(cfg->participants[rank].backend,
                       sizeof(cfg->participants[rank].backend), "%s", backend);
    }
    free(seen);
    return MPIQ_SUCCESS;
}

static int assign_qranks(mpiq_config_t *cfg, char *err, size_t err_cap)
{
    int *used;
    int max_q = -1;
    int i;

    for (i = 0; i < cfg->world_size; i++) {
        if (cfg->participants[i].kind == MPIQ_RANK_QUANTUM &&
            cfg->participants[i].qrank > max_q) {
            max_q = cfg->participants[i].qrank;
        }
    }
    used = (int *)calloc((size_t)(max_q + 2), sizeof(int));
    if (used == NULL) {
        return config_error(err, err_cap, "out of memory");
    }
    for (i = 0; i < cfg->world_size; i++) {
        if (cfg->participants[i].kind != MPIQ_RANK_QUANTUM ||
            cfg->participants[i].qrank < 0) {
            continue;
        }
        if (used[cfg->participants[i].qrank]) {
            free(used);
            return config_error(err, err_cap,
                                "qrank %d is assigned more than once",
                                cfg->participants[i].qrank);
        }
        used[cfg->participants[i].qrank] = 1;
    }
    for (i = 0; i < cfg->world_size; i++) {
        int q = 0;
        if (cfg->participants[i].kind != MPIQ_RANK_QUANTUM ||
            cfg->participants[i].qrank >= 0) {
            continue;
        }
        while (q <= max_q && used[q]) {
            q++;
        }
        if (q > max_q) {
            int *grown = (int *)realloc(used, (size_t)(q + 1) * sizeof(int));
            if (grown == NULL) {
                free(used);
                return config_error(err, err_cap, "out of memory");
            }
            used = grown;
            used[q] = 0;
            max_q = q;
        }
        used[q] = 1;
        cfg->participants[i].qrank = q;
    }
    free(used);
    return MPIQ_SUCCESS;
}

static int parse_config_json(const char *text, size_t text_len, int world_size,
                             mpiq_config_t **out, char *err, size_t err_cap)
{
    cJSON *root;
    cJSON *item;
    mpiq_config_t *cfg;
    int rc;

    root = cJSON_ParseWithLength(text, text_len);
    if (root == NULL || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return config_error(err, err_cap,
                            "configuration is not a JSON object");
    }
    item = cJSON_GetObjectItemCaseSensitive(root, "world_size");
    if (item != NULL) {
        if (!cJSON_IsNumber(item) || item->valueint != world_size) {
            cJSON_Delete(root);
            return config_error(err, err_cap,
                                "configuration world_size does not match the MPI communicator size %d",
                                world_size);
        }
    }
    cfg = (mpiq_config_t *)calloc(1, sizeof(*cfg));
    if (cfg == NULL) {
        cJSON_Delete(root);
        return config_error(err, err_cap, "out of memory");
    }
    cfg->world_size = world_size;
    cfg->log_level = -1;
    cfg->participants = (mpiq_participant_config_t *)calloc(
        (size_t)world_size, sizeof(*cfg->participants));
    if (cfg->participants == NULL) {
        cJSON_Delete(root);
        mpiq_config_free(cfg);
        return config_error(err, err_cap, "out of memory");
    }

    item = cJSON_GetObjectItemCaseSensitive(root, "log_level");
    if (parse_log_level(item, &cfg->log_level) != MPIQ_SUCCESS) {
        cJSON_Delete(root);
        mpiq_config_free(cfg);
        return config_error(err, err_cap, "invalid log_level");
    }
    {
        cJSON *sim = cJSON_GetObjectItemCaseSensitive(root, "sim");
        cJSON *mock = cJSON_GetObjectItemCaseSensitive(root, "mock_device");
        cJSON *device = cJSON_GetObjectItemCaseSensitive(root, "device");
        if (sim == NULL) {
            sim = cJSON_GetObjectItemCaseSensitive(root, "simulator");
        }
        cfg->sim_config_json = json_item_to_string(sim);
        cfg->mock_config_json = json_item_to_string(mock);
        cfg->device_config_json = json_item_to_string(device);
    }
    rc = parse_participants(root, world_size, cfg, err, err_cap);
    if (rc == MPIQ_SUCCESS) {
        rc = assign_qranks(cfg, err, err_cap);
    }
    cJSON_Delete(root);
    if (rc != MPIQ_SUCCESS) {
        mpiq_config_free(cfg);
        return rc;
    }
    *out = cfg;
    return MPIQ_SUCCESS;
}

int mpiq_config_load(const char *path, int world_size, mpiq_config_t **out,
                     char *err, size_t err_cap)
{
    const char *use_path = path;
    char *text = NULL;
    size_t text_len = 0;
    int rc;

    if (out == NULL) {
        return MPIQ_ERR_INVALID;
    }
    *out = NULL;
    if (world_size <= 0) {
        return config_error(err, err_cap, "invalid MPI communicator size");
    }
    if (use_path == NULL || use_path[0] == '\0') {
        use_path = getenv("MPIQ_CONFIG");
        if (use_path == NULL || use_path[0] == '\0') {
            if (access("mpiq.json", F_OK) == 0) {
                use_path = "mpiq.json";
            }
        }
    }
    if (use_path == NULL || use_path[0] == '\0') {
        return config_auto(world_size, out, err, err_cap);
    }
    rc = read_file(use_path, &text, &text_len, err, err_cap);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    rc = parse_config_json(text, text_len, world_size, out, err, err_cap);
    free(text);
    return rc;
}
