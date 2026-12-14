/*
 * MPI-Q physical-device backend interface.
 *
 * The library ships with a stub that can load a vendor adapter as a shared
 * object.  The adapter must export:
 *
 *   const MPIQ_BackendOps *mpiq_device_get_ops(void);
 *
 * The adapter's ops may be provided at initialization time through the
 * "plugin" field of the device backend configuration or through the
 * MPIQ_DEVICE_PLUGIN environment variable.  Without a plugin, the backend is
 * selectable and reports capabilities, but execution returns
 * MPIQ_ERR_UNSUPPORTED.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "../mpiq_internal.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

#include "third_party/cJSON.h"

static void *g_plugin_handle = NULL;
static const MPIQ_BackendOps *g_plugin_ops = NULL;

static char *plugin_path_from_json(const char *config_json)
{
    cJSON *root;
    cJSON *j;
    char *path = NULL;

    if (config_json == NULL || config_json[0] == '\0') {
        return NULL;
    }
    root = cJSON_Parse(config_json);
    if (root == NULL) {
        return NULL;
    }
    j = cJSON_GetObjectItemCaseSensitive(root, "plugin");
    if (cJSON_IsString(j) && j->valuestring != NULL && j->valuestring[0]) {
        path = strdup(j->valuestring);
    }
    cJSON_Delete(root);
    return path;
}

static int device_init(const char *config_json)
{
    const char *env_path = getenv("MPIQ_DEVICE_PLUGIN");
    char *json_path = plugin_path_from_json(config_json);
    const char *path = NULL;
    void *handle;
    const MPIQ_BackendOps *(*get_ops)(void);
    const MPIQ_BackendOps *ops;
    int rc;

    if (json_path != NULL) {
        path = json_path;
    } else if (env_path != NULL && env_path[0] != '\0') {
        path = env_path;
    }
    if (path == NULL) {
        /* Stub mode: no physical adapter, but the backend is selectable. */
        free(json_path);
        return MPIQ_SUCCESS;
    }
    handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) {
        mpiq_set_error(MPIQ_ERR_DEVICE, "cannot load device plugin '%s': %s",
                       path, dlerror());
        free(json_path);
        return MPIQ_ERR_DEVICE;
    }
    {
        void *symbol = dlsym(handle, "mpiq_device_get_ops");
        _Static_assert(sizeof(get_ops) == sizeof(symbol),
                       "dlsym function pointer conversion unsupported");
        memcpy(&get_ops, &symbol, sizeof(get_ops));
    }
    if (get_ops == NULL) {
        mpiq_set_error(MPIQ_ERR_DEVICE,
                       "device plugin '%s' has no mpiq_device_get_ops", path);
        dlclose(handle);
        free(json_path);
        return MPIQ_ERR_DEVICE;
    }
    ops = get_ops();
    if (ops == NULL || ops->execute == NULL) {
        mpiq_set_error(MPIQ_ERR_DEVICE,
                       "device plugin '%s' returned invalid ops", path);
        dlclose(handle);
        free(json_path);
        return MPIQ_ERR_DEVICE;
    }
    if (ops->init != NULL) {
        rc = ops->init(config_json);
        if (rc != MPIQ_SUCCESS) {
            dlclose(handle);
            free(json_path);
            return rc;
        }
    }
    g_plugin_handle = handle;
    g_plugin_ops = ops;
    free(json_path);
    return MPIQ_SUCCESS;
}

static int device_capabilities(MPIQ_Capabilities *caps)
{
    if (caps == NULL) {
        return MPIQ_ERR_INVALID;
    }
    if (g_plugin_ops != NULL && g_plugin_ops->capabilities != NULL) {
        return g_plugin_ops->capabilities(caps);
    }
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->name, sizeof(caps->name), "%s", "device");
    (void)snprintf(caps->version, sizeof(caps->version), "%s",
                   MPIQ_VERSION_STRING);
    caps->max_qubits = 64;
    caps->max_shots = UINT32_MAX;
    caps->capabilities = MPIQ_CAP_WAVEFORM | MPIQ_CAP_COUNTS;
    return MPIQ_SUCCESS;
}

static int device_execute(const MPIQ_Task *task, MPIQ_Result *result)
{
    if (g_plugin_ops == NULL || g_plugin_ops->execute == NULL) {
        return mpiq_set_error(MPIQ_ERR_UNSUPPORTED,
                              "no physical device adapter is loaded");
    }
    return g_plugin_ops->execute(task, result);
}

static int device_compile(const MPIQ_Task *task, MPIQ_Waveform **waveform)
{
    if (g_plugin_ops == NULL || g_plugin_ops->compile == NULL) {
        return MPIQ_ERR_UNSUPPORTED;
    }
    return g_plugin_ops->compile(task, waveform);
}

static int device_calibrate(const char *calibration_json)
{
    if (g_plugin_ops == NULL || g_plugin_ops->calibrate == NULL) {
        return MPIQ_SUCCESS;
    }
    return g_plugin_ops->calibrate(calibration_json);
}

static int device_finalize(void)
{
    int rc = MPIQ_SUCCESS;
    if (g_plugin_ops != NULL && g_plugin_ops->finalize != NULL) {
        rc = g_plugin_ops->finalize();
    }
    if (g_plugin_handle != NULL) {
        dlclose(g_plugin_handle);
        g_plugin_handle = NULL;
    }
    g_plugin_ops = NULL;
    return rc;
}

const MPIQ_BackendOps mpiq_device_stub_ops = {
    .name = "device",
    .init = device_init,
    .capabilities = device_capabilities,
    .execute = device_execute,
    .compile = device_compile,
    .calibrate = device_calibrate,
    .finalize = device_finalize
};
