/*
 * MPI-Q public API.
 *
 * MPI-Q is an MPI-based hybrid programming model for classical-quantum
 * applications.  It extends an MPI communicator with hybrid logical ranks:
 * classical processes and quantum workers share the same communicator,
 * point-to-point semantics, nonblocking requests, and collectives, while a
 * backend abstraction maps quantum tasks onto simulators, mock devices, or
 * a device-plugin ABI validated by a test adapter; vendor adapters can target
 * physical control electronics.
 *
 * MPI-Q does not implement a network transport.  Point-to-point messages and
 * collectives are executed by the underlying MPI implementation.  Applications
 * can let MPI-Q own the MPI lifetime with MPIQ_Init(), or embed MPI-Q in an
 * existing MPI program with MPIQ_Init_mpi().
 *
 * Copyright (C) 2026 MPI-Q authors.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 */
#ifndef MPIQ_MPIQ_H
#define MPIQ_MPIQ_H

#include <mpi.h>
#include <stddef.h>
#include <stdint.h>

#include "mpiq/mpiq_version.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- */
/* Error codes                                                               */
/* ------------------------------------------------------------------------- */

typedef enum {
    MPIQ_SUCCESS = 0,
    MPIQ_ERR_INVALID = -1,
    MPIQ_ERR_NOMEM = -2,
    MPIQ_ERR_IO = -3,
    MPIQ_ERR_TIMEOUT = -4,
    MPIQ_ERR_NOT_FOUND = -5,
    MPIQ_ERR_STATE = -6,
    MPIQ_ERR_PROTOCOL = -7,
    MPIQ_ERR_OVERFLOW = -8,
    MPIQ_ERR_UNSUPPORTED = -9,
    MPIQ_ERR_DEVICE = -10,
    MPIQ_ERR_CALIBRATION = -11,
    MPIQ_ERR_INTERRUPTED = -12,
    MPIQ_ERR_ALREADY_INIT = -13,
    MPIQ_ERR_NOT_INIT = -14,
    MPIQ_ERR_PEER = -15,
    MPIQ_ERR_MPI = -16
} MPIQ_Error;

/* ------------------------------------------------------------------------- */
/* Backend selection                                                         */
/* ------------------------------------------------------------------------- */

typedef enum {
    MPIQ_BACKEND_DEFAULT = 0, /* Use the participant configuration.        */
    MPIQ_BACKEND_NONE = 1,    /* Classical process: no quantum backend.    */
    MPIQ_BACKEND_SIM = 2,     /* Built-in statevector simulator.           */
    MPIQ_BACKEND_MOCK_DEVICE = 3, /* Protocol-level device emulator.       */
    MPIQ_BACKEND_DEVICE = 4   /* Physical control-electronics adapter.     */
} MPIQ_BackendType;

/* ------------------------------------------------------------------------- */
/* Data types                                                                */
/* ------------------------------------------------------------------------- */

/*
 * Typed data types have a fixed element size.  The opaque types
 * (MPIQ_BYTES, MPIQ_WAVEFORM, MPIQ_CIRCUIT, MPIQ_TASK, MPIQ_RESULT) are
 * transported as byte strings; for those, the `count` argument is a byte
 * count.  Use MPIQ_Datatype_size() to obtain the element size.
 */
typedef enum {
    MPIQ_CHAR = 0,
    MPIQ_INT32 = 1,
    MPIQ_INT64 = 2,
    MPIQ_FLOAT = 3,
    MPIQ_DOUBLE = 4,
    MPIQ_BYTES = 5,
    MPIQ_WAVEFORM = 6,
    MPIQ_CIRCUIT = 7,
    MPIQ_TASK = 8,
    MPIQ_RESULT = 9
} MPIQ_Datatype;

/* ------------------------------------------------------------------------- */
/* Ranks and tags                                                            */
/* ------------------------------------------------------------------------- */

typedef enum {
    MPIQ_RANK_CLASSICAL = 0,
    MPIQ_RANK_QUANTUM = 1,
    MPIQ_RANK_ANY = 255
} MPIQ_RankKind;

/*
 * A hybrid logical rank.  Quantum ranks are identified by their qrank, an
 * instance-wide identifier assigned at initialization.  A qrank is stable
 * across communicators derived from the instance world communicator, so the
 * same worker has the same MPIQ_QUANTUM_RANK id in every communicator that
 * contains it.  Classical ranks are identified by their local index in the
 * communicator, which also matches MPI_Comm_rank() for a classical-only
 * communicator.
 *
 * The communicator's participant table resolves the pair (kind, id) to an
 * MPI rank.  A rank that is not a member of the communicator cannot be
 * addressed through that communicator.
 */
typedef struct {
    uint8_t kind; /* MPIQ_RANK_CLASSICAL or MPIQ_RANK_QUANTUM */
    int32_t id;   /* classical local index or quantum qrank     */
} MPIQ_Rank;

#define MPIQ_CLASSICAL_RANK(id_) \
    ((MPIQ_Rank){ (uint8_t)MPIQ_RANK_CLASSICAL, (int32_t)(id_) })
#define MPIQ_QUANTUM_RANK(id_) \
    ((MPIQ_Rank){ (uint8_t)MPIQ_RANK_QUANTUM, (int32_t)(id_) })
#define MPIQ_ANY_SOURCE \
    ((MPIQ_Rank){ (uint8_t)MPIQ_RANK_ANY, -1 })

#define MPIQ_ANY_TAG (-1)

/* ------------------------------------------------------------------------- */
/* Communicators and requests                                               */
/* ------------------------------------------------------------------------- */

typedef struct MPIQ_Comm MPIQ_Comm;
typedef struct MPIQ_Request MPIQ_Request;

#define MPIQ_COMM_NULL ((MPIQ_Comm *)0)
#define MPIQ_UNDEFINED (-1)

/*
 * Status returned by a receive or a completed request.  source_kind and
 * source_id identify the source in the communicator in which the receive was
 * posted, using the same hybrid rank encoding as MPIQ_Rank.
 */
typedef struct {
    int error;       /* MPIQ_SUCCESS or a negative MPIQ_Error     */
    int source_kind; /* MPIQ_RANK_CLASSICAL or MPIQ_RANK_QUANTUM  */
    int source_id;   /* classical local index or quantum qrank    */
    int tag;         /* message tag                               */
    size_t count;    /* elements (bytes for opaque types)         */
} MPIQ_Status;

/* ------------------------------------------------------------------------- */
/* Initialization and finalization                                          */
/* ------------------------------------------------------------------------- */

/*
 * Initialize MPI-Q with an MPI-Q-owned MPI lifetime.
 *
 * If MPI is not initialized, MPI-Q calls MPI_Init_thread() and later
 * MPI_Finalize() from MPIQ_Finalize().  If MPI is already initialized, MPI-Q
 * attaches without taking ownership and leaves MPI initialized.  In both
 * cases the instance world is MPI_COMM_WORLD, the call is collective over
 * MPI_COMM_WORLD, and every rank must call MPIQ_Init().
 *
 * `backend` overrides the backend selected for this process; pass
 * MPIQ_BACKEND_DEFAULT to use the participant configuration (or the automatic
 * single-host layout when no configuration is provided).  `config_path` may
 * be NULL, in which case MPIQ_CONFIG, then "mpiq.json", is consulted; if no
 * configuration exists, rank 0 is classical and the remaining ranks are
 * quantum workers using the simulator backend.
 *
 * The call validates the configuration, assigns qranks, initializes the local
 * backend, and creates the world communicator wrapper.
 */
int MPIQ_Init(int *argc, char ***argv, MPIQ_BackendType backend,
              const char *config_path);

/* Initialize with MPIQ_BACKEND_DEFAULT and a configuration path. */
int MPIQ_Init_ex(int *argc, char ***argv, const char *config_path);

/*
 * Initialize MPI-Q inside an existing MPI program.
 *
 * MPI must already be initialized; MPI-Q never calls MPI_Init() or
 * MPI_Finalize() on this path.  `comm` becomes the instance world: its ranks
 * define the participant indices used by the configuration file, and all
 * operations are collective over `comm`.  MPI-Q duplicates `comm` so the
 * caller remains free to free its own handle after this call; the duplicate
 * is released by MPIQ_Finalize().
 *
 * Every rank in `comm` must call this function.  Ranks outside `comm` do not
 * participate.
 */
int MPIQ_Init_mpi(MPI_Comm comm, MPIQ_BackendType backend,
                  const char *config_path);

/* Finalize the library.  Frees the world communicator and calls
 * MPI_Finalize() only when MPI-Q owned the MPI lifetime. */
int MPIQ_Finalize(void);

/* Abort MPI-Q and, through MPI, the participating processes. */
int MPIQ_Abort(int error_code);

/* Return the instance world communicator.  It is owned by the library. */
MPIQ_Comm *MPIQ_Comm_world(void);

/* Return 1 after successful initialization, 0 otherwise. */
int MPIQ_Initialized(void);

/* Return 1 if MPI-Q initialized MPI itself, 0 if it attached to MPI. */
int MPIQ_Mpi_owned(void);

/* Return the underlying MPI communicator (borrowed, do not free). */
MPI_Comm MPIQ_Comm_mpi(MPIQ_Comm *comm);

/* ------------------------------------------------------------------------- */
/* Communicator management                                                  */
/* ------------------------------------------------------------------------- */

int MPIQ_Comm_rank(MPIQ_Comm *comm, int *rank);
int MPIQ_Comm_size(MPIQ_Comm *comm, int *size);

/* Return the qrank of the local process, or -1 for a classical process. */
int MPIQ_Comm_qrank(MPIQ_Comm *comm, int *qrank);

/*
 * Map a communicator-local index to its hybrid logical rank.  The id of a
 * classical participant is its local index; the id of a quantum participant
 * is its qrank.
 */
int MPIQ_Comm_index_to_rank(MPIQ_Comm *comm, int index, MPIQ_Rank *rank);

/*
 * Split a communicator by color.  Processes with the same color form a new
 * communicator ordered by key (ties are broken by parent index).  A negative
 * color excludes the calling process and sets *newcomm to MPIQ_COMM_NULL.
 * This is collective over `comm`.
 */
int MPIQ_Comm_split(MPIQ_Comm *comm, int color, int key,
                    MPIQ_Comm **newcomm);

/*
 * Create a communicator from an explicit list of parent-communicator ranks.
 * Every rank listed in comm_ranks must call this function with the same list;
 * ranks not listed may call and receive MPIQ_COMM_NULL.  Creation is
 * collective over the listed ranks only.  This is the MPI-Q equivalent of
 * MPI_Comm_create_group and is intended for active-worker subcommunicators.
 */
int MPIQ_Comm_create_group(MPIQ_Comm *comm, const int *comm_ranks, int n,
                           MPIQ_Comm **newcomm);

/* Free a communicator created by split/create_group.  The world communicator
 * is owned by the library and cannot be freed by the application. */
int MPIQ_Comm_free(MPIQ_Comm *comm);

/* ------------------------------------------------------------------------- */
/* Point-to-point communication                                             */
/* ------------------------------------------------------------------------- */

int MPIQ_Send(const void *buf, size_t count, MPIQ_Datatype dtype,
              MPIQ_Rank dest, int tag, MPIQ_Comm *comm);

int MPIQ_Recv(void *buf, size_t count, MPIQ_Datatype dtype,
              MPIQ_Rank src, int tag, MPIQ_Comm *comm, MPIQ_Status *status);

int MPIQ_Isend(const void *buf, size_t count, MPIQ_Datatype dtype,
               MPIQ_Rank dest, int tag, MPIQ_Comm *comm, MPIQ_Request **req);

int MPIQ_Irecv(void *buf, size_t count, MPIQ_Datatype dtype,
               MPIQ_Rank src, int tag, MPIQ_Comm *comm, MPIQ_Request **req);

/*
 * Complete a request.  The request object remains valid until
 * MPIQ_Request_free(); repeated Wait/Test calls return the same status.
 */
int MPIQ_Wait(MPIQ_Request *req, MPIQ_Status *status);
int MPIQ_Test(MPIQ_Request *req, int *completed, MPIQ_Status *status);
int MPIQ_Waitall(size_t n, MPIQ_Request **reqs, MPIQ_Status *statuses);

/* Free a completed request.  A pending request must be completed first. */
int MPIQ_Request_free(MPIQ_Request *req);

/* ------------------------------------------------------------------------- */
/* Collective communication                                                 */
/* ------------------------------------------------------------------------- */

int MPIQ_Bcast(void *buf, size_t count, MPIQ_Datatype dtype,
               MPIQ_Rank root, MPIQ_Comm *comm);

int MPIQ_Scatter(const void *sendbuf, size_t sendcount, MPIQ_Datatype sendtype,
                 void *recvbuf, size_t recvcount, MPIQ_Datatype recvtype,
                 MPIQ_Rank root, MPIQ_Comm *comm);

int MPIQ_Gather(const void *sendbuf, size_t sendcount, MPIQ_Datatype sendtype,
                void *recvbuf, size_t recvcount, MPIQ_Datatype recvtype,
                MPIQ_Rank root, MPIQ_Comm *comm);

int MPIQ_Allgather(const void *sendbuf, size_t sendcount,
                   MPIQ_Datatype sendtype, void *recvbuf,
                   size_t recvcount, MPIQ_Datatype recvtype,
                   MPIQ_Comm *comm);

/* ------------------------------------------------------------------------- */
/* Synchronization                                                          */
/* ------------------------------------------------------------------------- */

int MPIQ_Barrier(MPIQ_Comm *comm);

/* ------------------------------------------------------------------------- */
/* Introspection and error reporting                                        */
/* ------------------------------------------------------------------------- */

int MPIQ_Get_last_error(void);
const char *MPIQ_Get_error_detail(void);
const char *MPIQ_Error_string(int error);
size_t MPIQ_Datatype_size(MPIQ_Datatype dtype);

#ifdef __cplusplus
}
#endif

#endif /* MPIQ_MPIQ_H */
