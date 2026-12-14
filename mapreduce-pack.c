#include "mapreduce-pack.h"

#include <sys/param.h>

uint32_t packResult(uint8_t * buf, uint32_t len, Result * r)
{
    return pack(buf, len, "ss", r->key, r->val);
}

uint32_t unpackResult(uint8_t * buf, uint32_t len, Result * r, Arena * arena)
{
    uint32_t initlen = len;

    uint16_t keylen = 0;
    if (!unpack(buf, len, "h", &keylen) || keylen == 0)
        return 0;

    r->key = arena_alloc(arena, MIN(MAXSTRLEN, keylen + 1));
    CHAIN(unpack, buf, len, STR(MAXSTRLEN) "s", r->key);

    uint16_t vallen = 0;
    if (!unpack(buf, len, "h", &vallen) || vallen == 0)
        return 0;

    r->val = arena_alloc(arena, MIN(MAXSTRLEN, vallen + 1));
    CHAIN(unpack, buf, len, STR(MAXSTRLEN) "s", r->val);

    return initlen - len;
}

uint32_t packResults(uint8_t * buf, uint32_t len, Results * r)
{
    uint32_t initlen = len;

    CHAIN(pack, buf, len, "l", r->len);
    for (uint32_t i = 0; i < r->len; i++)
        CHAIN(packResult, buf, len, &r->data[i]);

    return initlen - len;
}

uint32_t unpackResults(uint8_t * buf, uint32_t len, Results * r, Arena * arena)
{
    uint32_t initlen = len;

    CHAIN(unpack, buf, len, "l", &r->len);
    if (r->len == 0) return 0;

    r->data = arena_alloc(arena, r->len * sizeof(Result));
    for (uint32_t i = 0; i < r->len; i++)
        CHAIN(unpackResult, buf, len, &r->data[i], arena);

    return initlen - len;
}

uint32_t packWorkerAddr(uint8_t * buf, uint32_t len, WorkerAddr * w)
{
    return pack(buf, len, "ss", w->host, w->port);
}

uint32_t unpackWorkerAddr(uint8_t * buf, uint32_t len, WorkerAddr * w)
{
    return unpack(buf, len,
                  STR(INET6_ADDRSTRLEN)"s" STR(WORKER_ADDR_PORT_LEN)"s",
                  &w->host, &w->port);
}

uint32_t packTask(uint8_t * buf, uint32_t len, Task * t)
{
    uint32_t initlen = len;

    CHAIN(pack, buf, len, "q", t->id);
    if (t->id == INVALID_TASK_ID)
        goto exit; // an invalid task

    CHAIN(packWorkerAddr, buf, len, &t->workerAddr);
    CHAIN(pack, buf, len, "qbbql", t->workerId, t->status, t->funcType,
          t->startedAt, t->numMapOutputs);

    for (uint64_t i = 0; i < t->numMapOutputs; i++) {
        CHAIN(packWorkerAddr, buf, len, &t->mapOutputs[i]);
    }

    if (t->funcType == FUNC_MAP && t->inputPath != NULL) {
        CHAIN(pack, buf, len, "sqq", t->inputPath, t->inputOffset,
               t->inputLength);
    }

exit:
    return initlen - len;
}

uint32_t unpackTask(uint8_t * buf, uint32_t len, Task * t, Arena * arena)
{
    uint32_t initlen = len;
    *t = (Task){0};

    CHAIN(unpack, buf, len, "q", &t->id);
    if (t->id == INVALID_TASK_ID)
        goto exit; // an invalid task

    CHAIN(unpackWorkerAddr, buf, len, &t->workerAddr);
    CHAIN(unpack, buf, len, "qbbql", &t->workerId, &t->status,
          &t->funcType, &t->startedAt, &t->numMapOutputs);

    if (t->numMapOutputs > 0)
        t->mapOutputs =
            arena_alloc(arena, t->numMapOutputs * sizeof(WorkerAddr));

    for (uint64_t i = 0; i < t->numMapOutputs; i++) {
        CHAIN(unpackWorkerAddr, buf, len, &t->mapOutputs[i]);
    }

    if (t->funcType == FUNC_MAP) {
        uint16_t pathlen = 0;
        if (!unpack(buf, len, "h", &pathlen) || pathlen == 0)
            return 0;

        t->inputPath = arena_alloc(arena, MIN(MAXSTRLEN, pathlen + 1));
        CHAIN(unpack, buf, len, STR(MAXSTRLEN) "sqq", t->inputPath,
              &t->inputOffset, &t->inputLength);
    }

exit:
    return initlen - len;
}

uint32_t packGetTaskArg(uint8_t * buf, uint32_t len, WorkerId id, const char * port)
{
    return pack(buf, len, "qs", id, port);
}

uint32_t unpackGetTaskArg(uint8_t * buf, uint32_t len, WorkerId * id, char * port)
{
    return unpack(buf, len, "qs", id, port);
}

uint32_t packCompleteTaskArg(uint8_t * buf, uint32_t len, Task * t)
{
    return pack(buf, len, "qqb", t->id, t->workerId, t->funcType);
}

uint32_t unpackCompleteTaskArg(uint8_t * buf, uint32_t len, CompleteTaskArg * arg)
{
    return unpack(buf, len, "qqb", &arg->taskId, &arg->workerId, &arg->type);
}

uint32_t packGetMapOutputArg(uint8_t * buf, uint32_t len, uint64_t part)
{
    return pack(buf, len, "q", part);
}

uint32_t unpackGetMapOutputArg(uint8_t * buf, uint32_t len, uint64_t * part)
{
    return unpack(buf, len, "q", part);
}
