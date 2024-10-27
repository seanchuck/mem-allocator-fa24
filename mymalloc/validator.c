/*
 * validator.c - 6.172 Malloc Validator
 *
 * Validates a malloc/free/realloc implementation.
 *
 * Copyright (c) 2010, R. Bryant and D. O'Hallaron, All rights reserved.
 * May not be used, modified, or copied without permission.
 */

#include "./validator.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "./config.h"
#include "./memlib.h"

// The following routines manipulate the range list, which keeps
// track of the extent of every allocated block payload. We use the
// range list to detect any overlapping allocated blocks.

// add_range - As directed by request opnum in trace tracenum,
// we've just called the student's malloc to allocate a block of
// size bytes at addr lo. After checking the block for correctness,
// we create a range struct for this block and add it to the range list.
static int add_range(const malloc_impl_t* impl, range_t** ranges, char* lo,
                     int size, int tracenum, int opnum) {
  assert(size > 0);
  char *hi = lo + size - 1;
  // You can use this as a buffer for writing messages with sprintf.
  char msg[MAXLINE];

  // Payload addresses must be R_ALIGNMENT-byte aligned
  if (!IS_ALIGNED(lo)) {
    sprintf(msg, "Allocated range is not R_ALIGNMENT-byte aligned.");
    malloc_error(tracenum, opnum, msg);
    return 0;
  }

  // The payload must lie within the extent of the heap
  if (lo < (char*) mem_heap_lo() || (char*) mem_heap_hi() < hi) {
    sprintf(msg, "Allocated range is not within the heap boundaries.");
    malloc_error(tracenum, opnum, msg);
    return 0;
  }

  // The payload must not overlap any other payloads
  for (range_t *range = *ranges; range != NULL; range = range->next) {
    if (!(range->hi < lo || hi < range->lo)) {
      sprintf(msg, "Allocated range overlaps an existing range.");
      malloc_error(tracenum, opnum, msg);
      return 0;
    }
  }

  // Everything looks OK, so remember the extent of this block by creating a
  // range struct and adding it the range list.
  range_t *allocated_range = malloc(sizeof(range_t));
  allocated_range->lo = lo;
  allocated_range->hi = hi;
  allocated_range->next = *ranges;
  *ranges = allocated_range;
  return 1;
}

// remove_range - Free the range record of block whose payload starts at lo
static void remove_range(range_t** ranges, char* lo) {
  if (ranges == NULL || *ranges == NULL) {
    return;
  }

  range_t *current = *ranges;
  // Iterate the linked list until you find the range with a matching lo
  // payload and remove it.  Remember to properly handle the case where the
  // payload is in the first node, and to free the node after unlinking it.
  if (current != NULL && current->lo == lo) {
    *ranges = current->next;
    free(current);
    return;
  }

  range_t *previous = current;
  current = current->next;
  while (current != NULL) {
    if (current->lo == lo) {
      previous->next = current->next;
      free(current);
      return;
    }
    
    previous = current;
    current = current->next;
  }
}

// clear_ranges - free all of the range records for a trace
static void clear_ranges(range_t** ranges) {
  range_t *p;
  range_t *pnext;
  for (p = *ranges; p != NULL; p = pnext) {
    pnext = p->next;
    free(p);
  }

  *ranges = NULL;
}

// eval_mm_valid - Check the malloc package for correctness
int eval_mm_valid(const malloc_impl_t* impl, trace_t* trace, int tracenum) {
  int i = 0;
  int index = 0;
  int size = 0;
  int oldsize = 0;
  char *newp = NULL;
  char *oldp = NULL;
  char *p = NULL;
  range_t *ranges = NULL;

  // Reset the heap.
  impl->reset_brk();

  // Call the mm package's init function
  if (impl->init() < 0) {
    malloc_error(tracenum, 0, "impl init failed.");
    return 0;
  }

  // Interpret each operation in the trace in order
  for (i = 0; i < trace->num_ops; i++) {
    index = trace->ops[i].index;
    size = trace->ops[i].size;
    switch (trace->ops[i].type) {
      case ALLOC:
        // Call the student's malloc
        if ((p = (char*)impl->malloc(size)) == NULL) {
          malloc_error(tracenum, i, "impl malloc failed. returned NULL");
          return 0;
        }

        // Test the range of the new block for correctness and add it
        // to the range list if OK. The block must be aligned properly,
        // and must not overlap any currently allocated block.
        if (add_range(impl, &ranges, p, size, tracenum, i) == 0) {
          return 0;
        }

        // Fill the allocated region with some unique data that you can check
        // for if the region is copied via realloc.
        memset(p, 'X', size);

        // Remember region
        trace->blocks[index] = p;
        trace->block_sizes[index] = size;
        break;
      case REALLOC:
        // Call the student's realloc
        oldp = trace->blocks[index];
        if ((newp = (char*)impl->realloc(oldp, size)) == NULL) {
          malloc_error(tracenum, i, "impl realloc failed. returned NULL");
          return 0;
        }

        // Remove the old region from the range list
        remove_range(&ranges, oldp);
        // Check new block for correctness and add it to range list
        if (add_range(impl, &ranges, newp, size, tracenum, i) == 0) {
          return 0;
        }

        // Make sure that the new block contains the data from the old block,
        // and then fill in the new block with new data that you can use to
        // verify the block was copied if it is resized again.
        oldsize = trace->block_sizes[index];
        if (size < oldsize) {
          oldsize = size;
        }

        for (size_t byte_i = 0; byte_i < oldsize; byte_i++) {
          if (newp[byte_i] != 'X') {
            malloc_error(tracenum, i, "realloc operation did not preserve original data.");
            return 0;
          }
        }

        memset(newp, 'X', size);

        // Remember region
        trace->blocks[index] = newp;
        trace->block_sizes[index] = size;
        break;
      case FREE:
        // Remove region from list and call student's free function
        p = trace->blocks[index];
        remove_range(&ranges, p);
        impl->free(p);
        break;
      case WRITE:
        break;
      default:
        app_error("Nonexistent request type in eval_mm_valid");
    }
  }

  // Free ranges allocated and reset the heap.
  impl->reset_brk();
  clear_ranges(&ranges);

  // As far as we know, this is a valid malloc package
  return 1;
}
