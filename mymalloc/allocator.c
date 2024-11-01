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

typedef struct free_block_t {
  struct free_block_t *previous;
  struct free_block_t *next;
} free_block_t;

typedef struct header_t {
  size_t size;
  struct header_t *previous;
} header_t;

#define HEADER_T_SIZE ALIGN(sizeof(header_t))

// Note: Max allocation request can fit in 2^31 but including size of headers
//       (>= 8 bytes) would require a 2^32 bin. Thus, 32 + 1 = 33 bins.
#define NUM_BINS 33
#define LOWER_BIN_IDX(size) (31 - __builtin_clz((size)))

free_block_t *freed_bins[NUM_BINS];
header_t *last_allocation;

void *decrement_by(void *ptr, size_t offset) {
  return (void*)((char*) ptr - offset);
}

void *increment_by(void *ptr, size_t offset) {
  return (void*)((char*) ptr + offset);
}

header_t *get_header(void *ptr) {
  return decrement_by(ptr, HEADER_T_SIZE);
}

size_t get_size(header_t *hdr) {
  return hdr->size & ~1;
}

void free_block(int bin_idx, free_block_t *block) {
  header_t *hdr = decrement_by(block, HEADER_T_SIZE);
  hdr->size |= 1;
  // block->previous = NULL;
  block->next = freed_bins[bin_idx];
  // if (freed_bins[bin_idx] != NULL) {
  //   freed_bins[bin_idx]->previous = block;
  // }

  freed_bins[bin_idx] = block;
}

void split_block(header_t *block_hdr, size_t requested_size) {
  size_t excess_size = get_size(block_hdr) - requested_size;
  header_t *excess_hdr = increment_by(block_hdr, requested_size);
  excess_hdr->previous = block_hdr->previous;
  excess_hdr->size = excess_size;
  if (block_hdr != last_allocation) {
    header_t *next_hdr = increment_by(block_hdr, get_size(block_hdr));
    next_hdr->previous = excess_hdr;
  }

  int excess_bin_idx = LOWER_BIN_IDX(get_size(excess_hdr));
  free_block(excess_bin_idx, increment_by(excess_hdr, HEADER_T_SIZE));
  block_hdr->size = requested_size;
  block_hdr->previous = NULL;
}

// check - This checks our all of the invariants of the allocator:
// 1. The header before every block points to either the beginning of the 
//    next block, or the end of the heap.
// 2. Every block in the bins is within the size bounds of its 
//    associated bin.
int my_check() {
  char *lo = (char*)mem_heap_lo();
  char *hi = (char*)mem_heap_hi() + 1;
  char *ptr = lo;
  while (lo <= ptr && ptr < hi) {
    header_t *hdr = (header_t*) ptr;
    size_t size = get_size(hdr);
    if (size == 0) {
      printf("Issue with block headers detected. Allocated block has a size of 0.\n");
      printf("Header address: %p\n", hdr);
      return -1;
    }

    ptr += size;
  }

  if (ptr != hi) {
    printf("Issue with block headers detected. Allocated blocks do not neatly fill up heap.\n");
    printf("Heap address space: %p - %p\n", lo, hi);
    printf("Allocator address end: %p\n", ptr);
    return -1;
  }

  for (int idx = 0; idx < NUM_BINS; idx++) {
    for (free_block_t *block = freed_bins[idx]; block != NULL; block = block->next) {
      header_t *hdr = get_header(block);
      size_t size = hdr->size;
      size_t smallest_bin_size = 1UL << idx;
      size_t largest_bin_size = 2 * smallest_bin_size - 1;
      if ((size & 1) != 1) {
        printf("Issue with a block detected. Free block is not marked as free.\n");
        printf("Block address: %p\n", block);
        return -1;
      }

      size = get_size(hdr);
      if (size > 2147483647) {
        printf("Issue with a block detected. Free block has too large of a size.\n");
        printf("Block size: %lu\n", size);
        return -1;
      } else if (size < smallest_bin_size) {
        printf("Issue with a block detected. Free block has too small of a size for its bin.\n");
        printf("Block size: %lu\n", size);
        printf("Bin size range: %lu - %lu\n", smallest_bin_size, largest_bin_size);
        return -1;
      } else if (size > largest_bin_size) {
        printf("Issue with a block detected. Free block has too large of a size for its bin.\n");
        printf("Block size: %lu\n", size);
        printf("Bin size range: %lu - %lu\n", smallest_bin_size, largest_bin_size);
        return -1;
      }
    }
  }

  return 0;
}

// init - Initialize the malloc package.  Called once before any other
// calls are made. Returns 0 on success; 1 on failure.
int my_init() {
  last_allocation = NULL;
  for (int i = 0; i < NUM_BINS; i++) {
    freed_bins[i] = NULL;
  }

  return 0;
}

//  malloc - Allocate a block by incrementing the brk pointer.
//  Always allocate a block whose size is a multiple of the alignment.
void *my_malloc(size_t size) {
  if (size == 0) {
    return NULL;
  }

  // Grab an appropriately-sized block from the binned freelist,
  // rounding up to next bin if the total block size is not a power of
  // 2.
  size_t requested_size = ALIGN(HEADER_T_SIZE + size);
  int expected_bin_idx = LOWER_BIN_IDX(requested_size);

  // Attempts to allocate min-size block larger than required size.
  int bin_idx = expected_bin_idx;
  while (bin_idx < NUM_BINS) {
    free_block_t *previous = NULL;
    free_block_t *block = freed_bins[bin_idx];
    while (block != NULL && get_size(get_header(block)) < requested_size) {
      previous = block;
      block = block->next;
    }

    if (block != NULL) {
      if (previous == NULL) {
        freed_bins[bin_idx] = block->next;
      } else {
        previous->next = block->next;
      }

      block->next = NULL;
      header_t *block_hdr = get_header(block);
      size_t excess_size = get_size(block_hdr) - requested_size;
      if (bin_idx > expected_bin_idx && excess_size >= HEADER_T_SIZE + sizeof(free_block_t)) {
        split_block(block_hdr, requested_size);
      }

      last_allocation = block_hdr;
      return block;
    }

    bin_idx++;
  }

  // If no appropriate blocks exist on freelist, allocate by expanding heap.
  void *block = mem_sbrk(requested_size);
  if (block == (void*) -1) {
    return NULL;
  }

  header_t *hdr = (header_t*) block;
  hdr->size = requested_size;
  hdr->previous = last_allocation;
  last_allocation = hdr;

  // Return a pointer to the writable memory (right after header).
  return increment_by(block, HEADER_T_SIZE);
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
  header_t *hdr = get_header(ptr);
  int bin_idx = LOWER_BIN_IDX(get_size(hdr));
  free_block(bin_idx, ptr);
}

// realloc - Implemented simply in terms of malloc and free
void *my_realloc(void *old_ptr, size_t size) {
  if (old_ptr == NULL) {
    return my_malloc(size);
  }

  // Get the size of the old block of memory. Take a peek at my_malloc(),
  // where we stashed this in the SIZE_T_SIZE bytes directly before the
  // address we returned. Now we can back up by that many bytes and read
  // the size.
  header_t *hdr = get_header(old_ptr);
  size_t block_size = get_size(hdr) - HEADER_T_SIZE;
  if (size <= block_size) {
    return old_ptr;
  }

  // Allocate a new chunk of memory, and fail if that allocation fails.
  void *ptr = my_malloc(size);
  if (ptr == NULL) {
    return NULL;
  }

  memcpy(ptr, old_ptr, block_size);
  my_free(old_ptr);
  return ptr;
}
