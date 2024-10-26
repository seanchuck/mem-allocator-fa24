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

#include "./allocator_interface.h"
#include "./memlib.h"
#define BAD_SIZE 4101

// // Don't call libc malloc!
// #define malloc(size) / (USE_BAD_MALLOC)
// #define free(ptr) // (USE_BAD_FREE)
// #define realloc(ptr, size) // (USE_BAD_REALLOC)


/**
 * Testing strategy:
 *  - V2: bad_malloc or bad_realloc returns null
 *  - allocated ranges (just lo) are not 16-byte aligned
 *  - V3: allocated ranges not within heap
 *  - allocated ranges overlap
 *  - on realloc, heap is not copied over
 */


// V1: Provided bad implementation
int bad_init_v1();
int bad_check_v1();
void* bad_malloc_v1(size_t size);
void bad_free_v1(void* ptr);
void* bad_realloc_v1(void* ptr, size_t size);

// V2: checks returning NULL
void* bad_malloc_v2(size_t size);
void bad_free_v2(void* ptr);
void* bad_realloc_v2(void* ptr, size_t size);

// V3: allocates pointer outside of heap
void* bad_malloc_v3(size_t size);
void bad_free_v3(void* ptr);
void* bad_realloc_v3(void* ptr, size_t size);


//  -- - - WRAPPERS to use different bad implementations! - -- -- 

// bad_init - Does nothing.
int bad_init() { 
  return bad_init_v1();
}

// bad_check - No checker.
int bad_check() {
  return bad_check_v1();
}

// bad_malloc - Allocate a block by incrementing the brk pointer.
// Always allocate a block whose size is not a multiple of the alignment,
// and may not fit the requested allocation size.
void* bad_malloc(size_t size) {
  return bad_malloc_v1(size);
}

// bad_free - Freeing a block does nothing.
void bad_free(void* ptr) {
  return bad_free_v1(ptr);
}

// bad_realloc - Implemented simply in terms of bad_malloc and bad_free, but
// lacks copy step.
void* bad_realloc(void* ptr, size_t size) {
  return bad_realloc_v1(ptr, size);
}

// call mem_reset_brk.
void bad_reset_brk() { mem_reset_brk(); }

// call mem_heap_lo
void* bad_heap_lo() { return mem_heap_lo(); }

// call mem_heap_hi
void* bad_heap_hi() { return mem_heap_hi(); }


// -- - -- V1: Initial bad allocator -- -- -- -- 

// bad_init - Does nothing.
int bad_init_v1() { return 0; }

// bad_check - No checker.
int bad_check_v1() { return 1; }

// bad_malloc - Allocate a block by incrementing the brk pointer.
// Always allocate a block whose size is not a multiple of the alignment,
// and may not fit the requested allocation size.
void* bad_malloc_v1(size_t size) {
  size = BAD_SIZE;  // Overrides input, and has bad alignent.
  void* p = mem_sbrk(size);

  if (p == (void*)-1) {
    // The heap is probably full, so return NULL.
    return NULL;
  } else {
    return p;
  }
}

// bad_free - Freeing a block does nothing.
void bad_free_v1(void* ptr) {
  // Do nothing.
}

// bad_realloc - Implemented simply in terms of bad_malloc and bad_free, but
// lacks copy step.
void* bad_realloc_v1(void* ptr, size_t size) {
  void* newptr;

  // Allocate a new chunk of memory, and fail if that allocation fails.
  newptr = bad_malloc_v1(size);

  if (NULL == newptr) {
    return NULL;
  }

  // Release the old block.
  bad_free_v1(ptr);

  // Return a pointer to the new block.
  return newptr;
}


// -- - --  V2: bad_malloc and bad_realloc return NULL !-- -- -- -- 

// bad_malloc - Allocate a block by incrementing the brk pointer.
// Always allocate a block whose size is not a multiple of the alignment,
// and may not fit the requested allocation size.
void* bad_malloc_v2(size_t size) {
  return NULL;
}

// bad_free - Freeing a block does nothing.
void bad_free_v2(void* ptr) {
  // Do nothing.
}

// bad_realloc - Implemented simply in terms of bad_malloc and bad_free, but
// lacks copy step.
void* bad_realloc_v2(void* ptr, size_t size) {
  return NULL;
}



// -- - --  V3: allocated ranges are outside of heap-- -- -- -- 
void* bad_malloc_v3(size_t size) {
  return mem_heap_hi() + 1;
}

// bad_free - Freeing a block does nothing.
void bad_free_v3(void* ptr) {
  // Do nothing.
}

// bad_realloc - Implemented simply in terms of bad_malloc and bad_free, but
// lacks copy step.
void* bad_realloc_v3(void* ptr, size_t size) {
  return mem_heap_lo() - 1;
}


// V4 TODO: - -- -- -- allocated ranges overlap - --- -
// V5 TODO:  ---  -on realloc, heap is not copied over ---- --- 