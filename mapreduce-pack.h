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

// https://gcc.gnu.org/onlinedocs/cpp/Stringizing.html
#define _STR(s) #s
#define STR(s) _STR(s)

#define PACK(name, ...) \
    uint32_t pack##name(uint8_t * buf, uint32_t len, __VA_ARGS__)
#define UNPACK(name, ...) \
    uint32_t unpack##name(uint8_t * buf, uint32_t len, __VA_ARGS__)

PACK(Task, Task * t);
UNPACK(Task, Task * t, Arena * arena);

PACK(Result, Result * r);
UNPACK(Result, Result * r, Arena * arena);

PACK(Results, Results * r);
UNPACK(Results, Results * r, Arena * arena);

PACK(GetTaskArg, WorkerId id, const char * port);
UNPACK(GetTaskArg, WorkerId * id, char * port);

typedef struct {
    uint64_t taskId;
    WorkerId workerId;
    FuncType type;
} CompleteTaskArg;

PACK(CompleteTaskArg, Task * t);
UNPACK(CompleteTaskArg, CompleteTaskArg * arg);

typedef struct {
    Results results;
} GetMapOutputReply;

PACK(GetMapOutputArg, uint64_t part);
UNPACK(GetMapOutputArg, uint64_t * part);

#undef PACK
#undef UNPACK

#endif // INCLUDE_MAPREDUCE_PACK_H
