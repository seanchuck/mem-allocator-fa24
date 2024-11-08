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

// -- - -- -- - -- -- - -- DEFINITIONS -- -- -- - - -- -- - -- - -- -
#define HEADER_T_SIZE ALIGN(sizeof(header_t))
#define NUM_RANGED_BINS 32
#define NUM_FIXED_BINS 8
#define FIXED_BIN_MAX_SIZE (0x10 * NUM_FIXED_BINS)

// Idea: make this as large as possible without sign. affecting mem utilization for traces
#define SMALL_SBRK_THRESHOLD 128 // the number of bytes considered a "small" sbrk
#define SMALL_SBRK_SIZE 4096*2 // the number of bytes to allocate on a small sbrk

// doubly-linked node item representing a block in the binned freelist
typedef struct freelist_t {
  struct freelist_t* next;
  struct freelist_t* prev;
} freelist_t;

// node item representing a 
typedef struct header_t {
  size_t size;  // lowest bit is "in-use" bit; size is aligned_size =
                // (HEADER_T_SIZE + alloc_size)
  struct header_t* prev; // points to previous header in physical memory
} header_t;


// Our "binned" free list: The bins represent ranges; for example, bin index 3
// contains blocks sizes (2^2–2^3). Object are binned by (size + HEADER_T_SIZE)
freelist_t* ranged_bins[NUM_RANGED_BINS]; // bodttom (6) are empty ???? --> forwarded to fixed_bins

// Fixed-size bins for smaller allocations from size 0x10 (16) through 0x80 (128)
freelist_t* fixed_bins[NUM_FIXED_BINS];

// pointer to last block has been sbrkd
header_t* last_sbrk_block;

// -- - -- -- - -- -- - -- POINTER FUNCTIONS -- -- -- - - -- -- - -- - -- -

// Toggle a block header's used bit:
//  - 1: in_use
//  - 0: free
void set_used_bit(header_t* hdr, int in_use) {
  if (in_use)
    hdr->size |= 1;
  else
    hdr->size &= ~1;
}

int check_used_bit(header_t* hdr) { return (hdr->size & 1); }

size_t round_up_multiple_of_16(size_t size) {
  if (size == 0)
      return 16;

  return (size + 15) & ~((size_t)15);
}


// gets the bin index for a particular size
// Note: ensure you index into the appropriate bin (fixed or ranged)
int get_bin_index(size_t aligned_size) {
  if (aligned_size <= FIXED_BIN_MAX_SIZE)
    return (aligned_size / 16) - 1; // divide by 16
  else
    return 31 - __builtin_clz(aligned_size);
}

// gets the bin for a particular size by indexing fixed bins or ranged bins
// returns a pointer to the start of the bin
freelist_t** get_bin_ptr(size_t aligned_size) {
  int index = get_bin_index(aligned_size);

  if (aligned_size <= FIXED_BIN_MAX_SIZE)
    return &fixed_bins[index];
  else
    return &ranged_bins[index];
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

// -- - -- -- - -- -- - -- HELPER FUNCTIONS -- -- -- - - -- -- - -- - -- -

// Adds block to the freelist
void add_to_freelist(freelist_t* block) {
  header_t* hdr = (void*)((char*)block - HEADER_T_SIZE);
  block->prev = NULL;

  freelist_t **bin_pointer = get_bin_ptr(get_size(hdr));
  set_used_bit(hdr, 0);

  block->next = *bin_pointer;
  // ranged_bins[bin_idx];
  if (*bin_pointer != NULL) {
    (*bin_pointer)->prev = block;
  }

  *bin_pointer = block;
}

// Remove a header's block from the freelist using the DLL
void remove_from_freelist(header_t* hdr) {
  freelist_t** bin_start = get_bin_ptr(get_size(hdr));
  freelist_t* freelist_block = freelist_from_header(hdr);
  freelist_t* previous_free_block = freelist_block->prev;
  freelist_t* next_free_block = freelist_block->next;

  if (previous_free_block != NULL && next_free_block != NULL) {
    previous_free_block->next = next_free_block;
    next_free_block->prev = previous_free_block;

  } else if (previous_free_block != NULL && next_free_block == NULL) {
    previous_free_block->next = NULL;

  } else if (previous_free_block == NULL && next_free_block != NULL) {
    *bin_start = next_free_block;
    next_free_block->prev = NULL;

  } else if (previous_free_block == NULL && next_free_block == NULL) {
    *bin_start = NULL;
  }

  freelist_block->next = NULL;
  freelist_block->prev = NULL;
}

// split block into 2 blocks: requested_size to alloc and (get_size(block_hdr)- requested_size) excess
// adds excess to freelist bins
void split_block(header_t* block_hdr, size_t requested_size) {
  // create excess block object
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

  // add excess to freelist
  freelist_t* excess_freelist_block = (void*)((char*)excess_hdr + HEADER_T_SIZE);
  add_to_freelist(excess_freelist_block);

  // update size of original block
  block_hdr->size = requested_size;
}

/**
* Coalesce left_hdr and the block to right of it into left_hdr
* Must check first that both blocks are not in use.
* Returns the start hdr of the coalesced blocks.
* Frees right block if free_right == 1; else, frees left block
*/
header_t* coalesce(header_t* left_hdr, int coalesce_right) {
  header_t* right_hdr = get_next_block(left_hdr);
  if (check_used_bit(left_hdr) || check_used_bit(right_hdr)) {
    return left_hdr;
  }

  // remove the appropriate item depending on coalescing left or right
  if (coalesce_right == 1)
    remove_from_freelist(right_hdr);
  else
    remove_from_freelist(left_hdr);

  // coalesce into the left header
  left_hdr->size += get_size(right_hdr);
  set_used_bit(left_hdr, 0);

  if (right_hdr == last_sbrk_block) {
    last_sbrk_block = left_hdr; // if right is last, update last_sbrk_block
  } else {
    header_t* next_from_coalesce = get_next_block(left_hdr);
    next_from_coalesce->prev = left_hdr;
  }

  return left_hdr;
}

/**
 * Divides memory of total size into chunks of size chunk_size and adds to the freelist.
 * Sets last divided chunk as last_sbrk_block.
 * 
 * Requires: total_size is a multiple of aligned_chunk_size
 */
void divide_sbrk_block(void *ptr, size_t total_size, size_t aligned_chunk_size) {
  // printf("\nsize: %zu\n", aligned_chunk_size);
  size_t offset = 0;
  header_t *prev_hdr = NULL;
  header_t *chunk_hdr;
  freelist_t *chunk_free;

  while (offset < total_size) {
    // printf("we chillling\n");
    // create a new chunk
    size_t remaining_size = total_size - offset;
    chunk_hdr = (header_t*)((char*)ptr + offset);
    chunk_free = freelist_from_header(chunk_hdr);
    // printf("Remaining Size: %zu, Offset: %zu, Chunk Header: %p\n", remaining_size, offset, (void*)chunk_hdr);

    if (remaining_size >= aligned_chunk_size) {
      // create a chunk_size block
      // Annotate header for the chunk
      chunk_hdr->size = aligned_chunk_size;
      chunk_hdr->prev = prev_hdr;

      // Add to freelist
      add_to_freelist(chunk_free);

      prev_hdr = chunk_hdr;
      offset += aligned_chunk_size;
    }
    // } else {
    //   // printf("in smalll space\n");
    // //   // not enough space to create a full chunk_size block
    // //   // Set up the last chunk's header with the actual remaining size
    //   chunk_hdr->size = remaining_size;
    //   chunk_hdr->prev = prev_hdr;

    // //   // Add this last block to the freelist
    //   add_to_freelist(chunk_free);
    //   break;
    // }
  }
  last_sbrk_block = chunk_hdr;
  // printf("\nmhmm\n");
  // printf("%p\n", get_next_block(last_sbrk_block));
  // printf("%p\n", mem_heap_hi() + 1);
  // printf("leaving\n");
}


// -- - -- -- - -- -- - -- MY_MEMLIB IMPLEMENTATION -- -- -- - - -- -- - -- - -- -


// int counter = 0;
int my_check() {
  char* lo = (char*)mem_heap_lo();
  char* hi = (char*)mem_heap_hi() + 1;
  char* ptr = lo;

  // get_heap_info(); // prints heap information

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
  for (int i = 0; i < NUM_RANGED_BINS; i++) {
    ranged_bins[i] = NULL;
  }

  for (int i = 0; i < NUM_FIXED_BINS; i++) {
    fixed_bins[i] = NULL;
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

  size_t aligned_size = ALIGN(size + HEADER_T_SIZE);
  freelist_t* expected_bin = *get_bin_ptr(aligned_size);

  int fixed_bin_idx = 0;
  int ranged_bin_idx = 0;

  if (aligned_size <= FIXED_BIN_MAX_SIZE) {
    fixed_bin_idx = get_bin_index(aligned_size);
  } else {
    fixed_bin_idx = NUM_FIXED_BINS; // we won't search the fixed bins
    ranged_bin_idx = get_bin_index(aligned_size);
  }

  // 1. Check FIXED_BIN for block to allocate
  if ((fixed_bin_idx < NUM_FIXED_BINS) && (fixed_bins[fixed_bin_idx] != NULL)) {
    freelist_t* freelist_block = fixed_bins[fixed_bin_idx];
    // For fixed bins, we never split or coalesce
    header_t* curr_header = get_header(freelist_block);
    remove_from_freelist(curr_header);

    set_used_bit(curr_header, 1);
    return (void*)freelist_block;
  }

  // 2. Check RANGED_BIN for block to allocate
  while (ranged_bin_idx < NUM_RANGED_BINS) { // UPDATE
    freelist_t* freelist_block = ranged_bins[ranged_bin_idx];

    // iterate until we find an appropriate bin or hit the end of the ranged list
    while ((freelist_block != NULL) && ((get_size(get_header(freelist_block))) <= aligned_size))
      freelist_block = freelist_block->next;

    if (freelist_block != NULL) {
      header_t* curr_header = get_header(freelist_block);
      size_t excess_size = get_size(curr_header) - aligned_size;

      // split if we are receiving a block from a larger bin than expected
      if ((ranged_bins[ranged_bin_idx] != expected_bin) && (excess_size >= (HEADER_T_SIZE + sizeof(freelist_t)))) {
        remove_from_freelist(curr_header);
        split_block(curr_header, aligned_size);
      } else {
        remove_from_freelist(curr_header);
      }

      set_used_bit(curr_header, 1);
      return (void*)freelist_block;
    }

    ranged_bin_idx++;
  }


  // 3. SBRK from heap to allocate new block, if nothing found in freelist bins

  size_t small_aligned_size = 0;
  if (aligned_size <= SMALL_SBRK_THRESHOLD) {
    // solve many small sbrks by just doing a single large one instead to amortize cost
    small_aligned_size = aligned_size;
    // make the aligned_size a multiple of small_aligned_size
    aligned_size = SMALL_SBRK_SIZE;
    aligned_size = ((aligned_size + small_aligned_size - 1) / small_aligned_size) * small_aligned_size;

  }
  // } else if (aligned_size <= FIXED_BIN_MAX_SIZE) {
  //   // for small blocks, we have fixed pow 2 sizes
  //   aligned_size = round_up_multiple_of_16(aligned_size);
  // }

  void *ptr = mem_sbrk(aligned_size);
  if (ptr == (void*)-1) {
    return NULL;
  } else {
    header_t* sbrk_block = (header_t*)ptr;
    sbrk_block->prev = last_sbrk_block;

    if (small_aligned_size != 0) {
      // small block allocation: divide into many chunks of chunk_size
      sbrk_block->size = small_aligned_size;
      set_used_bit(sbrk_block, 1);

      // sets last_sbrk_block appropriately
      divide_sbrk_block((void*)get_next_block(sbrk_block), aligned_size - small_aligned_size, small_aligned_size);
      get_next_block(sbrk_block)->prev = sbrk_block; // connect prev pointer from divided blocks
    } else {
      // typical allocation
      sbrk_block->size = aligned_size;
      set_used_bit(sbrk_block, 1);
      last_sbrk_block = sbrk_block;
    }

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

  // size_t size = get_size(hdr);
  // skip coalescing for small blocks
  // if (size > FIXED_BIN_MAX_SIZE) {
    // Right coalesce
  header_t* next_hdr = get_next_block(hdr);
  if ((next_hdr != NULL) && (hdr != last_sbrk_block) &&
      (!check_used_bit(next_hdr))) {
    coalesced_hdr = coalesce(hdr, 1);  // 1: remove right block
  }

  // Left coalesce
  header_t* prev_hdr = coalesced_hdr->prev;
  if ((prev_hdr != NULL) && (!check_used_bit(prev_hdr))) {
    coalesced_hdr = coalesce(prev_hdr, 0); // 0: remove left block
  }
  // }

  // add (potentially) coalesced block back to freelist
  // int bin_idx = get_bin_index(get_size(coalesced_hdr));
  freelist_t* to_free = freelist_from_header(coalesced_hdr);
  add_to_freelist(to_free);
}

void* my_realloc(void* old_ptr, size_t new_size) {
  if (old_ptr == NULL) {
    return my_malloc(new_size);
  }

  header_t* hdr = get_header(old_ptr);
  size_t block_size = (get_size(hdr)) - HEADER_T_SIZE;

  // if new_size is smaller, just return same pointer
  if (new_size <= block_size) {
    // TODO: potentially split block
    return old_ptr;
  }

  // can just increase last block memory by sbrking
  if (hdr == last_sbrk_block) {
    // no need to change bins, since it's not in a bin yet!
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


/**
 * Prints information regarding the heap state
 * In particular, the information about header_t
 */
void get_heap_info(void) {
  header_t *current_hdr = last_sbrk_block;

  printf("----------------------------------------------\n");
  printf("| heap lo: %p\n", mem_heap_lo());
  printf("| heap hi: %p\n", mem_heap_hi() + 1);

  // for (; current_hdr != NULL; current_hdr = current_hdr->prev) {
    printf("| Address: %p\n", current_hdr);
    printf("| Previous: %p\n", current_hdr->prev);
    printf("| Size: %zu\n", current_hdr->size);
    printf("| Used: %d\n\n", check_used_bit(current_hdr));
  // }

  printf("----------------------------------------------\n");
}