/* r3d_worker.c -- Internal R3D worker module.
 *
 * Copyright (c) 2025-2026 Le Juez Victor
 *
 * This software is provided 'as-is', without any express or implied warranty.
 * For conditions of distribution and use, see accompanying LICENSE file.
 */

#include "./r3d_worker.h"

#include <string.h>

#include "../common/r3d_thread.h"
#include "../common/r3d_helper.h"

// ========================================
// CONSTANTS
// ========================================

#define MAX_WORKERS 64

// ========================================
// INTERNAL STRUCTS
// ========================================

typedef struct {
    void (*func)(void* userData, int index);
    void* userData;
    int count;
    int next;                       //< Next index to process
    int helpers;                    //< Helpers in the queue or running
} loop_t;

typedef struct {
    r3d_worker_job_t job;           //< Must be the first member
    loop_t* loop;
} loop_helper_t;

// ========================================
// MODULE STATE
// ========================================

static struct r3d_mod_worker {
    thrd_t threads[MAX_WORKERS];
    int threadCount;                //< Constant after initialization
    mtx_t mutex;                    //< Protects what follows
    cnd_t cond;                     //< Signaled when a job is added, or to stop
    cnd_t loopCond;                 //< Signaled when a loop helper is finished
    r3d_worker_job_t* head;
    r3d_worker_job_t* tail;
    bool stop;
} R3D_MOD_WORKER;

#define MOD R3D_MOD_WORKER

// ========================================
// INTERNAL FUNCTIONS
// ========================================

/* Returns null when the thread has to stop */
static r3d_worker_job_t* wait_job(void)
{
    mtx_lock(&MOD.mutex);

    while (MOD.head == NULL && !MOD.stop) cnd_wait(&MOD.cond, &MOD.mutex);

    r3d_worker_job_t* job = MOD.stop ? NULL : MOD.head;
    if (job != NULL)
    {
        MOD.head = job->next;
        if (MOD.head == NULL) MOD.tail = NULL;
    }

    mtx_unlock(&MOD.mutex);

    return job;
}

static int thread_main(void* arg)
{
    (void)arg;

    // NOTE: The job must no longer be used once executed
    for (r3d_worker_job_t* job = wait_job(); job != NULL; job = wait_job()) job->run(job);

    return 0;
}

static void run_loop(loop_t* loop)
{
    while (true)
    {
        mtx_lock(&MOD.mutex);
        int index = (loop->next < loop->count) ? loop->next++ : -1;
        mtx_unlock(&MOD.mutex);

        if (index < 0) break;
        loop->func(loop->userData, index);
    }
}

static void run_loop_helper(r3d_worker_job_t* job)
{
    loop_t* loop = ((loop_helper_t*)job)->loop;
    run_loop(loop);

    // NOTE: The loop must no longer be used once the mutex is unlocked
    mtx_lock(&MOD.mutex);
    loop->helpers--;
    cnd_broadcast(&MOD.loopCond);
    mtx_unlock(&MOD.mutex);
}

/* Removes the helpers of a loop still in the queue, the mutex must be locked */
static void remove_loop_helpers(loop_t* loop)
{
    r3d_worker_job_t* previous = NULL;
    for (r3d_worker_job_t* job = MOD.head; job != NULL; job = job->next)
    {
        if (job->run != run_loop_helper || ((loop_helper_t*)job)->loop != loop)
        {
            previous = job;
            continue;
        }

        if (previous) previous->next = job->next;
        else MOD.head = job->next;
        if (MOD.tail == job) MOD.tail = previous;
        loop->helpers--;
    }
}

// ========================================
// MODULE FUNCTIONS
// ========================================

bool r3d_worker_init(void)
{
    memset(&MOD, 0, sizeof(MOD));

    if (mtx_init(&MOD.mutex, mtx_plain) != thrd_success) return false;
    if (cnd_init(&MOD.cond) != thrd_success)
    {
        mtx_destroy(&MOD.mutex);
        return false;
    }

    if (cnd_init(&MOD.loopCond) != thrd_success)
    {
        cnd_destroy(&MOD.cond);
        mtx_destroy(&MOD.mutex);
        return false;
    }

    // One core is left to the main thread
    int wanted = R3D_CLAMP(r3d_get_cpu_count() - 1, 1, MAX_WORKERS);
    int count = 0;
    while (count < wanted && thrd_create(&MOD.threads[count], thread_main, NULL) == thrd_success) count++;

    if (count == 0)
    {
        cnd_destroy(&MOD.loopCond);
        cnd_destroy(&MOD.cond);
        mtx_destroy(&MOD.mutex);
        return false;
    }

    MOD.threadCount = count;

    return true;
}

void r3d_worker_quit(void)
{
    if (MOD.threadCount == 0) return;

    mtx_lock(&MOD.mutex);
    MOD.stop = true;
    cnd_broadcast(&MOD.cond);
    mtx_unlock(&MOD.mutex);

    for (int i = 0; i < MOD.threadCount; i++) thrd_join(MOD.threads[i], NULL);

    cnd_destroy(&MOD.loopCond);
    cnd_destroy(&MOD.cond);
    mtx_destroy(&MOD.mutex);

    memset(&MOD, 0, sizeof(MOD));
}

int r3d_worker_count(void)
{
    return MOD.threadCount;
}

void r3d_worker_submit(r3d_worker_job_t* job, bool urgent)
{
    mtx_lock(&MOD.mutex);

    if (urgent)
    {
        job->next = MOD.head;
        MOD.head = job;
        if (MOD.tail == NULL) MOD.tail = job;
    }
    else
    {
        job->next = NULL;
        if (MOD.tail) MOD.tail->next = job;
        else MOD.head = job;
        MOD.tail = job;
    }

    cnd_signal(&MOD.cond);
    mtx_unlock(&MOD.mutex);
}

void r3d_worker_parallel_for(void (*func)(void* userData, int index), void* userData, int count)
{
    loop_helper_t helpers[MAX_WORKERS];
    int helperCount = R3D_CLAMP(count - 1, 0, MOD.threadCount);
    loop_t loop = {.func = func, .userData = userData, .count = count, .helpers = helperCount};

    for (int i = 0; i < helperCount; i++)
    {
        helpers[i] = (loop_helper_t) {.job.run = run_loop_helper, .loop = &loop};
        r3d_worker_submit(&helpers[i].job, true);
    }

    run_loop(&loop);

    // Nothing is left to start, only the running helpers have to be waited for
    mtx_lock(&MOD.mutex);
    remove_loop_helpers(&loop);
    while (loop.helpers > 0) cnd_wait(&MOD.loopCond, &MOD.mutex);
    mtx_unlock(&MOD.mutex);
}
