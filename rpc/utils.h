#ifndef INCLUDE_RPC_UTILS_H
#define INCLUDE_RPC_UTILS_H

#include <stddef.h>
#include <stdint.h>
#include <sys/param.h>

#include "common.h"

#define LENGTH(arr) (sizeof(arr) / sizeof(arr[0]))

int sendall(int s, uint8_t * buf, size_t * len);
int recvall(int s, uint8_t * buf, size_t * len);

// Examples `Proc`s
RpcInt echo(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r);
RpcInt reverse(uint8_t * buf, RpcInt buflen, RpcInt argslen, RpcRequest * r);

#endif // INCLUDE_RPC_UTILS_H
