/**
 * Copyright (c) 2015 MIT License by 6.172 Staff
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 **/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "./allocator.h"
#include "./allocator_interface.h"
#include "./memlib.h"
#define BAD_SIZE 4101

// Don't call libc malloc!
// #define malloc(...) (USE_BAD_MALLOC)
// #define free(...) (USE_BAD_FREE)
// #define realloc(...) (USE_BAD_REALLOC)

int bad_init() { return 0; }
int bad_check() { return 0; }
void bad_reset_brk() { mem_reset_brk(); }
void *bad_heap_lo() { return mem_heap_lo(); }
void *bad_heap_hi() { return mem_heap_hi(); }
void *bad_malloc(size_t size);
void bad_free(void *ptr) {}
void *bad_realloc(void *ptr, size_t size);

// Strategy 1: malloc + realloc return NULL.
void *null_malloc(size_t size) {
  return NULL;
}

void *null_realloc(void *ptr, size_t size) {
  return NULL;
}

// Strategy 2: malloc returns unaligned allocations.
void *unaligned_malloc(size_t size) {
  void *p = mem_sbrk(BAD_SIZE);
  if (p == (void*) -1) {
    // The heap is probably full, so return NULL.
    return NULL;
  } else {
    return p;
  }
}

// Strategy 3: Allocate outside of heap boundaries.
void *underflow_malloc(size_t size) {
  return bad_heap_lo() + 32;
}

// Strategy 4: realloc doesn't copy data.
void *nocopy_realloc(void *ptr, size_t size) {
  void *fresh_ptr = bad_malloc(size);
  if (fresh_ptr == NULL) {
    return NULL;
  }

  bad_free(ptr);
  return fresh_ptr;
}

// Strategy 5: malloc overlaps previous ranges.
void *overlapping_malloc(size_t size) {
  mem_sbrk(ALIGN(size));
  return (void*) ALIGN((__uint64_t) bad_heap_lo());
}

void *valid_malloc(size_t size) {
  int aligned_size = ALIGN(size + SIZE_T_SIZE);
  void* p = mem_sbrk(aligned_size);
  if (p == (void*)-1) {
    return NULL;
  } else {
    *(size_t*)p = size;
    return (void*)((char*)p + SIZE_T_SIZE);
  }
}

void *valid_realloc(void *ptr, size_t size) {
  if (ptr == NULL) {
    return bad_malloc(size);
  }

  void *fresh_ptr = bad_malloc(size);
  if (fresh_ptr == NULL) {
    return NULL;
  }

  size_t copy_size = *(size_t*)((char*) ptr - SIZE_T_SIZE);
  if (size < copy_size) {
    copy_size = size;
  }

  memcpy(fresh_ptr, ptr, copy_size);
  bad_free(ptr);
  return fresh_ptr;
}

void *bad_malloc(size_t size) { return overlapping_malloc(size); }
void *bad_realloc(void *ptr, size_t size) { return nocopy_realloc(ptr, size); }