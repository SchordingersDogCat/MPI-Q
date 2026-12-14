/*
 * Distributed circuit-sampling suite: GHZ, Bernstein-Vazirani, and QAOA.
 *
 * The controller builds one circuit task per active quantum worker, posts all
 * receives and sends before one Waitall, parses the worker results, and
 * records controller/communication/worker-compute phase timestamps.  Idle
 * ranks execute one matching local batch per active round without joining the
 * active communicator.  The binary is single-host and makes no multi-host
 * claim.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_task.h"

#define TAG_TASK 61
#define TAG_RESULT 62
#define TAG_STOP 63
#define TAG_SHADOW_STOP 99
#define TAG_PHASE_COUNT 64

#define MAX_BYTES (4u * 1024u * 1024u)
#define MAX_TASK_BYTES (1024u * 1024u)
#define MAX_WORKERS 64
#define MAX_ROUNDS 32
#define MAX_PHASE_RECORDS 4096

typedef enum {
    APP_GHZ = 0,
    APP_BV = 1,
    APP_QAOA = 2
} suite_app_t;

typedef struct {
    int eval_id;
    uint64_t first_task;
    int n_tasks;
    double total_ms;
    double build_ms;
    double post_ms;
    double wait_ms;
    double parse_ms;
    double post_end_ms;
    double wait_end_ms;
} suite_controller_phase_t;

typedef struct {
    uint64_t task_id;
    double compute_ms;
    double compute_end_ms;
    double recv_done_ms;
    double ready_ms;
} suite_worker_phase_t;

static suite_app_t g_app = APP_GHZ;
static int g_n_qubits;
static uint32_t g_shots = 1000000u;
static uint32_t g_total_shots = 0u;
static int g_rounds = 1;
static int g_active_workers;
static suite_controller_phase_t g_controller_phases[MAX_ROUNDS];
static int g_controller_phase_count;

/* Angles from the 12-node cycle QAOA pilot (p=4). */
static const double g_qaoa_gamma[4] = {
    2.5999060328182533, 2.473095371473213,
    1.2023762098766821, 0.7303021217348564
};
static const double g_qaoa_beta[4] = {
    1.1569411131468736, 0.9635012050573992,
    3.4332953697067814, 2.606862194857622
};

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static void emit_line(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) {
        return;
    }
    if ((size_t)n >= sizeof(buf)) {
        n = (int)sizeof(buf) - 1;
    }
    {
        size_t off = 0;
        while (off < (size_t)n) {
            ssize_t written = write(STDOUT_FILENO, buf + off,
                                    (size_t)n - off);
            if (written <= 0) {
                break;
            }
            off += (size_t)written;
        }
    }
}

static void load_environment(void)
{
    const char *v = getenv("MPIQ_SUITE_APP");
    char *end = NULL;
    unsigned long long parsed;

    if (v != NULL && strcmp(v, "bv") == 0) {
        g_app = APP_BV;
    } else if (v != NULL && strcmp(v, "qaoa") == 0) {
        g_app = APP_QAOA;
    } else {
        g_app = APP_GHZ;
    }
    g_n_qubits = (g_app == APP_GHZ) ? 20 : (g_app == APP_BV) ? 16 : 12;
    v = getenv("MPIQ_SUITE_QUBITS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= 2 && parsed <= 22) {
            g_n_qubits = (int)parsed;
        }
    }
    v = getenv("MPIQ_SUITE_TOTAL_SHOTS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            parsed <= 100000000ULL) {
            g_total_shots = (uint32_t)parsed;
        }
    }
    v = getenv("MPIQ_SUITE_SHOTS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            parsed <= 100000000ULL) {
            g_shots = (uint32_t)parsed;
        }
    }
    v = getenv("MPIQ_SUITE_ROUNDS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            parsed <= MAX_ROUNDS) {
            g_rounds = (int)parsed;
        }
    }
    v = getenv("MPIQ_ACTIVE_WORKERS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            parsed < MAX_WORKERS) {
            g_active_workers = (int)parsed;
        }
    }
}

/* Fixed-total mode distributes one target across the active group.  The
 * per-worker MPIQ_SUITE_SHOTS fallback is retained for compatibility. */
static uint64_t total_shots_for(int n_workers)
{
    if (n_workers <= 0) {
        return 0;
    }
    if (g_total_shots > 0) {
        return (uint64_t)g_total_shots;
    }
    return (uint64_t)g_shots * (uint64_t)n_workers;
}

static uint32_t worker_shots_for(int n_workers, int worker)
{
    uint64_t total;
    uint64_t base;
    uint64_t remainder;

    if (n_workers <= 0) {
        return 0;
    }
    total = total_shots_for(n_workers);
    base = total / (uint64_t)n_workers;
    remainder = total % (uint64_t)n_workers;
    return (uint32_t)(base + ((uint64_t)worker < remainder ? 1u : 0u));
}

static uint32_t shadow_shots_for(int n_workers)
{
    if (n_workers <= 0) {
        return 0;
    }
    if (g_total_shots > 0) {
        return (uint32_t)(((uint64_t)g_total_shots +
                           (uint64_t)n_workers - 1u) /
                          (uint64_t)n_workers);
    }
    return g_shots;
}

static MPIQ_Circuit *build_ghz_circuit(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create((uint32_t)g_n_qubits);
    int i;
    if (c == NULL) {
        return NULL;
    }
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    for (i = 1; i < g_n_qubits; i++) {
        if (MPIQ_Circuit_cnot(c, (uint32_t)(i - 1), (uint32_t)i) !=
            MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    if (MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    return c;
}

static uint64_t bv_secret_for(uint64_t task_id)
{
    uint64_t x = task_id * 0x9e3779b97f4a7c15ULL;
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    return x & ((1ULL << g_n_qubits) - 1ULL);
}

static MPIQ_Circuit *build_bv_circuit(uint64_t secret, uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create((uint32_t)g_n_qubits + 1u);
    int q;
    int n = g_n_qubits;
    if (c == NULL) {
        return NULL;
    }
    /* Ancilla: |1>, then Hadamard to |-> for phase kickback. */
    if (MPIQ_Circuit_x(c, (uint32_t)n) != MPIQ_SUCCESS ||
        MPIQ_Circuit_h(c, (uint32_t)n) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    for (q = 0; q < n; q++) {
        if (MPIQ_Circuit_h(c, (uint32_t)q) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    for (q = 0; q < n; q++) {
        if (((secret >> q) & 1ULL) != 0 &&
            MPIQ_Circuit_cnot(c, (uint32_t)q, (uint32_t)n) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    for (q = 0; q < n; q++) {
        if (MPIQ_Circuit_h(c, (uint32_t)q) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    if (MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    return c;
}

static MPIQ_Circuit *build_qaoa_circuit(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create((uint32_t)g_n_qubits);
    int q;
    int e;
    int layer;

    if (c == NULL) {
        return NULL;
    }
    for (q = 0; q < g_n_qubits; q++) {
        if (MPIQ_Circuit_h(c, (uint32_t)q) != MPIQ_SUCCESS) {
            MPIQ_Circuit_free(c);
            return NULL;
        }
    }
    for (layer = 0; layer < 4; layer++) {
        for (e = 0; e < g_n_qubits; e++) {
            int target = (e + 1) % g_n_qubits;
            if (MPIQ_Circuit_cnot(c, (uint32_t)e, (uint32_t)target) !=
                MPIQ_SUCCESS ||
                MPIQ_Circuit_rz(c, (uint32_t)target,
                                 -g_qaoa_gamma[layer]) != MPIQ_SUCCESS ||
                MPIQ_Circuit_cnot(c, (uint32_t)e, (uint32_t)target) !=
                MPIQ_SUCCESS) {
                MPIQ_Circuit_free(c);
                return NULL;
            }
        }
        for (q = 0; q < g_n_qubits; q++) {
            if (MPIQ_Circuit_rx(c, (uint32_t)q,
                                2.0 * g_qaoa_beta[layer]) != MPIQ_SUCCESS) {
                MPIQ_Circuit_free(c);
                return NULL;
            }
        }
    }
    if (MPIQ_Circuit_set_shots(c, shots) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    return c;
}

static MPIQ_Circuit *build_app_circuit(uint64_t task_id, uint32_t shots)
{
    if (g_app == APP_GHZ) {
        return build_ghz_circuit(shots);
    }
    if (g_app == APP_BV) {
        return build_bv_circuit(bv_secret_for(task_id), shots);
    }
    return build_qaoa_circuit(shots);
}

static uint64_t cycle_cut(uint64_t bits)
{
    uint64_t cut = 0;
    int i;
    for (i = 0; i < g_n_qubits; i++) {
        int j = (i + 1) % g_n_qubits;
        if (((bits >> i) & 1ULL) != ((bits >> j) & 1ULL)) {
            cut++;
        }
    }
    return cut;
}

static int execute_task(const uint8_t *task_bytes, size_t len,
                        void **out, size_t *out_len, uint64_t *task_id,
                        double *compute_ms, double *compute_end_ms)
{
    MPIQ_Task *task = NULL;
    MPIQ_Result *result = NULL;
    const MPIQ_BackendOps *backend = MPIQ_Backend_current();
    double started;
    double finished;
    int rc;

    if (backend == NULL || task_bytes == NULL) {
        return MPIQ_ERR_UNSUPPORTED;
    }
    task = MPIQ_Task_deserialize(task_bytes, len);
    if (task == NULL) {
        return MPIQ_ERR_PROTOCOL;
    }
    *task_id = MPIQ_Task_id(task);
    result = MPIQ_Result_create(*task_id,
                                MPIQ_Circuit_n_qubits(MPIQ_Task_circuit(task)));
    if (result == NULL) {
        MPIQ_Task_free(task);
        return MPIQ_ERR_NOMEM;
    }
    started = now_ms();
    rc = backend->execute(task, result);
    finished = now_ms();
    if (compute_ms != NULL) {
        *compute_ms = finished - started;
    }
    if (compute_end_ms != NULL) {
        *compute_end_ms = finished;
    }
    if (rc != MPIQ_SUCCESS) {
        MPIQ_Result_free(result);
        MPIQ_Task_free(task);
        return rc;
    }
    rc = MPIQ_Result_serialize(result, out, out_len);
    MPIQ_Result_free(result);
    MPIQ_Task_free(task);
    return rc;
}

static int collect_quantum_ranks(MPIQ_Comm *world, MPIQ_Rank *ranks,
                                 int capacity)
{
    int size;
    int i;
    int count = 0;
    if (MPIQ_Comm_size(world, &size) != MPIQ_SUCCESS) {
        return 0;
    }
    for (i = 0; i < size && count < capacity; i++) {
        MPIQ_Rank r;
        if (MPIQ_Comm_index_to_rank(world, i, &r) == MPIQ_SUCCESS &&
            r.kind == MPIQ_RANK_QUANTUM) {
            ranks[count++] = r;
        }
    }
    return count;
}

static int create_active_comm(MPIQ_Comm *world, MPIQ_Comm **active,
                              int *is_active)
{
    int rank;
    int size;
    int i;
    int rc;
    int *ranks;

    *active = world;
    *is_active = 1;
    if (g_active_workers <= 0) {
        return MPIQ_SUCCESS;
    }
    if (MPIQ_Comm_rank(world, &rank) != MPIQ_SUCCESS ||
        MPIQ_Comm_size(world, &size) != MPIQ_SUCCESS) {
        return MPIQ_ERR_STATE;
    }
    if (g_active_workers >= size) {
        return MPIQ_ERR_INVALID;
    }
    if (rank > g_active_workers) {
        *active = NULL;
        *is_active = 0;
        return MPIQ_SUCCESS;
    }
    if (g_active_workers == size - 1) {
        return MPIQ_SUCCESS;
    }
    ranks = (int *)malloc((size_t)(g_active_workers + 1) * sizeof(int));
    if (ranks == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    for (i = 0; i <= g_active_workers; i++) {
        ranks[i] = i;
    }
    *active = NULL;
    rc = MPIQ_Comm_create_group(world, ranks, g_active_workers + 1, active);
    free(ranks);
    return rc;
}

static int send_shadow_stops(MPIQ_Comm *world)
{
    int size;
    int i;
    if (g_active_workers <= 0) {
        return MPIQ_SUCCESS;
    }
    if (MPIQ_Comm_size(world, &size) != MPIQ_SUCCESS) {
        return MPIQ_ERR_STATE;
    }
    for (i = g_active_workers + 1; i < size; i++) {
        MPIQ_Rank rank;
        unsigned char stop = 0;
        int rc;
        if (MPIQ_Comm_index_to_rank(world, i, &rank) != MPIQ_SUCCESS) {
            return MPIQ_ERR_STATE;
        }
        rc = MPIQ_Send(&stop, 1, MPIQ_BYTES, rank, TAG_SHADOW_STOP, world);
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }
    return MPIQ_SUCCESS;
}

static int run_shadow(MPIQ_Comm *world)
{
    MPIQ_Request *stop_req = NULL;
    unsigned char stop = 0;
    int round;
    int rc;

    rc = MPIQ_Irecv(&stop, 1, MPIQ_BYTES, MPIQ_CLASSICAL_RANK(0),
                    TAG_SHADOW_STOP, world, &stop_req);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    for (round = 0; round < g_rounds; round++) {
        MPIQ_Circuit *c = build_app_circuit((uint64_t)(round + 1),
                                            shadow_shots_for(g_active_workers));
        MPIQ_Task *task;
        MPIQ_Result *result;
        void *bytes = NULL;
        size_t len = 0;
        if (c == NULL) {
            return MPIQ_ERR_NOMEM;
        }
        task = MPIQ_Task_create_circuit(c, (uint64_t)(round + 1));
        MPIQ_Circuit_free(c);
        if (task == NULL) {
            return MPIQ_ERR_NOMEM;
        }
        if (MPIQ_Task_serialize(task, &bytes, &len) != MPIQ_SUCCESS) {
            MPIQ_Task_free(task);
            return MPIQ_ERR_NOMEM;
        }
        MPIQ_Task_free(task);
        task = MPIQ_Task_deserialize(bytes, len);
        free(bytes);
        if (task == NULL) {
            return MPIQ_ERR_PROTOCOL;
        }
        result = MPIQ_Result_create(MPIQ_Task_id(task),
                                    MPIQ_Circuit_n_qubits(MPIQ_Task_circuit(task)));
        if (result == NULL) {
            MPIQ_Task_free(task);
            return MPIQ_ERR_NOMEM;
        }
        rc = MPIQ_Backend_current()->execute(task, result);
        MPIQ_Result_free(result);
        MPIQ_Task_free(task);
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }
    rc = MPIQ_Wait(stop_req, NULL);
    (void)MPIQ_Request_free(stop_req);
    return rc;
}

static int run_controller(MPIQ_Comm *world)
{
    MPIQ_Rank workers[MAX_WORKERS];
    int n_workers = collect_quantum_ranks(world, workers, MAX_WORKERS);
    uint64_t task_counter = 1;
    uint64_t shots_total = 0;
    uint64_t zero_count = 0;
    uint64_t one_count = 0;
    uint64_t other_count = 0;
    uint64_t bv_ok = 0;
    uint64_t bv_total = 0;
    uint64_t best_cut = 0;
    uint64_t optimal_count = 0;
    uint64_t shots_target = 0;
    uint32_t shots_min = 0;
    uint32_t shots_max = 0;
    double cut_sum = 0.0;
    int round;
    int i;
    int w;

    if (n_workers < 1) {
        fprintf(stderr, "suite: no active quantum workers\n");
        return 1;
    }
    shots_target = total_shots_for(n_workers);
    shots_min = (uint32_t)(shots_target / (uint64_t)n_workers);
    shots_max = (uint32_t)((shots_target + (uint64_t)n_workers - 1u) /
                           (uint64_t)n_workers);
    for (round = 0; round < g_rounds; round++) {
        void *task_bufs[MAX_WORKERS] = {0};
        size_t task_lens[MAX_WORKERS] = {0};
        char *result_bufs[MAX_WORKERS] = {0};
        MPIQ_Request *send_reqs[MAX_WORKERS] = {0};
        MPIQ_Request *recv_reqs[MAX_WORKERS] = {0};
        MPIQ_Request *all_reqs[2 * MAX_WORKERS] = {0};
        MPIQ_Status statuses[2 * MAX_WORKERS];
        uint64_t first_task = task_counter;
        double started;
        double built;
        double posted;
        double waited;
        double finished;
        int rc = MPIQ_SUCCESS;

        started = now_ms();
        for (w = 0; w < n_workers; w++) {
            MPIQ_Circuit *c = build_app_circuit(
                task_counter, worker_shots_for(n_workers, w));
            MPIQ_Task *task;
            if (c == NULL) {
                rc = MPIQ_ERR_NOMEM;
                break;
            }
            task = MPIQ_Task_create_circuit(c, task_counter);
            MPIQ_Circuit_free(c);
            task_counter++;
            if (task == NULL) {
                rc = MPIQ_ERR_NOMEM;
                break;
            }
            rc = MPIQ_Task_serialize(task, &task_bufs[w], &task_lens[w]);
            MPIQ_Task_free(task);
            if (rc != MPIQ_SUCCESS) {
                break;
            }
            result_bufs[w] = (char *)malloc(MAX_BYTES);
            if (result_bufs[w] == NULL) {
                rc = MPIQ_ERR_NOMEM;
                break;
            }
        }
        built = now_ms();
        if (rc == MPIQ_SUCCESS) {
            for (w = 0; w < n_workers; w++) {
                rc = MPIQ_Irecv(result_bufs[w], MAX_BYTES, MPIQ_RESULT,
                                workers[w], TAG_RESULT, world,
                                &recv_reqs[w]);
                if (rc != MPIQ_SUCCESS) {
                    break;
                }
            }
        }
        if (rc == MPIQ_SUCCESS) {
            for (w = 0; w < n_workers; w++) {
                rc = MPIQ_Isend(task_bufs[w], task_lens[w], MPIQ_TASK,
                                workers[w], TAG_TASK, world,
                                &send_reqs[w]);
                if (rc != MPIQ_SUCCESS) {
                    break;
                }
            }
        }
        posted = now_ms();
        if (rc == MPIQ_SUCCESS) {
            for (w = 0; w < n_workers; w++) {
                all_reqs[w] = send_reqs[w];
                all_reqs[n_workers + w] = recv_reqs[w];
            }
            rc = MPIQ_Waitall((size_t)(2 * n_workers), all_reqs, statuses);
        }
        waited = now_ms();

        if (rc == MPIQ_SUCCESS) {
            for (w = 0; w < n_workers; w++) {
                MPIQ_Result *result;
                uint32_t n_counts;
                uint32_t cidx;
                uint64_t task_id;
                if (statuses[w].error != MPIQ_SUCCESS ||
                    statuses[n_workers + w].error != MPIQ_SUCCESS) {
                    rc = MPIQ_ERR_PROTOCOL;
                    break;
                }
                result = MPIQ_Result_deserialize(
                    result_bufs[w], statuses[n_workers + w].count);
                if (result == NULL) {
                    rc = MPIQ_ERR_PROTOCOL;
                    break;
                }
                task_id = MPIQ_Result_task_id(result);
                n_counts = MPIQ_Result_n_counts(result);
                shots_total += MPIQ_Result_n_shots(result);
                if (g_app == APP_GHZ) {
                    uint64_t all = (1ULL << g_n_qubits) - 1ULL;
                    for (cidx = 0; cidx < n_counts; cidx++) {
                        uint64_t bits;
                        uint64_t count;
                        if (MPIQ_Result_count(result, cidx, &bits,
                                              &count) != MPIQ_SUCCESS) {
                            continue;
                        }
                        if (bits == 0) {
                            zero_count += count;
                        } else if (bits == all) {
                            one_count += count;
                        } else {
                            other_count += count;
                        }
                    }
                } else if (g_app == APP_BV) {
                    uint64_t mask = (1ULL << g_n_qubits) - 1ULL;
                    uint64_t expected = bv_secret_for(task_id);
                    for (cidx = 0; cidx < n_counts; cidx++) {
                        uint64_t bits;
                        uint64_t count;
                        if (MPIQ_Result_count(result, cidx, &bits,
                                              &count) != MPIQ_SUCCESS) {
                            continue;
                        }
                        bv_total += count;
                        if ((bits & mask) == expected) {
                            bv_ok += count;
                        }
                    }
                } else {
                    for (cidx = 0; cidx < n_counts; cidx++) {
                        uint64_t bits;
                        uint64_t count;
                        uint64_t cut;
                        if (MPIQ_Result_count(result, cidx, &bits,
                                              &count) != MPIQ_SUCCESS) {
                            continue;
                        }
                        cut = cycle_cut(bits);
                        cut_sum += (double)count * (double)cut;
                        if (cut > best_cut) {
                            best_cut = cut;
                        }
                        if (cut == (uint64_t)g_n_qubits) {
                            optimal_count += count;
                        }
                    }
                }
                MPIQ_Result_free(result);
            }
        }
        finished = now_ms();
        g_controller_phases[g_controller_phase_count].eval_id = round;
        g_controller_phases[g_controller_phase_count].first_task = first_task;
        g_controller_phases[g_controller_phase_count].n_tasks = n_workers;
        g_controller_phases[g_controller_phase_count].total_ms =
            finished - started;
        g_controller_phases[g_controller_phase_count].build_ms = built - started;
        g_controller_phases[g_controller_phase_count].post_ms = posted - built;
        g_controller_phases[g_controller_phase_count].wait_ms = waited - posted;
        g_controller_phases[g_controller_phase_count].parse_ms =
            finished - waited;
        g_controller_phases[g_controller_phase_count].post_end_ms = posted;
        g_controller_phases[g_controller_phase_count].wait_end_ms = waited;
        g_controller_phase_count++;

        for (w = 0; w < n_workers; w++) {
            free(task_bufs[w]);
            free(result_bufs[w]);
            if (send_reqs[w] != NULL) {
                (void)MPIQ_Request_free(send_reqs[w]);
            }
            if (recv_reqs[w] != NULL) {
                (void)MPIQ_Request_free(recv_reqs[w]);
            }
        }
        if (rc != MPIQ_SUCCESS) {
            return rc;
        }
    }

    emit_line("suite correctness app=%s workers=%d rounds=%d "
              "shots_target=%llu shots_per_worker_min=%u "
              "shots_per_worker_max=%u shots_total=%llu zero=%llu "
              "one=%llu other=%llu bv_ok=%llu bv_total=%llu "
              "best_cut=%llu exact_cut=%d optimal=%llu cut_mean=%.6f\n",
              g_app == APP_GHZ ? "ghz" :
              (g_app == APP_BV ? "bv" : "qaoa"),
              g_active_workers, g_rounds,
              (unsigned long long)shots_target, shots_min, shots_max,
              (unsigned long long)shots_total,
              (unsigned long long)zero_count,
              (unsigned long long)one_count,
              (unsigned long long)other_count,
              (unsigned long long)bv_ok,
              (unsigned long long)bv_total,
              (unsigned long long)best_cut, g_n_qubits,
              (unsigned long long)optimal_count,
              shots_total ? cut_sum / (double)shots_total : 0.0);

    for (i = 0; i < n_workers; i++) {
        MPIQ_Status status;
        unsigned char stop = 0;
        uint64_t count = 0;
        suite_worker_phase_t *records = NULL;
        uint64_t j;

        if (MPIQ_Send(&stop, 1, MPIQ_BYTES, workers[i], TAG_STOP, world) !=
            MPIQ_SUCCESS) {
            return MPIQ_ERR_STATE;
        }
        if (MPIQ_Recv(&count, sizeof(count), MPIQ_BYTES, workers[i],
                      TAG_PHASE_COUNT, world, &status) != MPIQ_SUCCESS) {
            return MPIQ_ERR_STATE;
        }
        if (count > MAX_PHASE_RECORDS) {
            return MPIQ_ERR_PROTOCOL;
        }
        if (count > 0) {
            records = (suite_worker_phase_t *)malloc(
                sizeof(*records) * (size_t)count);
            if (records == NULL) {
                return MPIQ_ERR_NOMEM;
            }
            if (MPIQ_Recv(records, sizeof(*records) * (size_t)count,
                          MPIQ_BYTES, workers[i], TAG_RESULT, world,
                          &status) != MPIQ_SUCCESS) {
                free(records);
                return MPIQ_ERR_STATE;
            }
        }
        for (j = 0; j < count; j++) {
            emit_line("suite worker phase task=%llu compute_ms=%.6f "
                      "compute_end_ms=%.6f recv_done_ms=%.6f "
                      "ready_ms=%.6f\n",
                      (unsigned long long)records[j].task_id,
                      records[j].compute_ms,
                      records[j].compute_end_ms,
                      records[j].recv_done_ms,
                      records[j].ready_ms);
        }
        free(records);
    }
    for (i = 0; i < g_controller_phase_count; i++) {
        const suite_controller_phase_t *p = &g_controller_phases[i];
        emit_line("suite controller phase eval=%d first_task=%llu "
                  "n_tasks=%d total_ms=%.6f build_ms=%.6f post_ms=%.6f "
                  "wait_ms=%.6f parse_ms=%.6f post_end_ms=%.6f "
                  "wait_end_ms=%.6f\n",
                  p->eval_id, (unsigned long long)p->first_task,
                  p->n_tasks, p->total_ms, p->build_ms, p->post_ms,
                  p->wait_ms, p->parse_ms, p->post_end_ms, p->wait_end_ms);
    }
    return 0;
}

static int run_worker(MPIQ_Comm *world)
{
    char *task_buf = (char *)malloc(MAX_TASK_BYTES);
    suite_worker_phase_t phases[MAX_PHASE_RECORDS];
    int phase_count = 0;
    int rc;

    if (task_buf == NULL) {
        return 1;
    }
    if (MPIQ_Backend_current() == NULL) {
        free(task_buf);
        return 1;
    }
    for (;;) {
        MPIQ_Status status;
        void *out = NULL;
        size_t out_len = 0;
        uint64_t task_id = 0;
        double compute_ms = 0.0;
        double compute_end_ms = 0.0;
        double recv_done_ms;
        double ready_ms;
        int tag;

        rc = MPIQ_Recv(task_buf, MAX_TASK_BYTES, MPIQ_BYTES,
                       MPIQ_CLASSICAL_RANK(0), MPIQ_ANY_TAG, world, &status);
        if (rc != MPIQ_SUCCESS) {
            free(task_buf);
            return 1;
        }
        tag = status.tag;
        if (tag == TAG_STOP) {
            break;
        }
        if (tag != TAG_TASK) {
            continue;
        }
        recv_done_ms = now_ms();
        rc = execute_task((const uint8_t *)task_buf, status.count,
                          &out, &out_len, &task_id, &compute_ms,
                          &compute_end_ms);
        if (rc != MPIQ_SUCCESS) {
            free(task_buf);
            return 1;
        }
        ready_ms = now_ms();
        if (phase_count < MAX_PHASE_RECORDS) {
            suite_worker_phase_t *p = &phases[phase_count++];
            p->task_id = task_id;
            p->compute_ms = compute_ms;
            p->compute_end_ms = compute_end_ms;
            p->recv_done_ms = recv_done_ms;
            p->ready_ms = ready_ms;
        }
        rc = MPIQ_Send(out, out_len, MPIQ_RESULT, MPIQ_CLASSICAL_RANK(0),
                       TAG_RESULT, world);
        free(out);
        if (rc != MPIQ_SUCCESS) {
            free(task_buf);
            return 1;
        }
    }
    {
        uint64_t count = (uint64_t)phase_count;
        if (MPIQ_Send(&count, sizeof(count), MPIQ_BYTES,
                      MPIQ_CLASSICAL_RANK(0), TAG_PHASE_COUNT,
                      world) != MPIQ_SUCCESS ||
            (count > 0 &&
             MPIQ_Send(phases, sizeof(phases[0]) * (size_t)count,
                       MPIQ_BYTES, MPIQ_CLASSICAL_RANK(0), TAG_RESULT,
                       world) != MPIQ_SUCCESS)) {
            free(task_buf);
            return 1;
        }
    }
    free(task_buf);
    return 0;
}

int main(int argc, char **argv)
{
    MPIQ_Comm *world;
    MPIQ_Comm *active = NULL;
    int qrank = -1;
    int is_active = 1;
    int is_controller = 0;
    int rc;

    load_environment();
    rc = MPIQ_Init(&argc, &argv, MPIQ_BACKEND_DEFAULT, NULL);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "suite: MPIQ_Init failed: %s\n",
                MPIQ_Error_string(rc));
        return 1;
    }
    world = MPIQ_Comm_world();
    rc = create_active_comm(world, &active, &is_active);
    if (rc != MPIQ_SUCCESS) {
        fprintf(stderr, "suite: active communicator failed\n");
        (void)MPIQ_Abort(rc);
        return 1;
    }
    if (MPIQ_Barrier(world) != MPIQ_SUCCESS) {
        (void)MPIQ_Abort(MPIQ_ERR_STATE);
        return 1;
    }
    if (!is_active) {
        rc = run_shadow(world);
    } else {
        (void)MPIQ_Comm_qrank(active, &qrank);
        if (qrank < 0) {
            rc = run_controller(active);
            is_controller = 1;
        } else {
            rc = run_worker(active);
        }
    }
    if (is_controller) {
        rc = send_shadow_stops(world);
    }
    (void)MPIQ_Barrier(world);
    if (is_active && active != NULL && active != world) {
        (void)MPIQ_Comm_free(active);
    }
    if (MPIQ_Finalize() != MPIQ_SUCCESS && rc == MPIQ_SUCCESS) {
        rc = 1;
    }
    return rc == MPIQ_SUCCESS ? 0 : 1;
}
