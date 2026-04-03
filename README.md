# General Information
This repo includes implementations of different memory allocators in c. As of now,
this includes an implicit free list allocator and a bump allocator. In a nutshell,
an implicit free list allows for flexible memory management, while a bump allocator
allows for fast, linear allocations.

For learning purposes, hopefully it helps someone else.

# Implicit Free List Allocator
The memory the allocator points to is divided into blocks, each consisting of a HEADER (8B), PAYLOAD (?B), 
FOOTER (8B). The payload is the chunk of memory returned to the user, we return a pointer to the start of 
the payload to the user. 

There's some important concepts with this allocator to understand

## Block coalescing 
This occurs while we're freeing a current block, and adjacent blocks in the list are seen to be unallocated. 
To help reduce external fragmentation, what we do is merge the unused blocks together. 

## Metadata packing
All metadata, which includes block size and allocation status is piacked into 8B in the HEADER and FOOTER

**Allocation bit**: stored in MSB (of 64 bits), indicates if block is in use or not

**Block size**: stored within bits 0 to 62

## Traversal
Since the block size is packed into the HEADER and FOOTER, we can easily traverse between different blocks in
the free list. This allows us to easily check other blocks allocation status, e.g. during coalescing.

## Alignment
Headers are always aligned to an 8 byte address, which also ensures that our payload is aligned to a 
16 byte address.

*Helpful:* You can play around with the main function, using the toString() method helps visualising the list
           after each operation in main.


# Bump Allocator
This is essentially a linear allocator, it's meant for short and quick memory allocations 
(O(1)). It traverses a memory block through a current pointer, from the start of the memory to the
end. 

Importantly, current is always aligned to the requirements of a type passed in by a user.
The only way to move current back is resetting the allocator, effectively setting it to the start
pointer again. 

## Build & Run
```c
  make testB-500  # Compiles the program with BUFFER_SIZE=500 and runs the bump allocator
  make testF-500  # Compiles the program with BUFFER_SIZE=500 and runs the free list allocator
```

## Clean object files (to test with new buffer size)
```c
  make clean bump # Seperate command to clean bumpAllocator.o
  make clean test # Seperate command to clean freeListAllocator.o
``` 
