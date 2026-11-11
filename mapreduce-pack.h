#ifndef INCLUDE_MAPREDUCE_PACK_H
#define INCLUDE_MAPREDUCE_PACK_H

#include "mapreduce-utils.h"
#include "arena.h"

// TODO: unpackResult, unpackTask maximum array length

// max length of an allocated
#ifndef MAXSTRLEN
#   define MAXSTRLEN 256
#endif

_Static_assert ((sizeof(time_t) <= sizeof(uint64_t)),
                "time_t must smaller than or equal to uint64_t, for packTask()");
_Static_assert ((sizeof(off_t) <= sizeof(uint64_t)),
                "off_t must smaller than or equal to uint64_t");

uint32_t packTask(uint8_t * buf, uint32_t len, Task * t);
uint32_t unpackTask(uint8_t * buf, uint32_t len, Task * t, Arena * arena);

uint32_t packResult(uint8_t * buf, uint32_t len, Result * r);
uint32_t unpackResult(uint8_t * buf, uint32_t len, Result * r,
                      Arena * arena);

uint32_t packResults(uint8_t * buf, uint32_t len, Results * r);
uint32_t unpackResults(uint8_t * buf, uint32_t len, Results * r,
                       Arena * arena);

uint32_t packWorkerId(uint8_t * buf, uint32_t len, WorkerId id);
uint32_t unpackWorkerId(uint8_t * buf, uint32_t len, WorkerId * id);

typedef struct {
    uint64_t taskId;
    WorkerId workerId;
    FuncType type;
} CompleteTaskArg;

uint32_t packCompleteTaskArg(uint8_t * buf, uint32_t len, Task * t);
uint32_t unpackCompleteTaskArg(uint8_t * buf, uint32_t len,
                               CompleteTaskArg * arg);

typedef struct {
    Results results;
} GetMapOutputReply;

uint32_t packGetMapOutputArg(uint8_t * buf, uint32_t len, uint64_t part);
uint32_t unpackGetMapOutputArg(uint8_t * buf, uint32_t len, uint64_t * part);

#endif // INCLUDE_MAPREDUCE_PACK_H
