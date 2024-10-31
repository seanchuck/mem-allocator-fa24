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
//       (>= 8 bytes) would require a 2^32 bin. Thus, 32 + 1  = 33 bins. (1 for 2^0)
#define NUM_BINS 33

// Header type defining a node in a freelist.
typedef struct header_t {
  size_t size;
  struct header_t *next;
} header_t;

#define HEADER_T_SIZE ALIGN(sizeof(header_t))

// Our "binned" free list
header_t *binned_freelist[NUM_BINS];

// check - This checks our invariant that the size_t header before every
// block points to either the beginning of the next block, or the end of the
// heap.
int my_check() {
  // TODO: CHECK INVARIANTS
  char* lo = (char*)mem_heap_lo();
  char* hi = (char*)mem_heap_hi() + 1;
  char* ptr = lo;
  while (lo <= ptr && ptr < hi) {
    size_t block_size = ALIGN(HEADER_T_SIZE + ((header_t*) ptr)->size);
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
// calls are made. Returns 0 on success; 1 on failiure
int my_init() {
  // empty the bins of our freelist
  for (int i = 0; i < NUM_BINS; i++) {
    binned_freelist[i] = NULL;
  }

  return 0; // indicates success
}

//  malloc - Allocate a block by incrementing the brk pointer.
//  Always allocate a block whose size is a multiple of the alignment.

/**
 * Allocates a block whose size is a always a multiple of the alignment (16 bytes).
 * 
 * Attempts, to allocate a block off the existing freelist. If no appropriate blocks exist
 * allocates a new block by incrementing the brk pointer (increasing the heap size).
 * 
 * Returns a pointer to the contiguous block of newly allocated memory at least size bytes long.
 * Returns a NULL pointer if size is 0 or allocation is unsuccesful.
 */
void* my_malloc(size_t size) {
  if (size == 0) {
    return NULL;
  }

  // determine the total size, and bin we need to grab from
  int aligned_size = ALIGN(HEADER_T_SIZE + size); // 16-byte aligns
  int bucket_idx = (31 - __builtin_clz(aligned_size)) + 1; // indices 0->32 (clz counts left leading zeros)

  // Grab an appropriately-sized block from the binned freelist
  while (bucket_idx < NUM_BINS) {
    header_t *freed_block = binned_freelist[bucket_idx];

    if (freed_block != NULL) {
      header_t *ptr = freed_block;
      freed_block = freed_block->next;
      ptr->next = NULL;
      return (void*)((char*) ptr + HEADER_T_SIZE);
    }

    bucket_idx++;
  }

  // If no appropriate blocks exist on freelist, allocate by expanding heap
  void *ptr = mem_sbrk(aligned_size);
  if (ptr == (void*) -1) {
    return NULL;
  }

  // Add the header
  header_t *hdr = ptr;
  hdr->size = size;
  hdr->next = NULL;

  // Return a pointer to the writable memory (right after header)
  return (void*)((char*) ptr + HEADER_T_SIZE);
}


/**
 * Frees a currently allocated block of memory.
 * The argument must be a pointer previously allocated by malloc or realloc.
 */
void my_free(void *ptr) {
  // Freeing a NULL pointer has no effect
  if (ptr == NULL) {
    return;
  }

  header_t *hdr = (void*)((char*) ptr - HEADER_T_SIZE);

  // determine the total size, and bin we need to grab from
  int aligned_size = ALIGN(HEADER_T_SIZE + hdr->size);
  int bucket_idx = (31 - __builtin_clz(aligned_size)) + 1;

  // add the block to the appropriately-sized freelist
  header_t *bin_head = binned_freelist[bucket_idx];
  if (bin_head != NULL) {
    hdr->next = bin_head;
  }

  bin_head = hdr;
}

// realloc - Implemented simply in terms of malloc and free
void* my_realloc(void* ptr, size_t size) {
  if (!ptr) return my_malloc(size);

  void* newptr;
  size_t copy_size;

  // Allocate a new chunk of memory, and fail if that allocation fails.
  newptr = my_malloc(size);
  if (NULL == newptr) {
    return NULL;
  }

  // Get the size of the old block of memory.  Take a peek at my_malloc(),
  // where we stashed this in the SIZE_T_SIZE bytes directly before the
  // address we returned.  Now we can back up by that many bytes and read
  // the size.
  copy_size = *(size_t*)((uint8_t*)ptr - SIZE_T_SIZE);

  // If the new block is smaller than the old one, we have to stop copying
  // early so that we don't write off the end of the new block of memory.
  if (size < copy_size) {
    copy_size = size;
  }

  // This is a standard library call that performs a simple memory copy.
  memcpy(newptr, ptr, copy_size);

  // Release the old block.
  my_free(ptr);

  // Return a pointer to the new block.
  return newptr;
}

