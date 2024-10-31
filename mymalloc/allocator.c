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
#define NUM_BINS 33

typedef struct header_t {
  size_t size;
  struct header_t *next;
} header_t;

#define HEADER_T_SIZE ALIGN(sizeof(header_t))

header_t *freed_bins[NUM_BINS];

// check - This checks our invariant that the size_t header before every
// block points to either the beginning of the next block, or the end of the
// heap.
int my_check() {
  char* lo = (char*)mem_heap_lo();
  char* hi = (char*)mem_heap_hi() + 1;
  char* ptr = lo;
  while (lo <= ptr && ptr < hi) {
    size_t block_size = ((header_t*) ptr)->size;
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
// calls are made. Returns 0 on success; 1 on failure.
int my_init() {
  // Initialize binned free list.
  for (int i = 0; i < NUM_BINS; i++) {
    freed_bins[i] = NULL;
  }

  return 0;
}

//  malloc - Allocate a block by incrementing the brk pointer.
//  Always allocate a block whose size is a multiple of the alignment.
void* my_malloc(size_t size) {
  if (size == 0) {
    return NULL;
  }

  // Grab an appropriately-sized block from the binned freelist.
  int aligned_size = ALIGN(HEADER_T_SIZE + size);
  int bucket_idx = (63 - __builtin_clzll(aligned_size)) + 1;
  
  // Attempts to allocate min-size block larger than required size.
  while (bucket_idx < NUM_BINS) {
    if (freed_bins[bucket_idx] != NULL) {
      header_t *block_start = freed_bins[bucket_idx];
      freed_bins[bucket_idx] = freed_bins[bucket_idx]->next;
      block_start->next = NULL;
      return (void*)((char*) block_start + HEADER_T_SIZE);
    }

    bucket_idx++;
  }

  // If no appropriate blocks exist on freelist, allocate by expanding heap.
  void *block_start = mem_sbrk(aligned_size);
  if (block_start == (void*) -1) {
    return NULL;
  }

  header_t *hdr = block_start;
  hdr->size = aligned_size;
  hdr->next = NULL;

  // Return a pointer to the writable memory (right after header).
  return (void*)((char*) block_start + HEADER_T_SIZE);
}

/**
 * Frees a currently allocated block of memory.
 * The argument must be a pointer previously allocated by malloc or realloc.
 */
void my_free(void *ptr) {
  // Freeing a NULL pointer has no effect.
  if (ptr == NULL) {
    return;
  }

  // When freeing a block, we want to place the block in the max-size
  // bin that is smaller than the total size, so that we can maintain
  // the invariant that all blocks in bin k have a size of atleast 2^k.
  header_t *hdr = (void*)((char*) ptr - HEADER_T_SIZE);
  int bucket_idx = (63 - __builtin_clzll(hdr->size));
  if (freed_bins[bucket_idx] != NULL) {
    hdr->next = freed_bins[bucket_idx];
  }

  freed_bins[bucket_idx] = hdr;
}

// realloc - Implemented simply in terms of malloc and free
void* my_realloc(void *ptr, size_t size) {
  if (ptr == NULL) {
    return my_malloc(size);
  }

  // Allocate a new chunk of memory, and fail if that allocation fails.
  void *new_ptr = my_malloc(size);
  if (new_ptr == NULL) {
    return NULL;
  }

  // Get the size of the old block of memory. Take a peek at my_malloc(),
  // where we stashed this in the SIZE_T_SIZE bytes directly before the
  // address we returned. Now we can back up by that many bytes and read
  // the size.
  header_t *hdr = (void*)((char*) ptr - HEADER_T_SIZE);
  size_t copy_size = hdr->size - HEADER_T_SIZE;

  // If the new block is smaller than the old one, we have to stop copying
  // early so that we don't write off the end of the new block of memory.
  if (size < copy_size) {
    copy_size = size;
  }

  memcpy(new_ptr, ptr, copy_size);
  my_free(ptr);
  return new_ptr;
}
