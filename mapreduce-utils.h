#ifndef INCLUDE_MAPREDUCE_UTILS_H
#define INCLUDE_MAPREDUCE_UTILS_H

#include <stdint.h>
#include <time.h>

#include "rpc/server.h"
#include "rpc/pack.h"

typedef uint64_t WorkerId;

void RpcServer(pthread_t * thread, const char * port, Proc * procs[],
               uint32_t nprocs, void * arg);

int RpcCall(const char * serverAddr, const char * serverPort, RpcInt procnum,
            RpcInt * argslen, uint8_t * buf, RpcInt buflen);

typedef struct {
    const char * key;
    const char * val;
} Result;

Result newResult(const char * key, uint64_t keylen, const char * val,
                 uint64_t vallen);
void freeResult(Result * r);
int resultLessThan(const void * a, const void * b);

typedef struct {
    Result * data;
    uint32_t len, cap;
} Results;

typedef int MapFunc(char * data, uint64_t len, Results * results);
typedef int ReduceFunc(const char * key, Result * values, uint32_t valuesLen,
                       char * outBuf, int outBufLen);

void addResult(Results * buf, Result elem);
void freeResults(Results * buf);

int getEnvInt(const char * name, int defaultValue);
int numMapTasks(void);
int numReduceTasks(void);

typedef enum : uint8_t {
    FUNC_MAP,
    FUNC_REDUCE,
} FuncType;

#define WORKER_ADDR_PORT_LEN 6 // maximum of 65,535

typedef struct {
    char host[INET6_ADDRSTRLEN];
    char port[WORKER_ADDR_PORT_LEN];
} WorkerAddr;

#define INVALID_TASK_ID ((uint64_t)-1)

typedef struct {
    uint64_t id;
    WorkerId workerId;
    WorkerAddr workerAddr;

    enum {
        TASK_IDLE,
        TASK_INPROGRESS,
        TASK_DONE,
    } status;
    FuncType funcType;
    time_t startedAt;

    WorkerAddr * mapOutputs;
    uint32_t numMapOutputs;

    const char * inputPath; // points to [argv] or arena allocated
    uint64_t inputOffset;
    uint64_t inputLength;
} Task;

void freeMapOutputs(Task * t);

#define ARRAY_APPEND(data, len, cap, elem, size)                              \
    if ((len) + 1 > (cap))                                                    \
    {                                                                         \
        (cap) = (cap) == 0 ? 4 : (cap) * 2;                                   \
        (data) = realloc((data), (cap) * (size));                             \
        if ((data) == NULL) die("ARRAY_APPEND:");                             \
    }                                                                         \
    (data)[(len)++] = (elem);

_Noreturn void die(const char * fmt, ...); // from dwm :p

#endif // INCLUDE_MAPREDUCE_UTILS_H
