CFLAGS = -g -Wall -Wextra -pedantic-errors

DEST = build
OBJS = $(addprefix $(DEST)/, wordcounter.so mapreduce-simple mapreduce-server mapreduce-worker)

DEPS     = $(addprefix $(DEST)/, mapreduce-utils.o mapreduce-pack.o \
				 data_structure_set.o data_structure_heap.o arena.o)
RPC_DEPS = $(addprefix rpc/$(DEST)/, server.o client.o pack.o utils.o)

all: rpc $(OBJS)

rpc:
	$(MAKE) DEST='$(DEST)' CFLAGS='$(CFLAGS)' -C rpc

$(DEST):
	mkdir -p $(DEST)

$(DEST)/%.o: %.c %.h | $(DEST)
	$(CC) $(CFLAGS) -c -o $@ $<

$(DEST)/data_structure_%.o: data_structures/%.c data_structures/%.h | $(DEST)
	$(CC) $(CFLAGS) -c -o $@ $<

# should not link with mapreduce-utils.o, causes error:
# warning: relocation against `stderr@@GLIBC_2.2.5' in read-only section `.text'
# relocation R_X86_64_PC32 against symbol `stderr@@GLIBC_2.2.5' can not be used when making a shared object; recompile with -fPIC
$(DEST)/wordcounter.so: wordcounter.c wordcounter.h | $(DEST)
	$(CC) $(CFLAGS) -shared -o $@ wordcounter.c

$(DEST)/mapreduce-simple: mapreduce-simple.c $(DEPS) $(RPC_DEPS) | $(DEST)
	$(CC) $(CFLAGS) -rdynamic -o $@ $^ -ldl

$(DEST)/mapreduce-server: mapreduce-server.c $(DEPS) $(RPC_DEPS) | $(DEST)
	$(CC) $(CFLAGS) -o $@ $^ -ldl

$(DEST)/mapreduce-worker: mapreduce-worker.c $(DEPS) $(RPC_DEPS) | $(DEST)
	$(CC) $(CFLAGS) -rdynamic -o $@ $^ -ldl

clean:
	rm -f $(DEPS) $(OBJS)
	$(MAKE) DEST='$(DEST)' -C rpc clean
	rmdir $(DEST)

.PHONY: clean rpc
