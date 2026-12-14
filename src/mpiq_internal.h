/*
 * MPI-Q internal definitions.
 *
 * MPI-Q uses MPI for inter-process communication.  This header declares the
 * runtime and communicator state, hybrid rank resolution, configuration
 * structures, serialization helpers, and error/logging utilities shared by
 * the implementation.  It contains no network transport or wire protocol.
 *
 * Copyright (C) 2026 MPI-Q authors.
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MPIQ_INTERNAL_H
#define MPIQ_INTERNAL_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <mpi.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "mpiq/mpiq.h"
#include "mpiq/mpiq_backend.h"
#include "mpiq/mpiq_circuit.h"
#include "mpiq/mpiq_mock_device.h"
#include "mpiq/mpiq_sim.h"
#include "mpiq/mpiq_task.h"
#include "mpiq/mpiq_waveform.h"

#define MPIQ_DEFAULT_MAX_PAYLOAD (64u * 1024u * 1024u)

/* ------------------------------------------------------------------------- */
/* Configuration                                                             */
/* ------------------------------------------------------------------------- */

typedef struct {
    int kind;             /* MPIQ_RANK_CLASSICAL / MPIQ_RANK_QUANTUM */
    int qrank;            /* -1 for classical participants             */
    char backend[32];     /* backend name, "none" for classical        */
    char *backend_config_json; /* owned, may be NULL                   */
} mpiq_participant_config_t;

typedef struct {
    int world_size;
    int log_level;        /* MPI-Q log level, -1 when unspecified      */
    mpiq_participant_config_t *participants;
    char *sim_config_json;    /* owned, may be NULL */
    char *mock_config_json;   /* owned, may be NULL */
    char *device_config_json; /* owned, may be NULL */
} mpiq_config_t;

/*
 * Load and validate a configuration for a world of `world_size` ranks.
 * `path == NULL` selects MPIQ_CONFIG, then "mpiq.json", then the automatic
 * single-host layout.  The returned participant array always has world_size
 * entries.
 */
int mpiq_config_load(const char *path, int world_size, mpiq_config_t **out,
                     char *err, size_t err_cap);
void mpiq_config_free(mpiq_config_t *cfg);
const mpiq_participant_config_t *mpiq_config_participant(
    const mpiq_config_t *cfg, int rank);

/* ------------------------------------------------------------------------- */
/* Runtime and communicator objects                                          */
/* ------------------------------------------------------------------------- */

typedef struct mpiq_runtime mpiq_runtime_t;

struct MPIQ_Comm {
    MPI_Comm mpi;          /* owned duplicate */
    int rank;              /* local index */
    int size;
    int *kinds;            /* size entries, indexed by local index */
    int *qranks;           /* size entries, qrank or -1 */
    int n_classical;
    int is_world;          /* borrowed from runtime, not freed by user */
    _Atomic int refcount;
    struct MPIQ_Comm *next;/* world registry */
};

struct MPIQ_Request {
    MPI_Request mpi;       /* MPI_REQUEST_NULL after completion */
    int kind;              /* 0 = send, 1 = receive */
    int state;             /* 0 = pending, 1 = complete, 2 = error */
    int error;
    int tag;
    size_t count;
    MPIQ_Datatype dtype;
    MPIQ_Status status;
    MPIQ_Comm *comm;       /* reference held until request is freed */
    size_t capacity;       /* receive capacity in elements/bytes */
};

struct mpiq_runtime {
    mpiq_config_t *config;
    int rank;              /* rank in the instance world */
    int size;              /* size of the instance world */
    int kind;              /* local MPIQ_RankKind */
    int qrank;             /* -1 for classical */
    int owns_mpi;          /* MPI-Q called MPI_Init_thread */
    int owns_mpi_comm;     /* runtime holds the base MPI communicator */
    MPI_Comm base_comm;    /* borrowed caller communicator for Init_mpi */
    const MPIQ_BackendOps *backend;
    int backend_inited;
    char *backend_config_json;
    int tag_ub;
    MPIQ_Comm *world;
    int last_error;
    char error_detail[512];
};

mpiq_runtime_t *mpiq_rt_current(void);
void mpiq_rt_set_current(mpiq_runtime_t *rt);
int mpiq_runtime_init(MPI_Comm comm, int owns_mpi,
                      MPIQ_BackendType backend_override,
                      const char *config_path, mpiq_runtime_t **out);
void mpiq_runtime_destroy(mpiq_runtime_t *rt);
int mpiq_runtime_owned(void);

/* ------------------------------------------------------------------------- */
/* Communicators and hybrid ranks                                            */
/* ------------------------------------------------------------------------- */

int mpiq_comm_wrap(MPI_Comm mpi, int is_world, int local_kind,
                   int local_qrank, MPIQ_Comm **out);
void mpiq_comm_ref(MPIQ_Comm *comm);
void mpiq_comm_release(MPIQ_Comm *comm);
int mpiq_comm_local_index(MPIQ_Comm *comm);
int mpiq_comm_index_rank(MPIQ_Comm *comm, int index, MPIQ_Rank *rank);
int mpiq_comm_resolve(MPIQ_Comm *comm, MPIQ_Rank rank, int *local_index);
int mpiq_comm_rank_from_local(MPIQ_Comm *comm, int local_index,
                              MPIQ_Rank *rank);
int mpiq_status_from_mpi(MPIQ_Comm *comm, const MPI_Status *mpi_status,
                         MPIQ_Datatype dtype, MPIQ_Status *status);

/* ------------------------------------------------------------------------- */
/* MPI helpers                                                               */
/* ------------------------------------------------------------------------- */

int mpiq_datatype_to_mpi(MPIQ_Datatype dtype, MPI_Datatype *mpi_type,
                         size_t *unit_size);
int mpiq_check_count(size_t count, size_t unit_size);
int mpiq_check_tag(int tag, int allow_any);
int mpiq_set_mpi_error(int mpi_rc, const char *where);
int mpiq_mpi_tag_ub(void);

/* ------------------------------------------------------------------------- */
/* Serialization helpers (circuit, task, waveform, result)                   */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} mpiq_buffer_t;

void mpiq_buffer_init(mpiq_buffer_t *b);
void mpiq_buffer_free(mpiq_buffer_t *b);
int mpiq_buffer_reserve(mpiq_buffer_t *b, size_t extra);
int mpiq_buffer_append(mpiq_buffer_t *b, const void *data, size_t len);
int mpiq_buffer_append_u8(mpiq_buffer_t *b, uint8_t v);
int mpiq_buffer_append_u16(mpiq_buffer_t *b, uint16_t v);
int mpiq_buffer_append_u32(mpiq_buffer_t *b, uint32_t v);
int mpiq_buffer_append_u64(mpiq_buffer_t *b, uint64_t v);
int mpiq_buffer_append_f64(mpiq_buffer_t *b, double v);
int mpiq_buffer_append_str(mpiq_buffer_t *b, const char *s);

uint16_t mpiq_get_u16(const uint8_t *p);
uint32_t mpiq_get_u32(const uint8_t *p);
uint64_t mpiq_get_u64(const uint8_t *p);
void mpiq_put_u16(uint8_t *p, uint16_t v);
void mpiq_put_u32(uint8_t *p, uint32_t v);
void mpiq_put_u64(uint8_t *p, uint64_t v);

int mpiq_serialize_envelope(mpiq_buffer_t *body, uint32_t magic,
                            uint32_t version, void **out, size_t *len);
int mpiq_deserialize_envelope(const void *buf, size_t len, uint32_t magic,
                              uint32_t version, const uint8_t **body,
                              size_t *body_len);
uint64_t mpiq_f64_bits(double v);
double mpiq_bits_f64(uint64_t bits);
uint32_t mpiq_hash_bytes(const void *data, size_t len, uint32_t seed);
int64_t mpiq_now_us(void);
void mpiq_sleep_us(uint64_t us);

/* ------------------------------------------------------------------------- */
/* Logging                                                                   */
/* ------------------------------------------------------------------------- */

typedef enum {
    MPIQ_LOG_ERROR = 0,
    MPIQ_LOG_WARN = 1,
    MPIQ_LOG_INFO = 2,
    MPIQ_LOG_DEBUG = 3,
    MPIQ_LOG_TRACE = 4
} mpiq_log_level_t;

void mpiq_log_set_level(int level);
int mpiq_log_get_level(void);
void mpiq_log_set_rank(int rank);
void mpiq_log(mpiq_log_level_t level, const char *file, int line,
              const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 4, 5)))
#endif
    ;

#define MPIQ_LOG_ERROR(...) \
    mpiq_log(MPIQ_LOG_ERROR, __FILE__, __LINE__, __VA_ARGS__)
#define MPIQ_LOG_WARN(...) \
    mpiq_log(MPIQ_LOG_WARN, __FILE__, __LINE__, __VA_ARGS__)
#define MPIQ_LOG_INFO(...) \
    mpiq_log(MPIQ_LOG_INFO, __FILE__, __LINE__, __VA_ARGS__)
#define MPIQ_LOG_DEBUG(...) \
    mpiq_log(MPIQ_LOG_DEBUG, __FILE__, __LINE__, __VA_ARGS__)
#define MPIQ_LOG_TRACE(...) \
    mpiq_log(MPIQ_LOG_TRACE, __FILE__, __LINE__, __VA_ARGS__)

/* ------------------------------------------------------------------------- */
/* Error handling                                                            */
/* ------------------------------------------------------------------------- */

int mpiq_set_error(int error, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
void mpiq_clear_error(void);

/* Register the built-in backends.  Idempotent. */
void mpiq_backend_register_builtins(void);

/* Built-in backend operations. */
extern const MPIQ_BackendOps mpiq_sim_backend_ops;
extern const MPIQ_BackendOps mpiq_mock_device_backend_ops;
extern const MPIQ_BackendOps mpiq_device_stub_ops;

#endif /* MPIQ_INTERNAL_H */
