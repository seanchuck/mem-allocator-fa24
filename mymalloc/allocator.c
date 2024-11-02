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

typedef struct freelist_t {
  struct freelist_t* next;
  struct freelist_t* prev;
} freelist_t;

typedef struct header_t {
  size_t size;  // lowest bit is "in-use" bit; size is aligned_size =
                // (HEADER_T_SIZE + alloc_size)
  struct header_t* prev;
} header_t;

#define HEADER_T_SIZE ALIGN(sizeof(header_t))

void set_used_bit(header_t* hdr, int in_use) {
  if (in_use) {
    hdr->size |= 1;
  } else {
    hdr->size &= ~1;
  }
}

int check_used_bit(header_t* hdr) { return (hdr->size & 1); }

int get_bin_index(size_t aligned_size) {
  return 31 - __builtin_clz(aligned_size);  // update
}

header_t* get_header(void* ptr) {
  return (header_t*)((char*)ptr - HEADER_T_SIZE);
}

header_t* get_next_block(header_t* hdr) {
  return (header_t*)((char*)hdr + (hdr->size & ~1));
}

freelist_t* freelist_from_header(header_t* hdr) {
  return (freelist_t*)((char*)hdr + HEADER_T_SIZE);
}

size_t get_size(header_t* hdr) { return (hdr->size & ~1); }

// Our "binned" free list: The bins represent ranges; for example, bin index 3
// contains blocks sizes (2^2–2^3) everything in bins includes
// algined_size(HEADER_T_SIZE + requested_size)
#define NUM_BINS 32

freelist_t* binned_freelist[NUM_BINS];  // array of pointers to freelist objects
// pointer to last block has been sbrkd

header_t* last_sbrk_block;

void free_block(int bin_idx, freelist_t* block) {
  header_t* hdr = (void*)((char*)block - HEADER_T_SIZE);
  block->prev = NULL;  // UPDATE
  set_used_bit(hdr, 0);
  block->next = binned_freelist[bin_idx];
  if (binned_freelist[bin_idx] != NULL) {
    binned_freelist[bin_idx]->prev = block;
  }

  binned_freelist[bin_idx] = block;
}

void split_block(header_t* block_hdr, size_t requested_size) {
  size_t excess_size = get_size(block_hdr) - requested_size;
  header_t* excess_hdr = (void*)((char*)block_hdr + requested_size);

  excess_hdr->size = excess_size;
  excess_hdr->prev = block_hdr;
  if (block_hdr != last_sbrk_block) {
    header_t* next_hdr = (void*)((char*)block_hdr + get_size(block_hdr));
    next_hdr->prev = excess_hdr;
  } else {
    last_sbrk_block = excess_hdr;
  }

  freelist_t* excess_freelist_block = (void*)((char*)excess_hdr + HEADER_T_SIZE);
  int excess_bin_idx = get_bin_index(excess_size);
  free_block(excess_bin_idx, excess_freelist_block);
  block_hdr->size = requested_size;
}

void remove_from_bin(header_t* hdr) {
  int bin_idx = get_bin_index(get_size(hdr));
  freelist_t* freelist_block = freelist_from_header(hdr);
  freelist_t* previous_free_block = freelist_block->prev;
  freelist_t* next_free_block = freelist_block->next;
  if (previous_free_block != NULL && next_free_block != NULL) {
    previous_free_block->next = next_free_block;
    next_free_block->prev = previous_free_block;
  } else if (previous_free_block != NULL && next_free_block == NULL) {
    previous_free_block->next = NULL;
  } else if (previous_free_block == NULL && next_free_block != NULL) {
    binned_freelist[bin_idx] = next_free_block;
    next_free_block->prev = NULL;
  } else if (previous_free_block == NULL && next_free_block == NULL) {
    binned_freelist[bin_idx] = NULL;
  }

  freelist_block->next = NULL;
  freelist_block->prev = NULL;
}

/**
* Coalesce left_hdr and the block to right of it into left_hdr
* Must check first that both blocks are not in use.
* Returns the start hdr of the coalesced blocks.
*/
header_t* coalesce_right(header_t* left_hdr) {
  header_t* right_hdr = get_next_block(left_hdr);
  if (check_used_bit(left_hdr) || check_used_bit(right_hdr)) {
    return left_hdr;
  }

  remove_from_bin(right_hdr);
  left_hdr->size += get_size(right_hdr);
  set_used_bit(left_hdr, 0);

  if (right_hdr == last_sbrk_block) {
    last_sbrk_block = left_hdr;
  } else {
    header_t* next_from_coalesce = get_next_block(left_hdr);
    next_from_coalesce->prev = left_hdr;
  }

  return left_hdr;
}

header_t* coalesce_left(header_t* left_hdr) {
  header_t* right_hdr = get_next_block(left_hdr);
  if (check_used_bit(left_hdr) || check_used_bit(right_hdr)) {
    return left_hdr;
  }

  remove_from_bin(left_hdr);
  left_hdr->size += (right_hdr->size & ~1);  // Mask out in-use bit

  set_used_bit(left_hdr, 0);
  if (right_hdr == last_sbrk_block) {
    last_sbrk_block = left_hdr;  // if right is last, update last_sbrk_block
  } else {
    header_t* next_from_coalesce = get_next_block(left_hdr);
    next_from_coalesce->prev = left_hdr;
  }

  return left_hdr;
}

int counter = 0;
int my_check() {
  char* lo = (char*)mem_heap_lo();
  char* hi = (char*)mem_heap_hi() + 1;
  char* ptr = lo;
  while (lo <= ptr && ptr < hi) {
    header_t* hdr = (header_t*)ptr;
    ptr += (hdr->size & ~1);
  }

  if (ptr != hi) {
    return -1;
  }

  return 0;
}

int my_init() {
  for (int i = 0; i < NUM_BINS; i++) {
    binned_freelist[i] = NULL;
  }

  last_sbrk_block = NULL;
  return 0;
}

/**
* Allocates a block whose size is a always a multiple of the alignment (16
* bytes).
*
* Attempts, to allocate a block off the existing freelist. If no appropriate
* blocks exist allocates a new block by incrementing the brk pointer
* (increasing the heap size).
*
* Returns a pointer to the contiguous block of newly allocated memory at least
* size bytes long. Returns a NULL pointer if size is 0 or allocation is
* unsuccesful.
*/
void* my_malloc(size_t size) {
  if (size == 0) {
    return NULL;
  }

  size_t aligned_size = ALIGN(size + HEADER_T_SIZE);  // 16-byte aligned --> keep constant (size +
  int expected_bin_idx = get_bin_index(aligned_size);
  int bin_idx = expected_bin_idx;
  // 1. check freelist bins
  // iterate through bins
  while (bin_idx < NUM_BINS) {
    freelist_t* prev_freelist_block = NULL;
    freelist_t* freelist_block = binned_freelist[bin_idx];
    while ((freelist_block != NULL) &&
           ((get_size(get_header(freelist_block))) <= aligned_size)) {
      prev_freelist_block = freelist_block;
      freelist_block = freelist_block->next;
    }

    if (freelist_block != NULL) {
      header_t* curr_header = get_header(freelist_block);
      remove_from_bin(curr_header);
      size_t excess_size = (curr_header->size & ~1) - aligned_size;
      if (bin_idx > expected_bin_idx &&
          excess_size >= (HEADER_T_SIZE + sizeof(freelist_t))) {
        split_block(curr_header, aligned_size);
      }

      set_used_bit(curr_header, 1);
      return (void*)freelist_block;
    }

    bin_idx++;
  }

  void* ptr = mem_sbrk(aligned_size);
  if (ptr == (void*)-1) {
    return NULL;
  } else {
    header_t* sbrk_block = (header_t*)ptr;
    sbrk_block->size = aligned_size;
    set_used_bit(sbrk_block, 1);
    sbrk_block->prev = last_sbrk_block;
    last_sbrk_block = sbrk_block;
    return (void*)((char*)sbrk_block + HEADER_T_SIZE);
  }
}

/**
* Frees a currently allocated block of memory.
* The argument must be a pointer previously allocated by malloc or realloc.
*/
void my_free(void* ptr) {
  if (ptr == NULL) {
    return;
  }

  header_t* hdr = get_header(ptr);
  header_t* coalesced_hdr = hdr;
  set_used_bit(hdr, 0);
  header_t* next_hdr = get_next_block(hdr);
  if ((next_hdr != NULL) && (hdr != last_sbrk_block) &&
      (!check_used_bit(next_hdr))) {
    coalesced_hdr = coalesce_right(hdr);  // want to remove item on right
  }

  header_t* prev_hdr = coalesced_hdr->prev;
  if ((prev_hdr != NULL) && (!check_used_bit(prev_hdr))) {
    coalesced_hdr = coalesce_left(prev_hdr);  // coalesced block not in bin yet
  }

  int bin_idx = get_bin_index(get_size(coalesced_hdr));
  freelist_t* bin_start = binned_freelist[bin_idx];
  freelist_t* to_free = freelist_from_header(coalesced_hdr);
  free_block(bin_idx, to_free);
}

void* my_realloc(void* old_ptr, size_t new_size) {
  if (old_ptr == NULL) {
    return my_malloc(new_size);
  }

  header_t* hdr = get_header(old_ptr);
  size_t block_size = (get_size(hdr)) - HEADER_T_SIZE;
  if (new_size <= block_size) {
    return old_ptr;
  }

  if (hdr == last_sbrk_block) {
    size_t extra_size = ALIGN(new_size - block_size);
    mem_sbrk(extra_size);
    hdr->size += extra_size;
    return old_ptr;
  }

  void* ptr = my_malloc(new_size);
  if (ptr == NULL) {
    return NULL;
  }

  memcpy(ptr, old_ptr, block_size);
  my_free(old_ptr);
  return ptr;
}