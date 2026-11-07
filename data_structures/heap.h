#ifndef INCLUDE_DATA_STRUCTURE_HEAP_H
#define INCLUDE_DATA_STRUCTURE_HEAP_H

// A binary heap implemented as an array.
//
// https://www.youtube.com/watch?v=wptevk0bshY
// https://github.com/williamfiset/Algorithms/blob/master/src/main/java/com/williamfiset/algorithms/datastructures/priorityqueue/BinaryHeap.java

#include <stdbool.h>
#include <stdint.h>

// Should return 1 if [a] has a lower priority than [b].
// I.e. the minimum in a min-heap or the maximum in a max-heap.
typedef int priorityFn(const void * a, const void * b);

typedef struct {
    void ** data;
    uint32_t length, capacity;
    priorityFn * __cmp;
} Heap;

Heap newHeap(priorityFn * cmp);
Heap newHeapOf(uint32_t length, priorityFn * cmp);
void freeHeap(Heap * h);

// Store the value with the lowest priority in [dest] and return true.
// Returns false if there is no data in the heap.
bool heapPeek(Heap * h, void ** dest);

// Pop the value with the lowest priority, store it in [dest] if it is not NULL
// and return true.
// Returns false if there is no data in the heap.
bool heapPop(Heap * h, void ** dest);

bool heapContains(Heap * h, void * element);

void heapPush(Heap * h, void * element);

// Remove [element] from the heap if it exists and return true
// or false otherwise.
bool heapRemove(Heap * h, void * element);

#endif // INCLUDE_DATA_STRUCTURE_HEAP_H
