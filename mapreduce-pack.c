#include "mapreduce-pack.h"

#include <sys/param.h>

// https://gcc.gnu.org/onlinedocs/cpp/Stringizing.html
#define _STR(s) #s
#define STR(s) _STR(s)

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

uint32_t unpackResults(uint8_t * buf, uint32_t len, Results * r,
                       Arena * arena)
{
    uint32_t initlen = len;

    CHAIN(unpack, buf, len, "l", &r->len);
    if (r->len == 0) return 0;

    r->data = arena_alloc(arena, r->len * sizeof(Result));
    for (uint32_t i = 0; i < r->len; i++)
        CHAIN(unpackResult, buf, len, &r->data[i], arena);

    return initlen - len;
}

uint32_t packTask(uint8_t * buf, uint32_t len, Task * t)
{
    uint32_t initlen = len;

    CHAIN(pack, buf, len, "q", t->id);
    if (t->id == (uint64_t)-1)
        goto exit; // an invalid task

    CHAIN(pack, buf, len, "qbbql", t->workerId, t->status, t->funcType,
          t->startedAt, t->numMapOutputs);

    for (uint64_t i = 0; i < t->numMapOutputs; i++) {
        MapOutput * m = &t->mapOutputs[i];
        CHAIN(pack, buf, len, "sq", m->path, m->size);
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
    if (t->id == (uint64_t)-1)
        goto exit; // an invalid task

    CHAIN(unpack, buf, len, "qbbql", &t->workerId, &t->status,
          &t->funcType, &t->startedAt, &t->numMapOutputs);

    if (t->numMapOutputs > 0)
        t->mapOutputs =
            arena_alloc(arena, t->numMapOutputs * sizeof(MapOutput));

    for (uint64_t i = 0; i < t->numMapOutputs; i++) {
        uint16_t pathlen = 0;
        if (!unpack(buf, len, "h", &pathlen) || pathlen == 0)
            return 0;

        MapOutput * m = &t->mapOutputs[i];
        m->path = arena_alloc(arena, MIN(MAXSTRLEN, pathlen + 1));
        CHAIN(unpack, buf, len, STR(MAXSTRLEN) "sq", m->path, &m->size);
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

uint32_t packWorkerId(uint8_t * buf, uint32_t len, WorkerId id)
{
    return pack(buf, len, "q", id);
}

uint32_t unpackWorkerId(uint8_t * buf, uint32_t len, WorkerId * id)
{
    return unpack(buf, len, "q", id);
}

uint32_t packCompleteTaskArg(uint8_t * buf, uint32_t len, Task * t)
{
    return pack(buf, len, "qqb", t->id, t->workerId, t->funcType);
}

uint32_t unpackCompleteTaskArg(uint8_t * buf, uint32_t len,
                               CompleteTaskArg * arg)
{
    return unpack(buf, len, "qqb", &arg->id, &arg->workerId, &arg->type);
}

uint32_t packGetMapOutputArg(uint8_t * buf, uint32_t len, uint64_t partition)
{
    return pack(buf, len, "q", partition);
}

uint32_t unpackGetMapOutputArg(uint8_t * buf, uint32_t len,
                               uint64_t * partition)
{
    return unpack(buf, len, "q", partition);
}
