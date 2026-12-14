#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "mapreduce-utils.h"
#include "mapreduce-pack.h"
#include "rpc/pack.h"
#include "data_structures/set.h"

// TODO? have worker get number of reduce tasks from server in getTask() for FUNC_MAP
// to avoid inconsistencies between server and workers

#define TASK_TIMEOUT 10 // seconds
#define CHECK_INTERVAL 10

struct Tasks {
    Task * data;
    uint32_t len, cap;
};

typedef struct {
    pthread_mutex_t mutex;
    struct Tasks mapTasks, reduceTasks;

    int nReduce;
    WorkerId nworkers;
} Server;

void serverInit(Server * s, const char ** inputs, int numInputs);
void serverFree(Server * s);
void addTask(struct Tasks * tasks, Task task);
void * startRequeueLoop(void * arg);

RpcInt registerWorker(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest *);
RpcInt getTask(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest *);
RpcInt completeTask(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest *);

Proc * procs[] = {
    registerWorker,
    getTask,
    completeTask,
};
const uint32_t nprocs = LENGTH(procs);

int main(int argc, char ** argv)
{
    int ret;
    pthread_t rpc, requeuer;
    Server s;

    if (argc < 3)
        die("usage: mapreduce-server <port> <inputfile> ...");

    serverInit(&s, (const char **)&argv[2], argc - 2);

    ret = pthread_create(&requeuer, NULL, &startRequeueLoop, &s);
    if (ret != 0)
        die("pthread_create requeuer: %d", ret);

    RpcServer(&rpc, argv[1], procs, nprocs, &s);

    pthread_join(rpc, NULL);
    printf("server: all tasks completed, exiting\n");

    pthread_cancel(requeuer);
    serverFree(&s);
    return 0;
}

static void requeueTasks(struct Tasks * tasks, time_t now)
{
    for (uint32_t i = 0; i < tasks->len; i++) {
        Task * t = &tasks->data[i];
        if (t->status == TASK_INPROGRESS) {
            int64_t time_elapsed = difftime(now, t->startedAt);
            if (time_elapsed > 0 && time_elapsed > TASK_TIMEOUT) {
                printf("server: requeueing stale %s task %ld from worker(%ld) after %ld seconds\n",
                       t->funcType == FUNC_MAP ? "map" : "reduce",
                       t->id, t->workerId, time_elapsed);
                t->status = TASK_IDLE;
                t->workerId = 0;
            }
        }
    }
}

void requeueStalled(Server * s)
{
    pthread_mutex_lock(&s->mutex);

    time_t now = time(NULL);
    requeueTasks(&s->mapTasks, now);
    requeueTasks(&s->reduceTasks, now);

    pthread_mutex_unlock(&s->mutex);
}

void * startRequeueLoop(void * arg)
{
    Server * s = arg;
    struct timespec interval = { .tv_sec = CHECK_INTERVAL };
    while (1)
    {
        nanosleep(&interval, NULL); // surely no errors?
        requeueStalled(s);
    }
    return NULL;
}

// split [inputs] into MIN(numMapTasks, combined line numbers) Tasks
static void buildMapTasks(struct Tasks * mapTasks, const char ** inputs,
                          int numInputs, int numMapTasks)
{
    off_t totalSize = 0;

    for (int i = 0; i < numInputs; i++)
    {
        struct stat stat_buf;
        if (stat(inputs[i], &stat_buf) == -1)
            die("could not stat '%s':", inputs[i]);
        if (__builtin_add_overflow(totalSize, stat_buf.st_size, &totalSize))
            die("integer overflow summing file sizes"); // necessary?
    }

    off_t splitSize = MIN(1, totalSize / numMapTasks);

    for (int i = 0; i < numInputs; i++)
    {
        int fd = open(inputs[i], O_RDONLY);
        if (fd == -1) die("could not open '%s':", inputs[i]);

        off_t size = lseek(fd, 0, SEEK_END);
        if (size == -1) die("could not get file length:");
        else if (size == 0) die("file '%s' cannot be empty", inputs[i]);

        const char * data = mmap(0, size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (data == MAP_FAILED) die("could not perform mmap:");

        off_t pos = 0;
        while (pos < size)
        {
            off_t end = pos + splitSize;
            if (end < size)
                for (; end < size && data[end] != '\n'; end++);

            addTask(mapTasks, (Task) {
                .id = mapTasks->len,
                .status = TASK_IDLE,
                .funcType = FUNC_MAP,
                .inputPath = inputs[i],
                .inputOffset = pos,
                .inputLength = end - pos,
            });

            pos = end + 1;
        }

        if (munmap((void *)data, size) == -1) die("could not perform munmap:");
        if (close(fd) == -1) die("could not close fd:");
    }
}

void serverInit(Server * s, const char ** inputs, int numInputs)
{
    *s = (Server){};

    s->nworkers = 0;
    pthread_mutex_init(&s->mutex, NULL);

    buildMapTasks(&s->mapTasks, inputs, numInputs, numMapTasks());

    s->nReduce = numReduceTasks();
    for (int i = 0; i < s->nReduce; i++)
    {
        addTask(&s->reduceTasks, (Task){
            .id = i,
            .status = TASK_IDLE,
            .funcType = FUNC_REDUCE,
        });
    }
}

void addTask(struct Tasks * tasks, Task task)
{
    ARRAY_APPEND(tasks->data, tasks->len, tasks->cap, task, sizeof(Task));
}

static bool allDone(struct Tasks * tasks) {
    for (uint32_t i = 0; i < tasks->len; i++)
        if (tasks->data[i].status != TASK_DONE)
            return false;
    return true;
}

static Task * assignFrom(struct Tasks * tasks, WorkerId workerId,
                         const char * host, const char * port)
{
    for (uint32_t i = 0; i < tasks->len; i++) {
        Task * t = &tasks->data[i];
        if (t->status == TASK_IDLE) {
            t->status = TASK_INPROGRESS;
            t->workerId = workerId;
            strncpy(t->workerAddr.host, host, sizeof t->workerAddr.host);
            strncpy(t->workerAddr.port, port, sizeof t->workerAddr.port);
            t->startedAt = time(NULL);
            return t;
        }
    }
    return NULL;
}

void makeMapOutputs(Server * s, Task * task)
{
    // set of worker id's, since each worker will return all mapOutputs at once
    Set set;
    SetInit(&set);

    uint32_t capacity = 0;
    for (uint32_t i = 0; i < s->mapTasks.len; i++) {
        Task * t = &s->mapTasks.data[i];
        if (t->workerId != 0 && !SetContains(&set, t->workerId)) {
            SetInsert(&set, t->workerId);
            ARRAY_APPEND(task->mapOutputs, task->numMapOutputs, capacity,
                         t->workerAddr, sizeof(WorkerAddr));
        }
    }

    SetFree(&set);
}

Task * assign(Server * s, WorkerId workerId, const char * addr,
              const char * port)
{
    pthread_mutex_lock(&s->mutex);

    Task * task = assignFrom(&s->mapTasks, workerId, addr, port);
    if (task != NULL) {
        printf("server: assigned map task %ld to worker(%ld)\n", task->id, workerId);
        goto exit;
    }

    if (allDone(&s->mapTasks)) {
        task = assignFrom(&s->reduceTasks, workerId, addr, port);
        if (task != NULL) {
            freeMapOutputs(task); // if any
            makeMapOutputs(s, task);
            printf("server: assigned reduce task %ld to worker(%ld)\n", task->id, workerId);
            goto exit;
        }
    }

exit:
    pthread_mutex_unlock(&s->mutex);
    return task;
}

void complete(Server * s, CompleteTaskArg * t)
{
    pthread_mutex_lock(&s->mutex);

    struct Tasks * tasks = &s->mapTasks;
    if (t->type == FUNC_REDUCE) {
        tasks = &s->reduceTasks;
    }

    if (t->taskId == INVALID_TASK_ID || t->taskId > tasks->len)
        goto exit;

    Task * stored = &tasks->data[t->taskId];
    if (stored->status == TASK_INPROGRESS && stored->workerId == t->workerId) {
        stored->status = TASK_DONE;
        printf("server: worker(%ld) completed %s task %ld\n",
                t->workerId, t->type == FUNC_MAP ? "map" : "reduce", t->taskId);

        if (t->type == FUNC_REDUCE && allDone(&s->reduceTasks)) {
            pthread_mutex_unlock(&s->mutex);
            pthread_exit(NULL);
        }
    }

exit:
    pthread_mutex_unlock(&s->mutex);
}

RpcInt registerWorker(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r)
{
    Server * s = r->arg;

    char port[WORKER_ADDR_PORT_LEN] = {};
    if (!unpack(buf, argslen, STR(WORKER_ADDR_PORT_LEN)"s", port))
        return 0;

    WorkerId id;
    pthread_mutex_lock(&s->mutex);
    id = ++s->nworkers;
    pthread_mutex_unlock(&s->mutex);

    printf("server: registered worker(%ld)\n", id);

    return pack(buf, buflen, "ql", id, s->nReduce);
}

RpcInt getTask(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r)
{
    Server * s = r->arg;

    WorkerId id = 0;
    char port[WORKER_ADDR_PORT_LEN] = {};
    if (unpackGetTaskArg(buf, argslen, &id, port) == 0 || id == 0)
        return 0;

    errno = 0;
    uint32_t portnum = strtol(port, NULL, 10);
    if (errno == ERANGE || portnum > 65535) return 0;

    Task * t = assign(s, id, r->host, port);
    Task reply;
    if (t != NULL)
        reply = *t;
    else
        reply = (Task){ .id = INVALID_TASK_ID };

    return packTask(buf, buflen, &reply);
}

RpcInt completeTask(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r)
{
    (void)buflen;
    Server * s = r->arg;

    CompleteTaskArg arg;
    if (!unpackCompleteTaskArg(buf, argslen, &arg))
        return 0;

    complete(s, &arg);
    return 0;
}

void serverFree(Server * s)
{
    pthread_mutex_destroy(&s->mutex);

    for (uint32_t i = 0; i < s->mapTasks.len; i++)
        freeMapOutputs(&s->mapTasks.data[i]);
    free(s->mapTasks.data);

    for (uint32_t i = 0; i < s->reduceTasks.len; i++)
        freeMapOutputs(&s->reduceTasks.data[i]);
    free(s->reduceTasks.data);

    *s = (Server){0};
}
