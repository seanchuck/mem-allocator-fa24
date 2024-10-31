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
  // size_t prev_size; // only set if previous chunk is freed
  // bool in_use; // is this freed or not 
  struct header_t *next;
} header_t;

#define HEADER_T_SIZE ALIGN(sizeof(header_t)) // needs alignment?

int floor_log2(uint64_t x) {
    return 63 - __builtin_clzll(x);
}

// Our "binned" free list
// The bins represent ranges; for example, bin index 3 contains blocks sizes (2^2–2^3)
header_t *binned_freelist[NUM_BINS];

// check - This checks our invariant that the size_t header before every
// block points to either the beginning of the next block, or the end of the
// heap.
int my_check() {
  // TODO: CHECK INVARIANTS
  // char* lo = (char*)mem_heap_lo();
  // char* hi = (char*)mem_heap_hi() + 1;
  // char* ptr = lo;
  // while (lo <= ptr && ptr < hi) {
  //   size_t block_size = ALIGN(HEADER_T_SIZE + ((header_t*) ptr)->size);
  //   ptr += block_size;
  // }

  // if (ptr != hi) {
  //   printf("Issue with block headers detected. Allocated blocks do not neatly fill up heap.\n");
  //   printf("Heap Address Space: %p - %p\n", lo, hi);
  //   printf("Allocator Address End: %p\n", ptr);
  //   return -1;
  // }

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
  size_t aligned_size = ALIGN(size + HEADER_T_SIZE); // 16-byte aligned
  int bucket_idx = floor_log2(aligned_size); // indices 0->32 (clz counts left leading zeros)

  // Grab an appropriately-sized block from the binned freelist
  // Attempts to allocate min-size block larger than required size
  // start at the next bucket to guarantee any block in that list will be large enough
  bucket_idx++;
  while (bucket_idx < NUM_BINS) {
    header_t *freed_block = binned_freelist[bucket_idx];

    // while loop within each  bucket to find closest block with greater size (improve utilization)

    if (freed_block != NULL) {
      size_t freed_block_size = freed_block->size;
      // SPLITTING
      // determine how much extra memory there is to avoid internal fragmentation
      // header_t *extra_mem_start = (header_t*)((char*)freed_block + aligned_size);
      // size_t extra_mem_size = freed_block_size - aligned_size;
      // if (extra_mem_size >= (HEADER_T_SIZE + 1)) {
      //   int extra_mem_bucket_idx = floor_log2(extra_mem_size);

      //   // add extra memory to appropriate freelist with header
      //   // for blocks of size, e.g., 56, we add it to index 6 which ranges 2^5-2^6
      //   header_t *bucket_head = binned_freelist[extra_mem_bucket_idx];
      //   extra_mem_start->size = extra_mem_size;
      //   extra_mem_start->next = bucket_head;
      //   binned_freelist[extra_mem_bucket_idx] = extra_mem_start;
        
      // }

      // return allocated block to user
      header_t *block_start = freed_block;
      binned_freelist[bucket_idx] = block_start->next;
      // block_start->next = NULL;
      // printf("alloc from freelist: %p, %lx\n", (char *)block_start + HEADER_T_SIZE, freed_block_size);
      return (void*)((char*) block_start + HEADER_T_SIZE);
    }

    bucket_idx++;
  }

  // If no appropriate blocks exist on freelist, allocate by expanding heap
  void *block_start = mem_sbrk(aligned_size);
  if (block_start == (void*) -1) {
    return NULL;
  } else {
    // Add the header
    header_t *hdr = block_start;
    hdr->size = aligned_size; // the amt we "actually" used for this alloc, including the header
    hdr->next = NULL;

    // Return a pointer to the writable memory (right after header)
    // printf("alloc from sbrk: %p, %lx\n", (char *)block_start + HEADER_T_SIZE, aligned_size);
    return (void*)((char*) block_start + HEADER_T_SIZE);
  }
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
  // printf("free %p, %lx\n", (char *)hdr + HEADER_T_SIZE, hdr->size);
  // determine the total size, and bin to return this block to
  // int aligned_size = ALIGN(HEADER_T_SIZE + hdr->size);
  int bucket_idx = floor_log2(hdr->size); // stored by size, including header

  // add the block to the appropriately-sized freelist
  header_t *bin_head = binned_freelist[bucket_idx];
  hdr->next = bin_head;
  binned_freelist[bucket_idx] = hdr;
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
  copy_size = *(size_t*)((uint8_t*)ptr - HEADER_T_SIZE);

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

