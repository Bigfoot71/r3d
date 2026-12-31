/* r3d_worker.h -- Internal R3D worker module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#ifndef R3D_MODULE_WORKER_H
#define R3D_MODULE_WORKER_H

#include <stdbool.h>

// ========================================
// MODULE STRUCTS
// ========================================

/*
 * Unit of work, to be embedded in a structure containing its parameters.
 * It must remain valid until it is executed, but can release itself.
 */
typedef struct r3d_worker_job {
    void (*run)(struct r3d_worker_job* job);
    struct r3d_worker_job* next;        //< Used by the module
} r3d_worker_job_t;

// ========================================
// MODULE FUNCTIONS
// ========================================

/*
 * Module init, starts the threads (called once during R3D_Init)
 * They sleep as long as there is no job.
 */
bool r3d_worker_init(void);

/*
 * Module deinit, waits for the running jobs and stops the threads (called once during R3D_Close)
 * The jobs still in the queue are not executed, their owner has to release them afterwards.
 */
void r3d_worker_quit(void);

/* Number of threads */
int r3d_worker_count(void);

/* Adds a job to the queue, before the others if it is urgent. Can be called from any thread */
void r3d_worker_submit(r3d_worker_job_t* job, bool urgent);

/*
 * Calls a function in parallel for each index from 0 to count - 1, and waits for the end.
 * The calling thread takes part in it, so it never waits for the other jobs.
 */
void r3d_worker_parallel_for(void (*func)(void* userData, int index), void* userData, int count);

#endif // R3D_MODULE_WORKER_H
