#include "heap.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void heapAllocate(Heap * h, uint32_t count);
static bool removeAt(Heap * h, uint32_t i, void ** dest);
static bool less(Heap * h, uint32_t a, uint32_t b);
static void swim(Heap * h, uint32_t i);
static void sink(Heap * h, uint32_t i);

Heap newHeap(priorityFn * cmp)
{
    return (Heap){ .__cmp = cmp };
}

Heap newHeapOf(uint32_t length, priorityFn * cmp)
{
    Heap h = { .__cmp = cmp };
    heapAllocate(&h, length);
    return h;
}

void freeHeap(Heap * h)
{
    free(h->data);
    *h = (Heap){0};
}

bool heapPeek(Heap * h, void ** dest)
{
    if (h->data == NULL || h->length == 0)
        return false;

    assert(dest != NULL);
    *dest = h->data[0];
    return true;
}

bool heapPop(Heap * h, void ** dest)
{
    return removeAt(h, 0, dest);
}

bool heapContains(Heap * h, void * element)
{
    for (uint32_t i = 0; i < h->length; i++)
        if (h->data[i] == element)
            return true;
    return false;
}

void heapPush(Heap * h, void * element)
{
    heapAllocate(h, 1);
    uint32_t i = h->length++;
    h->data[i] = element;
    swim(h, i);
}

bool heapRemove(Heap * h, void * element)
{
    for (uint32_t i = 0; i < h->length; i++) {
        if (h->data[i] == element) {
            removeAt(h, i, NULL);
            return true;
        }
    }
    return false;
}

static bool less(Heap * h, uint32_t a, uint32_t b)
{
    return h->__cmp(h->data[a], h->data[b]) < 0;
}

static void swap(Heap * h, uint32_t a, uint32_t b)
{
    void * A = h->data[a];
    void * B = h->data[b];

    h->data[a] = B;
    h->data[b] = A;
}

static void swim(Heap * h, uint32_t i)
{
    uint32_t parent = (i - 1) / 2;

    while (i > 0 && less(h, i, parent))
    {
        swap(h, i, parent);
        i = parent;
        parent = (i - 1) / 2;
    }
}

static void sink(Heap * h, uint32_t i)
{
    uint32_t len = h->length;
    while (true)
    {
        uint32_t left     = 2 * i + 1,
                 right    = 2 * i + 2,
                 smallest = left;

        if (right < len && less(h, right, left))
            smallest = right;

        if (left >= len || less(h, i, smallest))
            break;

        swap(h, smallest, i);
        i = smallest;
    }
}

static bool removeAt(Heap * h, uint32_t i, void ** dest)
{
    if (h->data == NULL || h->length == 0)
        return false;

    uint32_t last = --h->length;
    swap(h, i, last);

    if (i == last)
        goto exit;

    void * elem = h->data[i];
    sink(h, i);
    // if sinking did not work try swimming
    if (h->data[i] == elem)
        swim(h, i);

exit:
    if (dest != NULL)
        *dest = h->data[last];
    return true;
}

// From:
// https://github.com/wren-lang
// http://graphics.stanford.edu/~seander/bithacks.html#RoundUpPowerOf2Float
static uint32_t powerOf2Ceil(uint32_t n)
{
    n--;
    n |= n >> 1;
    n |= n >> 2;
    n |= n >> 4;
    n |= n >> 8;
    n |= n >> 16;
    n++;
    if (n < 4) return 4;
    return n;
}

static void heapAllocate(Heap * h, uint32_t count)
{
    uint32_t newLength;
    if (__builtin_add_overflow(h->length, count, &newLength)) {
        fprintf(stderr,
                "integer overflow adding %d elements to Heap of length %d",
                count, h->length);
        abort();
    }

    if (newLength > h->capacity)
    {
        uint32_t cap = powerOf2Ceil(newLength);
        void * data = realloc(h->data, cap * sizeof(void *));
        if (data == NULL) {
            perror("heapAllocate");
            abort();
        }
        h->data = data;
        h->capacity = cap;
    }
}
