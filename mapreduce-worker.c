#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "mapreduce-utils.h"
#include "mapreduce-pack.h"
#include "rpc/client.h"
#include "data_structures/set.h"
#include "data_structures/heap.h"

#define POLL_INTERVAL 200 // milliseconds
#define MAX_DAIL_MISSES 10

// lists of files with mapOutputs
// NOTE: mapOutputs are split into [Worker->nReduce] partitions
typedef struct {
    char ** files;
    uint32_t len, cap;
} PartFile;

typedef struct {
    pthread_mutex_t mutex;
    WorkerId id;
    const char * port;

    int (*map)(char * data, uint64_t len, Results * results);
    int (*reduce)(const char * key, Result * values, uint32_t valuesLen,
                  char * outBuf, int outBufLen);

    uint32_t nReduce;
    PartFile * partFiles;

    const char * serverAddress;
    const char * serverPort;
} Worker;

// A view into a section of a file, created with `mmap(2)`
// NOTE: [data] points to the start of the file, since file offsets must be
// page-aligned.
typedef struct {
    char * data;
    uint64_t offset, length;
    off_t size;
} Split;

typedef struct {
    // The most recent Result from [next], must be the first element since
    // `ResultSource` is cast into a `Result` to be sorted in the `Heap` in
    // kwayMerge()
    Result res;

    // A function that lazily yields a [Result] from [data] (file, etc), [arg]
    // is an arbitrary argument.
    // Returns true on success, false when there are no more [Result]s.
    bool (*next)(void * data, void * arg, Result * dest);
    void * data;
} ResultSource;

void workerInit(Worker * w, MapFunc * map, ReduceFunc * reduce, char * port,
                const char * serverAddress, const char * serverPort);
void workerFree(Worker * w);
void Run(Worker * w);
void runMap(Worker * w, Task * t);
void runReduce(Worker * w, Task * t, Arena * arena);
void complete(Worker * w, Task * t);
Split newSplit(const char * path, uint64_t offset, uint64_t length);
void freeSplit(Split * s);
// combine multiple already sorted [ResultSource]s into a final sorted array.
// good visualization: https://www.youtube.com/watch?v=Xo54nlPHSpg
// although a heap is used here instead of a tournament tree.
void kwayMerge(ResultSource * sources, uint32_t len, void * sourceArg,
               priorityFn * fn, void (*emit)(Result *, void *),
               void * emitArg);

RpcInt GetMapOutputs(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r);

Proc * procs[] = {
    GetMapOutputs,
};
const uint32_t nprocs = LENGTH(procs);

const struct timespec poll_interval = { .tv_nsec = POLL_INTERVAL * 1'000'000 /* to ms */ };

int main(int argc, char * argv[])
{
    Worker w;
    MapFunc * map;
    ReduceFunc * reduce;
    char * err;
    void * pluginHandle;
    pthread_t rpc;

    if (argc != 5)
        die("usage: mapreduce-worker <funcplugin.so> <worker port> <server address> <server port>");

    pluginHandle = dlopen(argv[1], RTLD_LAZY);
    if (pluginHandle == NULL) die("error loading funcplugin: %s", dlerror());

    // bypass warning: ISO C forbids assignment between function pointer and ‘void *’ [-Wpedantic]
    *(void **)(&map) = dlsym(pluginHandle, "map");
    if ((err = dlerror()) != NULL) die(err);
    *(void **)(&reduce) = dlsym(pluginHandle, "reduce");
    if ((err = dlerror()) != NULL) die(err);

    workerInit(&w, map, reduce, argv[2], argv[3], argv[4]);

    RpcServer(&rpc, w.port, procs, nprocs, &w);
    Run(&w);

    pthread_cancel(rpc);
    workerFree(&w);
    dlclose(pluginHandle);
    return 0;
}

void Run(Worker * w)
{
    Arena arena = arena_new();
    uint8_t buf[1024];
    RpcInt len;

    Task reply;

    uint32_t misses = 0;
    int err;

    while (1) {
        if ((len = packGetTaskArg(buf, sizeof buf, w->id, w->port)) == 0)
            die("Run: could not packWorkerId");

        if ((err = RpcCall(w->serverAddress, w->serverPort, 1, &len, buf, sizeof buf)) != 0
                || len == 0)
        {
            misses++;
            if (misses > MAX_DAIL_MISSES) {
                die("worker(%ld): exiting, server unreachable (RpcCall err: %d, errno: %s)",
                    w->id, err, strerror(errno));
            }
            nanosleep(&poll_interval, NULL);
            continue;
        }
        misses = 0;

        if (!unpackTask(buf, len, &reply, &arena))
            die("Run: could not unpackTask");

        if (reply.id == INVALID_TASK_ID)
        {
            sleep(1);
        }
        else if (reply.funcType == FUNC_MAP)
        {
            runMap(w, &reply);
        }
        else if (reply.funcType == FUNC_REDUCE)
        {
            runReduce(w, &reply, &arena);
        }

        arena_reset(&arena);
    }
    arena_free(&arena);
}

Split newSplit(const char * path, uint64_t offset, uint64_t length)
{
    int fd = open(path, O_RDONLY);
    if (fd == -1) die("could not open '%s':", path);

    off_t size = lseek(fd, 0, SEEK_END);
    if (size == -1) die("could not get file length:");
    else if (size == 0) die("file '%s' cannot be empty", path);

    if ((off_t)(offset + length) > size)
        die("file split greater than file size");

    if (length != 0)
        size = offset + length;

    char * data = mmap(0, size, PROT_READ|PROT_WRITE, MAP_PRIVATE, fd, 0);
    if (data == MAP_FAILED) die("could not perform mmap:");

    // https://stackoverflow.com/a/24424539
    if (close(fd) == -1) die("could not close fd:");

    return (Split){
        .data = data,
        .offset = offset,
        .length = length,
        .size = size,
    };
}

void freeSplit(Split * s)
{
    if (munmap(s->data, s->size)) die("could not perform munmap:");
    *s = (Split){0};
}

static uint32_t partition(const char * key, uint32_t n) {
    // 32-bit FNV-1a hash
    uint32_t hash = 2166136261;
    for (const char * p = key; *p; ++p) {
        hash ^= (uint32_t)(unsigned char)(*p);
        hash *= 16777619;
    }
    return hash % n;
}

static void writePartitions(Worker * w, uint64_t mapTaskId, Results * partitions)
{
    for (uint32_t p = 0; p < w->nReduce; p++)
    {
        Results * part = &partitions[p];
        if (part->len == 0) continue;

        qsort(part->data, part->len, sizeof(Result), resultLessThan);

        char * name;
        if (asprintf(&name, "mapreduce-part-%ld-%ld-%d", w->id, mapTaskId, p) == -1)
            die("writePartitions asprintf:");

        FILE * file = fopen(name, "a");
        if (file == NULL) die("writePartitions: could not open file:");

        uint8_t buf[2048];
        uint32_t n = packResults(buf, sizeof buf, part);
        if (n == 0) die("writePartitions: could not packResults");

        if (fwrite(buf, n, 1, file) != 1)
            die("writePartitions: fwrite: %d", ferror(file));

        pthread_mutex_lock(&w->mutex);
        PartFile * pf = &w->partFiles[p];
        ARRAY_APPEND(pf->files, pf->len, pf->cap, name, sizeof(char *));
        pthread_mutex_unlock(&w->mutex);

        if (fclose(file) != 0) die("writePartitions: could not close file:");
    }
}

void complete(Worker * w, Task * t)
{
    (void)w;

    uint8_t buf[1024];
    RpcInt argslen = packCompleteTaskArg(buf, sizeof buf, t);
    if (argslen == 0) die("complete: could not packCompleteTaskArg");

    int err = RpcCall(w->serverAddress, w->serverPort, 2, &argslen, buf, sizeof buf);
    if (err != 0) {
        printf("worker(%ld): could not report completion of task %ld: %d\n", w->id, t->id, err);
    }
}

void runMap(Worker * w, Task * t)
{
    printf("worker(%ld): running map task %ld (%s [%ld-%ld])\n",
           w->id, t->id, t->inputPath, t->inputOffset, t->inputOffset + t->inputLength);

    Results mapResult = {0};
    Split split = newSplit(t->inputPath, t->inputOffset, t->inputLength);

    if (w->map(&split.data[split.offset], split.length, &mapResult) != 0)
        die("map failed on %s (offset: %d, length: %d)",
            t->inputPath, t->inputOffset, t->inputLength);

    freeSplit(&split);

    Results partitions[w->nReduce];
    memset(partitions, 0, sizeof(Results) * w->nReduce);

    for (uint32_t i = 0; i < mapResult.len; i++) {
        uint32_t p = partition(mapResult.data[i].key, w->nReduce);
        addResult(&partitions[p], mapResult.data[i]);
    }

    writePartitions(w, t->id, partitions);
    complete(w, t);

    for (uint32_t i = 0; i < w->nReduce; i++)
        freeResults(&partitions[i]);
    free(mapResult.data); // individual [Result]s already freed
}

// the things one must code without closures...
//
// data passed between runReduce, emitGroup and groupResult
struct data {
    Worker * w;
    FILE * outfile;

    bool havekey;
    const char * key;
    Results vals;
};

static void emitGroup(struct data * d)
{
    if (d->havekey) {
        char buf[128 /* probably overkill */];
        d->w->reduce(d->key, d->vals.data, d->vals.len, buf, sizeof buf);

        fprintf(d->outfile, "%s %s\n", d->key, buf);
    }
}

static void groupResult(Result * res, void * arg)
{
    struct data * d = arg;
    if (d->havekey && strcmp(res->key, d->key) == 0) {
        ARRAY_APPEND(d->vals.data, d->vals.len, d->vals.cap, *res,
                     sizeof(Result));
        return;
    }

    emitGroup(d);
    d->havekey = true;
    d->key = res->key;
    d->vals.len = 0;
    ARRAY_APPEND(d->vals.data, d->vals.len, d->vals.cap, *res, sizeof(Result));
}

struct Slice {
    Results * results;
    uint32_t index;
};

static bool resultFromSlice(void * slice, void * arg, Result * dest)
{
    (void)arg;

    struct Slice * s = slice;
    if (s->index >= s->results->len)
        return false;

    *dest = s->results->data[s->index];
    s->index++;
    return true;
}

void runReduce(Worker * w, Task * t, Arena * arena)
{
    printf("worker(%ld): running reduce task %ld\n", w->id, t->id);

    uint8_t buf[2048];
    RpcInt argslen;
    int err;

    Results results[t->numMapOutputs];
    memset(results, 0, t->numMapOutputs * sizeof(Results));

    for (uint32_t i = 0; i < t->numMapOutputs; i++)
    {
        WorkerAddr * addr = &t->mapOutputs[i];

        if ((argslen = packGetMapOutputArg(buf, sizeof buf, t->id)) == 0)
            die("runReduce: could not packGetMapOutputArg");

        if ((err = RpcCall(addr->host, addr->port, 0, &argslen, buf, sizeof buf)) != 0) {
            fprintf(stderr,
                    "worker(%ld): cannot fetch partition %d from %s:%s (RpcCall error %d)\n",
                    w->id, i, addr->host, addr->port, err);
            continue;
        }

        if (argslen == 0) {
            fprintf(stderr,
                    "worker(%ld): cannot fetch partition %d from %s:%s "
                    "partition did not contain any data\n",
                    w->id, i, addr->host, addr->port);
            continue;
        }

        if (!unpackResults(buf, argslen, &results[i], arena))
            die("runReduce: could not unpackResults");
    }

    bool valid = false;
    for (uint32_t i = 0; i < t->numMapOutputs; i++)
        if (results[i].len > 0)
            valid = true;
    if (!valid) {
        fprintf(stderr, "worker(%ld): no partitions contained any data\n", w->id);
        return;
    }

    char tmpname[30];
    size_t n = snprintf(tmpname, sizeof tmpname, "mapreduce-out-%ld.tmp",
                        t->id);
    if (n >= sizeof tmpname) die("runReduce: tmpname buffer insufficient");

    FILE * file = fopen(tmpname, "w");
    if (file == NULL) die("runReduce: could not open file:");

    struct data data = {
        .w = w,
        .outfile = file,
        .havekey = false,
        .key = NULL,
        .vals = (Results){0},
    };

    ResultSource sources[t->numMapOutputs];
    struct Slice slices[t->numMapOutputs];
    for (uint32_t i = 0; i < t->numMapOutputs; i++) {
        slices[i].results = &results[i];
        slices[i].index = 0;
        sources[i].data = &slices[i];
        sources[i].next = &resultFromSlice;
    }

    kwayMerge(sources, t->numMapOutputs, NULL, resultLessThan, groupResult, &data);
    emitGroup(&data);

    if (fclose(file) != 0) die("runReduce: could not close file:");

    char name[30];
    n = snprintf(name, sizeof name, "mapreduce-out-%ld", t->id);
    if (n >= sizeof name) die("runReduce: name buffer insufficient");

    if (rename(tmpname, name) == -1) die("runReduce: cannot publish output file:");
    complete(w, t);

    // [Results] are arena allocated
    free(data.vals.data);
}

static void emitResult(Result * res, void * results)
{
    Results * r = results;
    ARRAY_APPEND(r->data, r->len, r->cap, *res, sizeof(Result));
}

static bool resultFromSplit(void * split, void * arg, Result * dest)
{
    Split * s = split;
    if (s->offset >= (uint64_t)s->size)
        return false;

    uint32_t n = unpackResult((uint8_t *)&s->data[s->offset], s->size, dest,
                              (Arena *)arg);
    s->offset += n;
    return n != 0;
}

RpcInt GetMapOutputs(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r)
{
    Worker * w = r->arg;

    uint64_t p = 0;
    if (!unpackGetMapOutputArg(buf, argslen, &p))
        return 0;

    char ** files = NULL;
    uint32_t len = 0;

    // take a snapshot of the current partfiles, since it may be realloc()ated
    pthread_mutex_lock(&w->mutex);
    if (p < w->nReduce)
    {
        PartFile * pf = &w->partFiles[p];
        if (pf->len > 0)
        {
            files = malloc(pf->len * sizeof(char *));
            memcpy(files, pf->files, pf->len * sizeof(char *));
            len = pf->len;
        }
    }
    pthread_mutex_unlock(&w->mutex);

    if (files != NULL && len > 0)
    {
        Split splits[len];
        ResultSource sources[len];
        for (uint32_t i = 0; i < len; i++) {
            // offset of 4, because packResults() prepends a 32-bit length,
            // not needed here, simply read until EOF
            splits[i] = newSplit(files[i], 4, 0);
            sources[i].data = &splits[i];
            sources[i].next = &resultFromSplit;
        }

        Arena arena = arena_new();
        Results results = {0};
        kwayMerge(sources, len, &arena, resultLessThan, emitResult, &results);
        argslen = packResults(buf, buflen, &results);

        for (uint32_t i = 0; i < len; i++)
            freeSplit(&splits[i]);
        free(results.data);
        arena_free(&arena);
        free(files);
    }
    else
    {
        argslen = 0;
    }

    return argslen;
}

void kwayMerge(ResultSource * sources, uint32_t len, void * sourceArg,
               priorityFn * fn, void (*emit)(Result *, void *),
               void * emitArg)
{
    Heap h = newHeapOf(len, fn);
    for (uint32_t i = 0; i < len; i++) {
        ResultSource * s = &sources[i];
        if (s->next(s->data, sourceArg, &s->res))
            heapPush(&h, s);
    }

    while (true)
    {
        ResultSource * s;
        if (heapPop(&h, (void **)&s) == false)
            break;

        emit(&s->res, emitArg);

        if (s->next(s->data, sourceArg, &s->res))
            heapPush(&h, s);
    }

    freeHeap(&h);
}

void workerInit(Worker * w, MapFunc * map, ReduceFunc * reduce, char * port,
                const char * serverAddress, const char * serverPort)
{
    *w = (Worker){0};

    pthread_mutex_init(&w->mutex, NULL);
    w->map = map;
    w->reduce = reduce;
    w->port = port;
    w->serverAddress = serverAddress;
    w->serverPort = serverPort;

    // register worker with server, obtain workerId and nReduce
    uint8_t buf[1024];
    RpcInt len;
    uint32_t misses = 0;
    int err;

    if ((len = pack(buf, sizeof buf, "s", port)) == 0)
        die("workerInit: could not pack registerWorker arguments");

    while (true)
    {
        if ((err = RpcCall(serverAddress, serverPort, 0, &len, buf, sizeof buf)) != 0
                || len == 0)
        {
            misses++;
            if (misses > MAX_DAIL_MISSES) {
                die("worker(unregistered): exiting, server unreachable (RpcCall err: %d, errno: %s)",
                    err, strerror(errno));
            }
            nanosleep(&poll_interval, NULL);
            continue;
        }
        break;
    }

    if (!unpack(buf, len, "ql", &w->id, &w->nReduce))
        die("workerInit: could not unpack registerWorker response");

    if (w->id == 0)      die("workerInit: invalid worker id, got %ld", w->id);
    if (w->nReduce == 0) die("workerInit: invalid reduce task number, got %ld", w->nReduce);

    w->partFiles = calloc(w->nReduce, sizeof(PartFile));
    if (w->partFiles == NULL) die("workerInit malloc partFiles");
}

void workerFree(Worker * w)
{
    pthread_mutex_destroy(&w->mutex);

    for (uint32_t i = 0; i < w->nReduce; i++) {
        PartFile * pf = &w->partFiles[i];
        for (uint32_t j = 0; j < pf->len; j++)
            free(pf->files[j]);
        free(pf->files);
    }
    free(w->partFiles);

    *w = (Worker){0};
}
