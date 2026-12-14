/*
 * Optional Qiskit Aer simulator adapter for MPI-Q.
 *
 * The C adapter exports MPIQ_BackendOps and launches a persistent Python
 * helper.  Circuits are passed as JSON; counts and expectations are returned
 * as one-line JSON.  The adapter is a simulator-class software backend, not a physical QPU.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_task.h"
#include "third_party/cJSON.h"

static FILE *g_to_helper;
static FILE *g_from_helper;
static pid_t g_helper_pid = -1;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static int aer_error(int code, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("qiskit aer: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    return code;
}

static int helper_init(const char *config_json)
{
    const char *python = getenv("MPIQ_QISKIT_PYTHON");
    const char *helper = getenv("MPIQ_QISKIT_HELPER");
    int to_child[2];
    int from_child[2];
    char *line = NULL;
    size_t cap = 0;
    cJSON *root = NULL;
    int rc = MPIQ_SUCCESS;

    (void)config_json;
    if (python == NULL || python[0] == '\0') {
        python = "python3";
    }
    if (helper == NULL || helper[0] == '\0') {
        helper = "scripts/qiskit_aer_worker.py";
    }
    if (pipe(to_child) != 0 || pipe(from_child) != 0) {
        return aer_error(MPIQ_ERR_DEVICE, "qiskit aer: pipe failed");
    }
    g_helper_pid = fork();
    if (g_helper_pid < 0) {
        close(to_child[0]); close(to_child[1]);
        close(from_child[0]); close(from_child[1]);
        return aer_error(MPIQ_ERR_DEVICE, "qiskit aer: fork failed");
    }
    if (g_helper_pid == 0) {
        (void)dup2(to_child[0], STDIN_FILENO);
        (void)dup2(from_child[1], STDOUT_FILENO);
        close(to_child[0]); close(to_child[1]);
        close(from_child[0]); close(from_child[1]);
        execlp(python, python, helper, (char *)NULL);
        _exit(127);
    }
    close(to_child[0]);
    close(from_child[1]);
    g_to_helper = fdopen(to_child[1], "w");
    g_from_helper = fdopen(from_child[0], "r");
    if (g_to_helper == NULL || g_from_helper == NULL) {
        rc = aer_error(MPIQ_ERR_DEVICE, "qiskit aer: fdopen failed");
        goto fail;
    }
    if (getline(&line, &cap, g_from_helper) < 0) {
        rc = aer_error(MPIQ_ERR_DEVICE,
                            "qiskit aer: helper did not start");
        goto fail;
    }
    root = cJSON_Parse(line);
    if (root == NULL || !cJSON_IsTrue(cJSON_GetObjectItem(root, "ready"))) {
        rc = aer_error(MPIQ_ERR_DEVICE,
                            "qiskit aer: helper failed to initialize");
        goto fail;
    }
    free(line);
    cJSON_Delete(root);
    return MPIQ_SUCCESS;

fail:
    free(line);
    cJSON_Delete(root);
    if (g_to_helper != NULL) { fclose(g_to_helper); g_to_helper = NULL; }
    if (g_from_helper != NULL) { fclose(g_from_helper); g_from_helper = NULL; }
    if (g_helper_pid > 0) { (void)waitpid(g_helper_pid, NULL, 0); g_helper_pid = -1; }
    return rc;
}

static int helper_capabilities(MPIQ_Capabilities *caps)
{
    if (caps == NULL) return MPIQ_ERR_INVALID;
    memset(caps, 0, sizeof(*caps));
    (void)snprintf(caps->name, sizeof(caps->name), "%s", "qiskit_aer");
    (void)snprintf(caps->version, sizeof(caps->version), "%s", "1.4.6");
    caps->max_qubits = 24;
    caps->max_shots = UINT32_MAX;
    caps->capabilities = MPIQ_CAP_CIRCUIT | MPIQ_CAP_COUNTS |
                         MPIQ_CAP_EXPECTATION;
    return MPIQ_SUCCESS;
}

static int helper_execute(const MPIQ_Task *task, MPIQ_Result *result)
{
    char *request = NULL;
    size_t request_len = 0;
    char *line = NULL;
    size_t cap = 0;
    cJSON *root = NULL;
    cJSON *item = NULL;
    int rc = MPIQ_SUCCESS;
    int status;
    uint32_t i;

    if (task == NULL || result == NULL) return MPIQ_ERR_INVALID;
    if (MPIQ_Task_kind(task) != MPIQ_TASK_CIRCUIT) {
        return aer_error(MPIQ_ERR_UNSUPPORTED,
                              "qiskit aer: waveform tasks are unsupported");
    }
    pthread_mutex_lock(&g_lock);
    if (g_to_helper == NULL || g_from_helper == NULL) {
        pthread_mutex_unlock(&g_lock);
        return aer_error(MPIQ_ERR_DEVICE, "qiskit aer: helper not running");
    }
    rc = MPIQ_Task_write_json(task, &request, &request_len);
    if (rc != MPIQ_SUCCESS) goto done;
    if (fputs(request, g_to_helper) == EOF || fputc('\n', g_to_helper) == EOF ||
        fflush(g_to_helper) != 0) {
        rc = aer_error(MPIQ_ERR_DEVICE, "qiskit aer: write failed");
        goto done;
    }
    if (getline(&line, &cap, g_from_helper) < 0) {
        rc = aer_error(MPIQ_ERR_DEVICE, "qiskit aer: helper exited");
        goto done;
    }
    root = cJSON_Parse(line);
    if (root == NULL) {
        rc = aer_error(MPIQ_ERR_DEVICE, "qiskit aer: invalid response");
        goto done;
    }
    item = cJSON_GetObjectItem(root, "status");
    status = cJSON_IsNumber(item) ? item->valueint : -1;
    if (status != 0) {
        item = cJSON_GetObjectItem(root, "error");
        rc = aer_error(MPIQ_ERR_DEVICE, "qiskit aer: %s",
                            cJSON_IsString(item) ? item->valuestring
                                                 : "backend error");
        goto done;
    }
    if (cJSON_GetObjectItem(root, "n_qubits") != NULL &&
        (uint32_t)cJSON_GetObjectItem(root, "n_qubits")->valueint !=
            MPIQ_Result_n_qubits(result)) {
        rc = aer_error(MPIQ_ERR_PROTOCOL,
                            "qiskit aer: qubit count mismatch");
        goto done;
    }
    item = cJSON_GetObjectItem(root, "n_shots");
    if (cJSON_IsNumber(item)) {
        MPIQ_Result_set_n_shots(result, (uint64_t)item->valuedouble);
    }
    item = cJSON_GetObjectItem(root, "counts");
    if (cJSON_IsArray(item)) {
        cJSON *pair = NULL;
        cJSON_ArrayForEach(pair, item) {
            cJSON *bits = cJSON_GetArrayItem(pair, 0);
            cJSON *count = cJSON_GetArrayItem(pair, 1);
            if (cJSON_IsNumber(bits) && cJSON_IsNumber(count)) {
                rc = MPIQ_Result_add_count(result,
                                           (uint64_t)bits->valuedouble,
                                           (uint64_t)count->valuedouble);
                if (rc != MPIQ_SUCCESS) goto done;
            }
        }
    }
    item = cJSON_GetObjectItem(root, "expectations");
    if (cJSON_IsArray(item)) {
        cJSON *value = NULL;
        cJSON_ArrayForEach(value, item) {
            if (cJSON_IsNumber(value)) {
                rc = MPIQ_Result_add_expectation(result, value->valuedouble);
                if (rc != MPIQ_SUCCESS) goto done;
            }
        }
    }

done:
    free(request);
    free(line);
    cJSON_Delete(root);
    if (rc == MPIQ_SUCCESS) (void)MPIQ_Result_set_status(result, MPIQ_SUCCESS);
    pthread_mutex_unlock(&g_lock);
    return rc;
}

static int helper_finalize(void)
{
    pthread_mutex_lock(&g_lock);
    if (g_to_helper != NULL) {
        (void)fputs("{\"cmd\":\"quit\"}\n", g_to_helper);
        (void)fflush(g_to_helper);
        fclose(g_to_helper);
        g_to_helper = NULL;
    }
    if (g_from_helper != NULL) {
        fclose(g_from_helper);
        g_from_helper = NULL;
    }
    if (g_helper_pid > 0) {
        (void)waitpid(g_helper_pid, NULL, 0);
        g_helper_pid = -1;
    }
    pthread_mutex_unlock(&g_lock);
    return MPIQ_SUCCESS;
}

static const MPIQ_BackendOps g_ops = {
    .name = "qiskit_aer",
    .init = helper_init,
    .capabilities = helper_capabilities,
    .execute = helper_execute,
    .compile = NULL,
    .calibrate = NULL,
    .finalize = helper_finalize
};

const MPIQ_BackendOps *mpiq_device_get_ops(void)
{
    return &g_ops;
}
