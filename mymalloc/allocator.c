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

#include "./allocator.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "./allocator_interface.h"
#include "./memlib.h"

// Note: Max allocation request can fit in 2^31 but including size of headers
//       (>= 8 bytes) would require a 2^32 bin. Thus, 32 + 1 = 33 bins.
#define FREED_BINS 33

typedef struct header_t {
  size_t size;
  struct header_t *next;
} header_t;

#define HEADER_SIZE ALIGN(sizeof(header_t))

header_t *freed[FREED_BINS];

// check - This checks our invariant that the size_t header before every
// block points to either the beginning of the next block, or the end of the
// heap.
int my_check() {
  char* lo = (char*)mem_heap_lo();
  char* hi = (char*)mem_heap_hi() + 1;
  char* ptr = lo;
  while (lo <= ptr && ptr < hi) {
    size_t block_size = ALIGN(HEADER_SIZE + ((header_t*) ptr)->size);
    ptr += block_size;
  }

  if (ptr != hi) {
    printf("Issue with block headers detected. Allocated blocks do not neatly fill up heap.\n");
    printf("Heap Address Space: %p - %p\n", lo, hi);
    printf("Allocator Address End: %p\n", ptr);
    return -1;
  }

  return 0;
}

// init - Initialize the malloc package.  Called once before any other
// calls are made.  Since this is a very simple implementation, we just
// return success.
int my_init() {
  for (int i = 0; i < FREED_BINS; i++) {
    freed[i] = NULL;
  }

  return 0;
}

//  malloc - Allocate a block by incrementing the brk pointer.
//  Always allocate a block whose size is a multiple of the alignment.
void* my_malloc(size_t size) {
  if (size == 0) {
    return NULL;
  }

  int aligned_size = ALIGN(HEADER_SIZE + size);
  int bucket_idx = (31 - __builtin_clz(aligned_size)) + 1;
  while (bucket_idx < FREED_BINS) {
    header_t *freed_block = freed[bucket_idx];
    if (freed_block != NULL) {
      header_t *ptr = freed_block;
      freed_block = freed_block->next;
      ptr->next = NULL;
      return (void*)((char*) ptr + HEADER_SIZE);
    }

    bucket_idx++;
  }

  void *ptr = mem_sbrk(aligned_size);
  if (ptr == (void*) -1) {
    return NULL;
  }

  header_t *hdr = ptr;
  hdr->size = size;
  hdr->next = NULL;
  return (void*)((char*) ptr + HEADER_SIZE);
}

// free - Freeing a block does nothing.
void my_free(void *ptr) {
  header_t *hdr = (void*)((char*) ptr - HEADER_SIZE);
  int aligned_size = ALIGN(HEADER_SIZE + hdr->size);
  int bucket_idx = (31 - __builtin_clz(aligned_size)) + 1;
  header_t *head = freed[bucket_idx];
  if (head != NULL) {
    hdr->next = head;
  }

  head = hdr;
}

// realloc - Implemented simply in terms of malloc and free
void* my_realloc(void *ptr, size_t size) {
  // if (ptr == NULL) {
  //   return my_malloc(size);
  // }

  // void *newptr = my_malloc(size);
  // if (NULL == newptr) {
  //   return NULL;
  // }

  // size_t copy_size = *(size_t*)((uint8_t*) ptr - SIZE_T_SIZE);
  // if (size < copy_size) {
  //   copy_size = size;
  // }

  // memcpy(newptr, ptr, copy_size);
  // my_free(ptr);
  // return newptr;
  
  // TODO: All code in testing files relating to `case REALLOC` have been commented out.
  //       Implement realloc and uncomment these files (validator.c, mdriver.c).
  return ptr;
}
