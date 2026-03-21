#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <stddef.h>
#include <unistd.h>

#ifndef BUFFER_SIZE
#define BUFFER_SIZE 60
#endif

typedef struct bump_alloc
{
	void *start; // Ptr to start of allocation
	void *end;	 // Ptr to end of allocation

	// Current resembles the start of the rest of the unused memory in our allocator
	void *current;

	size_t used; // How much memory has been used (current address - start address);
	size_t size;
} bump_alloc_t;

// Obtain memory from the system during intialization
void *obtain(unsigned int bytes);
// Initialize the bump_alloc
void initialize_balloc(bump_alloc_t *bump_alloc, unsigned int bytes);
// Allocate a chunk of memory, returns void pter to start of allocation
void *balloc(bump_alloc_t *bump_alloc, size_t allocation, size_t alignment);
// Sets bump_alloc pointer back to start of allocation
void reset_balloc();
// Careful: returns memory allocation back to kernel
void free_balloc();

void *obtain_mem(unsigned int bytes)
{
	/*
	   Function call: void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset);
	   MAN PAGE: https://man7.org/linux/man-pages/man2/mmap.2.html
	*/
	void *mem = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);

	if (mem == MAP_FAILED)
	{
		perror("Error occurred trying to obtain memory");
		return NULL;
	}

	return mem;
}

void initialize_balloc(bump_alloc_t *bump_alloc, unsigned int bytes)
{

	/** Align memory given to multiple of 16 bytes */
	int mem = (bytes + 15) & ~(15);

	void *start = obtain_mem(mem);

	if (start == NULL)
	{
		perror("Failed to initialize allocator");
		return;
	}

	bump_alloc->size = mem;

	bump_alloc->start = start;
	bump_alloc->current = bump_alloc->start;

	bump_alloc->end = (void *)((uintptr_t)bump_alloc->start + mem);
}

void *balloc(bump_alloc_t *bump_alloc, size_t allocation, size_t alignment)
{
	uintptr_t currAddr = (uintptr_t)bump_alloc->current;
	uintptr_t endAddr = (uintptr_t)bump_alloc->end;

	// Align address to a multiple of alignment given
	currAddr = (currAddr + (alignment - 1)) & ~(alignment - 1);

	// Check if request size fits in remaining allocation
	if (endAddr - currAddr < allocation)
	{
		printf("\n\nERROR > Attempted allocation (%zuB) cannot fit in remaining memory.\n"
			   "\tALLOCATOR SIZE: %zuB\n"
			   "\tMEMORY USED: %zuB \n"
			   "\tReturning NULL pter, proceed carefully.\n",
			   allocation, bump_alloc->size, bump_alloc->used);

		return NULL;
	}

	// This is what we'll be returning to the user, the start of their current allocation
	void *startAlloc = (void *)currAddr;

	// This will be the address from which the next allocation call will start from
	currAddr = currAddr + allocation;

	bump_alloc->used = currAddr - (uintptr_t)bump_alloc->start;

	bump_alloc->current = (void *)currAddr;

	printf(" \n\nAllocation stats.\n"
		   "\tALLOCATION START ADDRESS: %p\n"
		   "\tALLOCATION END ADDRESS: %p\n"
		   "\tNEXT ALLOCATION POTENTIAL START: %p\n",
		   startAlloc, (void *)(currAddr - 1), bump_alloc->current);

	return startAlloc;
}

void reset_balloc(bump_alloc_t *bump_alloc)
{
	bump_alloc->current = bump_alloc->start;
	bump_alloc->used = 0;
	printf("\n\nAll memory pointers has been reset: %zuB used ", bump_alloc->used);
}

void free_balloc(bump_alloc_t *bump_alloc)
{
	if (bump_alloc == NULL || bump_alloc->start == NULL)
	{
		printf("Freeing invalid allocator");
		return;
	}

	/**
	 * Function call: int munmap(void *addr, size_t len);
	 * MAN PAGE: https://man7.org/linux/man-pages/man3/munmap.3p.html
	 */
	int deletion = munmap(bump_alloc->start, bump_alloc->size);

	if (deletion == -1)
	{
		perror("Deletion of allocation failed");
	}

	bump_alloc->current = NULL;
	bump_alloc->start = NULL;
	bump_alloc->end = NULL;
	bump_alloc->size = 0;
	bump_alloc->used = 0;

	printf("\n\n Memory has been freed. No longer safely usable");
}

// Example program
int main()
{
	// Example use (Assuming you used 60 bytes for BUFFER_SIZE)
	bump_alloc_t bump_alloc;

	initialize_balloc(&bump_alloc, BUFFER_SIZE);			// Initializes 64 bytes for use (alignment 16 bytes)
	(int *)balloc(&bump_alloc, sizeof(int), _Alignof(int)); // Allocate 4 bytes in memory

	typedef struct DummyData
	{
		double val1;
		__int128_t val2;
	} DD;

	// Make sure address is aligned to multiple of 16 bytes, and then allocate 32 bytes (padding included)
	(DD *)balloc(&bump_alloc,
				 sizeof(DD),
				 _Alignof(DD));

	// Allocate a char, alignment is always satisfied for this type
	(char *)balloc(&bump_alloc, sizeof(char), _Alignof(char));

	// Allocate an integer, address is first aligned to multiple of 4
	(int *)balloc(&bump_alloc, sizeof(int), _Alignof(int));

	// ERROR! Allocation now exceeds initalized 60B, reset allocator, or free it
	(DD *)balloc(&bump_alloc,
				 sizeof(DD),
				 _Alignof(DD));

	reset_balloc(&bump_alloc); // Reset current pter of allocator to start

	(int *)balloc(&bump_alloc, sizeof(int), _Alignof(int)); // Allocate 4 bytes in memory again from current (now start)

	free_balloc(&bump_alloc); // Return memory to OS
}
