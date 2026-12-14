/*
 * Direct-MPI task/result baseline for the sampling workload.
 *
 * This program is deliberately not an MPI-Q application.  It uses the same
 * circuit/task/result serialization and statevector kernel as the MPI-Q
 * sampling example, but drives them with raw MPI calls, a raw MPI
 * communicator, and raw point-to-point messages.  It therefore isolates the
 * cost of MPI-Q's hybrid rank layer and wrapper API from the application's
 * task construction, computation, and task/result payloads.
 *
 * The launch and active-communicator protocol match examples/sampling.c:
 * rank 0 is the controller, active ranks 0..w form the active communicator,
 * and ranks w+1..11 run a local shadow workload.  This is a same-host
 * baseline only.
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"

#define MAX_TASK_BYTES 65536u
#define MAX_COUNTS 16u
#define N_QUBITS 8u
#define TAG_SHADOW_STOP 99

static uint32_t g_shots = 1000;
static int g_rounds = 3;
static uint64_t g_strong_total = 0;
static int g_active_workers = 0;

typedef struct {
    uint64_t n_counts;
    struct {
        uint64_t bitstring;
        uint64_t count;
    } counts[MAX_COUNTS];
} sample_block_t;

static void load_environment(void)
{
    const char *v;
    char *end = NULL;
    unsigned long long parsed;

    v = getenv("MPIQ_SAMPLING_SHOTS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 &&
            parsed <= UINT32_MAX) {
            g_shots = (uint32_t)parsed;
        }
    }
    v = getenv("MPIQ_SAMPLING_ROUNDS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed <= 100000) {
            g_rounds = (int)parsed;
        }
    }
    v = getenv("MPIQ_SAMPLING_STRONG_TOTAL");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0') {
            g_strong_total = (uint64_t)parsed;
        }
    }
    v = getenv("MPIQ_ACTIVE_WORKERS");
    if (v != NULL && v[0] != '\0') {
        parsed = strtoull(v, &end, 10);
        if (end != NULL && *end == '\0' && parsed > 0 && parsed < 64) {
            g_active_workers = (int)parsed;
        }
    }
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

static MPIQ_Circuit *build_ghz(uint32_t shots)
{
    MPIQ_Circuit *c = MPIQ_Circuit_create(N_QUBITS);
    uint32_t i;

    if (c == NULL) {
        return NULL;
    }
    if (MPIQ_Circuit_h(c, 0) != MPIQ_SUCCESS) {
        MPIQ_Circuit_free(c);
        return NULL;
    }
    for (i = 1; i < N_QUBITS; i++) {
        if (MPIQ_Circuit_cnot(c, i - 1, i) != MPIQ_SUCCESS) {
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

static int fill_task_block(uint8_t *block, uint64_t task_id, uint32_t shots,
                           uint64_t *out_len)
{
    MPIQ_Circuit *c = build_ghz(shots);
    MPIQ_Task *task;
    void *serialized = NULL;
    size_t len = 0;
    int rc;

    if (c == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    task = MPIQ_Task_create_circuit(c, task_id);
    MPIQ_Circuit_free(c);
    if (task == NULL) {
        return MPIQ_ERR_NOMEM;
    }
    rc = MPIQ_Task_serialize(task, &serialized, &len);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        return rc;
    }
    if (len == 0 || len > MAX_TASK_BYTES) {
        free(serialized);
        return MPIQ_ERR_OVERFLOW;
    }
    memcpy(block, serialized, len);
    free(serialized);
    *out_len = (uint64_t)len;
    return MPIQ_SUCCESS;
}

static int execute_task_block(const uint8_t *task_bytes, uint64_t len,
                              sample_block_t *out)
{
    MPIQ_Task *task;
    MPIQ_Result *result;
    uint32_t i;
    int rc;

    if (len == 0 || len > MAX_TASK_BYTES) {
        return MPIQ_ERR_PROTOCOL;
    }
    task = MPIQ_Task_deserialize(task_bytes, (size_t)len);
    if (task == NULL) {
        return MPIQ_ERR_PROTOCOL;
    }
    {
        const MPIQ_Circuit *c = MPIQ_Task_circuit(task);
        if (c == NULL) {
            MPIQ_Task_free(task);
            return MPIQ_ERR_PROTOCOL;
        }
        result = MPIQ_Result_create(MPIQ_Task_id(task),
                                    MPIQ_Circuit_n_qubits(c));
    }
    if (result == NULL) {
        MPIQ_Task_free(task);
        return MPIQ_ERR_NOMEM;
    }
    rc = MPIQ_Sim_execute(MPIQ_Task_circuit(task), result);
    MPIQ_Task_free(task);
    if (rc != MPIQ_SUCCESS) {
        MPIQ_Result_free(result);
        return rc;
    }
    memset(out, 0, sizeof(*out));
    out->n_counts = MPIQ_Result_n_counts(result);
    if (out->n_counts > MAX_COUNTS) {
        out->n_counts = MAX_COUNTS;
    }
    for (i = 0; i < (uint32_t)out->n_counts; i++) {
        (void)MPIQ_Result_count(result, i, &out->counts[i].bitstring,
                                &out->counts[i].count);
    }
    MPIQ_Result_free(result);
    return MPIQ_SUCCESS;
}

static int make_active_comm(MPI_Comm world, int world_rank, int world_size,
                            MPI_Comm *active)
{
    MPI_Group world_group = MPI_GROUP_NULL;
    MPI_Group group = MPI_GROUP_NULL;
    int *ranks;
    int i;
    int rc;

    *active = MPI_COMM_NULL;
    if (g_active_workers <= 0 || g_active_workers >= world_size) {
        return MPI_ERR_ARG;
    }
    if (g_active_workers == world_size - 1) {
        *active = world;
        return MPI_SUCCESS;
    }
    if (world_rank > g_active_workers) {
        return MPI_SUCCESS;
    }
    ranks = (int *)malloc((size_t)(g_active_workers + 1) * sizeof(int));
    if (ranks == NULL) {
        return MPI_ERR_NO_MEM;
    }
    for (i = 0; i <= g_active_workers; i++) {
        ranks[i] = i;
    }
    rc = MPI_Comm_group(world, &world_group);
    if (rc == MPI_SUCCESS) {
        rc = MPI_Group_incl(world_group, g_active_workers + 1, ranks, &group);
    }
    if (rc == MPI_SUCCESS) {
        rc = MPI_Comm_create_group(world, group, 0, active);
    }
    if (group != MPI_GROUP_NULL) {
        (void)MPI_Group_free(&group);
    }
    if (world_group != MPI_GROUP_NULL) {
        (void)MPI_Group_free(&world_group);
    }
    free(ranks);
    return rc;
}

static int run_controller(MPI_Comm active, int active_rank, int active_size)
{
    int n_workers = active_size - 1;
    uint8_t *task_block = NULL;
    sample_block_t *send_block = NULL;
    sample_block_t *recv_blocks = NULL;
    uint32_t shots;
    uint64_t expected;
    int round;
    int rc = MPI_SUCCESS;

    if (active_rank != 0 || n_workers < 1) {
        return MPI_ERR_ARG;
    }
    {
        MPIQ_Circuit *c = build_ghz(1);
        double fidelity = 0.0;
        int vrc = c != NULL ? MPIQ_Sim_ghz_fidelity(c, &fidelity)
                            : MPIQ_ERR_NOMEM;
        MPIQ_Circuit_free(c);
        if (vrc != MPIQ_SUCCESS || fidelity < 0.999999) {
            return MPI_ERR_OTHER;
        }
        printf("sampling: ghz_statevector_fidelity=%.9f\n", fidelity);
    }
    shots = g_shots;
    if (g_strong_total > 0) {
        if (g_strong_total < (uint64_t)n_workers ||
            g_strong_total % (uint64_t)n_workers != 0) {
            return MPI_ERR_ARG;
        }
        shots = (uint32_t)(g_strong_total / (uint64_t)n_workers);
        expected = g_strong_total;
        printf("sampling: strong mode total_requested=%llu "
               "total_used=%llu shots_per_worker=%u workers=%d\n",
               (unsigned long long)g_strong_total,
               (unsigned long long)expected, shots, n_workers);
    } else {
        expected = (uint64_t)shots * (uint64_t)n_workers;
        printf("sampling: weak mode shots_per_worker=%u workers=%d\n",
               shots, n_workers);
    }
    task_block = (uint8_t *)calloc(MAX_TASK_BYTES, 1);
    send_block = (sample_block_t *)calloc(1, sizeof(*send_block));
    recv_blocks = (sample_block_t *)calloc((size_t)active_size,
                                           sizeof(*recv_blocks));
    if (task_block == NULL || send_block == NULL || recv_blocks == NULL) {
        free(task_block);
        free(send_block);
        free(recv_blocks);
        return MPI_ERR_NO_MEM;
    }
    for (round = 0; round < g_rounds; round++) {
        uint64_t total = 0;
        uint64_t distinct = 0;
        uint64_t keys[64];
        uint64_t counts[64];
        uint64_t task_len = 0;
        double started;
        double built;
        double length_bcast_done;
        double task_bcast_done;
        double gathered;
        double finished;
        int r;
        int counts_ok = 1;

        started = now_ms();
        {
            int trc = fill_task_block(task_block, (uint64_t)round + 1, shots,
                                      &task_len);
            if (trc != MPIQ_SUCCESS) {
                rc = MPI_ERR_OTHER;
                break;
            }
        }
        built = now_ms();
        rc = MPI_Bcast(&task_len, 1, MPI_UINT64_T, 0, active);
        if (rc != MPI_SUCCESS) break;
        length_bcast_done = now_ms();
        rc = MPI_Bcast(task_block, (int)task_len, MPI_BYTE, 0, active);
        if (rc != MPI_SUCCESS) break;
        task_bcast_done = now_ms();
        memset(send_block, 0, sizeof(*send_block));
        rc = MPI_Gather(send_block, (int)sizeof(*send_block), MPI_BYTE,
                        recv_blocks, (int)sizeof(*recv_blocks), MPI_BYTE,
                        0, active);
        if (rc != MPI_SUCCESS) break;
        gathered = now_ms();
        {
            uint64_t ghz_mask = (1ULL << N_QUBITS) - 1ULL;
            for (r = 1; r < active_size; r++) {
                uint64_t block_total = 0;
                uint64_t c;
                if (recv_blocks[r].n_counts == 0 ||
                    recv_blocks[r].n_counts > MAX_COUNTS) {
                    counts_ok = 0;
                    continue;
                }
                for (c = 0; c < recv_blocks[r].n_counts; c++) {
                    uint64_t key = recv_blocks[r].counts[c].bitstring;
                    uint64_t count = recv_blocks[r].counts[c].count;
                    uint64_t k;
                    int found = 0;
                    if (key != 0 && key != ghz_mask) {
                        counts_ok = 0;
                    }
                    block_total += count;
                    for (k = 0; k < distinct; k++) {
                        if (keys[k] == key) {
                            counts[k] += count;
                            found = 1;
                            break;
                        }
                    }
                    if (!found && distinct < 64) {
                        keys[distinct] = key;
                        counts[distinct] = count;
                        distinct++;
                    }
                    total += count;
                }
                if (block_total != (uint64_t)shots) {
                    counts_ok = 0;
                }
            }
            finished = now_ms();
            printf("sampling round %d: total=%llu expected=%llu "
                   "task_bytes=%llu distinct=%llu elapsed=%.3fms "
                   "ghz_counts=%s",
                   round, (unsigned long long)total,
                   (unsigned long long)expected,
                   (unsigned long long)task_len,
                   (unsigned long long)distinct, finished - started,
                   counts_ok ? "pass" : "fail");
            for (r = 0; r < (int)distinct && r < 3; r++) {
                printf(" %llx=%llu", (unsigned long long)keys[r],
                       (unsigned long long)counts[r]);
            }
            printf("\n");
            printf("sampling phase round=%d total_ms=%.6f build_ms=%.6f "
                   "bcast_len_ms=%.6f bcast_task_ms=%.6f gather_ms=%.6f "
                   "verify_ms=%.6f gather_start_ms=%.6f "
                   "gather_end_ms=%.6f\n",
                   round, finished - started, built - started,
                   length_bcast_done - built,
                   task_bcast_done - length_bcast_done,
                   gathered - task_bcast_done, finished - gathered,
                   task_bcast_done, gathered);
            if (!counts_ok || total != expected) {
                rc = MPI_ERR_OTHER;
                break;
            }
        }
    }
    free(task_block);
    free(send_block);
    free(recv_blocks);
    return rc;
}

static int run_worker(MPI_Comm active)
{
    uint8_t *task_block = (uint8_t *)calloc(MAX_TASK_BYTES, 1);
    sample_block_t *result_block =
        (sample_block_t *)calloc(1, sizeof(*result_block));
    int round;
    int rc = MPI_SUCCESS;

    if (task_block == NULL || result_block == NULL) {
        free(task_block);
        free(result_block);
        return MPI_ERR_NO_MEM;
    }
    for (round = 0; round < g_rounds; round++) {
        uint64_t task_len = 0;
        double started;
        double finished;
        rc = MPI_Bcast(&task_len, 1, MPI_UINT64_T, 0, active);
        if (rc != MPI_SUCCESS) break;
        if (task_len == 0 || task_len > MAX_TASK_BYTES) {
            rc = MPI_ERR_ARG;
            break;
        }
        rc = MPI_Bcast(task_block, (int)task_len, MPI_BYTE, 0, active);
        if (rc != MPI_SUCCESS) break;
        started = now_ms();
        {
            int erc = execute_task_block(task_block, task_len, result_block);
            if (erc != MPIQ_SUCCESS) {
                rc = MPI_ERR_OTHER;
                break;
            }
        }
        finished = now_ms();
        rc = MPI_Gather(result_block, (int)sizeof(*result_block), MPI_BYTE,
                        NULL, 0, MPI_BYTE, 0, active);
        if (rc != MPI_SUCCESS) break;
        printf("sampling worker phase round=%d compute_ms=%.6f "
               "compute_end_ms=%.6f\n",
               round, finished - started, finished);
    }
    free(task_block);
    free(result_block);
    return rc;
}

static int run_shadow(MPI_Comm world, int world_rank, uint32_t shots)
{
    MPIQ_Circuit *circuit;
    MPIQ_Result *result;
    MPI_Request stop_req = MPI_REQUEST_NULL;
    unsigned char stop = 0;
    int stopped = 0;
    int rc = MPI_SUCCESS;

    (void)world_rank;
    rc = MPI_Irecv(&stop, 1, MPI_BYTE, 0, TAG_SHADOW_STOP, world,
                   &stop_req);
    if (rc != MPI_SUCCESS) {
        return rc;
    }
    circuit = build_ghz(shots);
    result = MPIQ_Result_create(0, N_QUBITS);
    if (circuit == NULL || result == NULL) {
        MPIQ_Circuit_free(circuit);
        MPIQ_Result_free(result);
        (void)MPI_Request_free(&stop_req);
        return MPI_ERR_NO_MEM;
    }
    while (!stopped) {
        int flag = 0;
        MPI_Status status;
        if (MPIQ_Sim_execute(circuit, result) != MPIQ_SUCCESS) {
            rc = MPI_ERR_OTHER;
            break;
        }
        rc = MPI_Test(&stop_req, &flag, &status);
        if (rc != MPI_SUCCESS) break;
        stopped = flag;
    }
    MPIQ_Circuit_free(circuit);
    MPIQ_Result_free(result);
    return rc;
}

int main(int argc, char **argv)
{
    MPI_Comm world = MPI_COMM_WORLD;
    MPI_Comm active = MPI_COMM_NULL;
    int world_rank;
    int world_size;
    int active_rank = -1;
    int active_size = 0;
    uint32_t shadow_shots;
    int rc;

    load_environment();
    rc = MPI_Init(&argc, &argv);
    if (rc != MPI_SUCCESS) {
        return 1;
    }
    (void)MPI_Comm_rank(world, &world_rank);
    (void)MPI_Comm_size(world, &world_size);
    (void)MPIQ_Sim_set_stream_id((uint64_t)world_rank);
    if (g_active_workers < 1 || g_active_workers >= world_size) {
        fprintf(stderr, "direct sampling: invalid active-worker count\n");
        (void)MPI_Abort(world, 2);
        return 1;
    }
    rc = make_active_comm(world, world_rank, world_size, &active);
    if (rc != MPI_SUCCESS) {
        fprintf(stderr, "direct sampling: active communicator failed (%d)\n",
                rc);
        (void)MPI_Abort(world, rc);
        return 1;
    }
    shadow_shots = g_shots;
    if (g_strong_total > 0) {
        shadow_shots = (uint32_t)(g_strong_total / (uint64_t)g_active_workers);
    }
    if (world_rank > g_active_workers) {
        rc = run_shadow(world, world_rank, shadow_shots);
    } else {
        (void)MPI_Comm_rank(active, &active_rank);
        (void)MPI_Comm_size(active, &active_size);
        if (active_rank == 0) {
            rc = run_controller(active, active_rank, active_size);
            if (rc == MPI_SUCCESS) {
                int i;
                unsigned char stop = 0;
                for (i = g_active_workers + 1; i < world_size; i++) {
                    rc = MPI_Send(&stop, 1, MPI_BYTE, i, TAG_SHADOW_STOP,
                                  world);
                    if (rc != MPI_SUCCESS) break;
                }
            }
        } else {
            rc = run_worker(active);
        }
    }
    {
        int brc = MPI_Barrier(world);
        if (rc == MPI_SUCCESS && brc != MPI_SUCCESS) {
            rc = brc;
        }
    }
    if (active != MPI_COMM_NULL && active != world) {
        (void)MPI_Comm_free(&active);
    }
    (void)MPI_Finalize();
    return rc == MPI_SUCCESS ? 0 : 1;
}
