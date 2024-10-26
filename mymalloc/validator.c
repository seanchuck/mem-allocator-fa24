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
  char *hi = lo + size - 1;
  // we do checks on just this singular block?

  // You can use this as a buffer for writing messages with sprintf.
  char msg[MAXLINE];

  assert(size > 0);

  // Payload addresses must be R_ALIGNMENT-byte aligned; 
  // TODO: does right address also need to be aligned?
  if (!IS_ALIGNED(lo)) {
    sprintf(msg, "Ranges are not R_ALIGNMENT-byte aligned!");
    // printf("%s\n", msg);
    return 0; // failiure
  }

  // The payload must lie within the extent of the heap
  // lo and hi are inclusive
  if (lo < (char*) mem_heap_lo() || hi > (char*) mem_heap_hi()) {
    sprintf(msg, "Payload does not lie within the heap!");
    // printf("%s\n", msg);
    return 0; // failiure
  }

  // The payload must not overlap any other payloads
  // iterate over payloads to look for overlap
  range_t *existing_range = *ranges;
  while (existing_range != NULL) {
    if (!(hi < existing_range->lo || lo > existing_range->hi)) {
      sprintf(msg, "Payload overlaps existing payload!");
      // printf("%s\n", msg);
      return 0; // failiure
    }
    existing_range = existing_range->next;
  }

  // Everything looks OK, so remember the extent of this block by creating a
  // range struct and adding it the range list.
  range_t *new_block = malloc(sizeof(range_t)); // TODO: change to use impl malloc?
  new_block->hi = hi;
  new_block->lo = lo;
  new_block->next = *ranges;
  *ranges = new_block; // double pointer lets us directly modify the head of the list

  return 1;
}

// remove_range - Free the range record of block whose payload starts at lo
static void remove_range(range_t** ranges, char* lo) {
  if (ranges == NULL || *ranges == NULL) {
    return; // Nothing to remove if ranges or *ranges is NULL
  }

  range_t* current_range = *ranges;
  range_t **prevpp = ranges;

  // Iterate the linked list until you find the range with a matching lo
  // payload and remove it.  Remember to properly handle the case where the
  // payload is in the first node, and to free the node after unlinking it.

  // remove head
  if (current_range != NULL && current_range->lo == lo) {
    *ranges = current_range->next;
    free(current_range);
    return;
  }

  // iterate to find correct block
  while (current_range != NULL) {
    if (current_range->lo == lo) {
      *prevpp = current_range->next;
      free(current_range);
      return;
    }
    prevpp = &current_range->next; // pointer to the next pointer
    current_range = current_range->next;
  }
}

// clear_ranges - free all of the range records for a trace
static void clear_ranges(range_t** ranges) {
  range_t* p;
  range_t* pnext;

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
  char* newp = NULL;
  char* oldp = NULL;
  char* p = NULL;
  range_t* ranges = NULL;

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
      case ALLOC:  // malloc

        // Call the student's malloc
        if ((p = (char*)impl->malloc(size)) == NULL) {
          malloc_error(tracenum, i, "impl malloc failed. Returned NULL.");
          return 0;
        }

        // Test the range of the new block for correctness and add it
        // to the range list if OK. The block must be  be aligned properly,
        // and must not overlap any currently allocated block.
        if (add_range(impl, &ranges, p, size, tracenum, i) == 0) {
          return 0;
        }

        // Fill the allocated region with some unique data that you can check
        // for if the region is copied via realloc.

        // TODO(project3): YOUR CODE HERE
        memset(p, 'X', size);

        // Remember region
        trace->blocks[index] = p;
        trace->block_sizes[index] = size;
        break;

      case REALLOC:  // realloc

        // Call the student's realloc
        oldp = trace->blocks[index];
        if ((newp = (char*)impl->realloc(oldp, size)) == NULL) {
          malloc_error(tracenum, i, "impl realloc failed. Returned NULL");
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

        // TODO(project3): YOUR CODE HERE
        // check oldsize data is copied over correctly
        for (size_t i = 0; i < oldsize; i++) {
          // printf("%d", newp[i]);
          if (newp[i] != 'X') {
            // can test correctness by memsetting one byte less than expected
            malloc_error(tracenum, i, "realloc altered original data!");
            return 0;
          }
        }

        // fill with data again
        memset(newp + oldsize, 'X', size - oldsize);

        // Remember region
        trace->blocks[index] = newp;
        trace->block_sizes[index] = size;
        break;

      case FREE:  // free

        // Remove region from list and call student's free function
        p = trace->blocks[index];
        remove_range(&ranges, p);
        impl->free(p);
        break;

      case WRITE:  // write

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
