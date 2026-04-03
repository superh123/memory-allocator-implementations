#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdbool.h>

#ifndef BUFFER_SIZE
#define BUFFER_SIZE 500
#endif

// We're going to store the allocation bit in the highest bit of our 8 byte headers and footers
#define FLAG_BIT (1ULL << 63)

#define HEADER_SIZE 8
#define FOOTER_SIZE 8

// We'll initally pad the memory given from the system to 8 bytes,
// so we can ensure our payload is 16 byte aligned from the start
#define INITIAL_PADDING 8

// Alignment to 16 bytes is required for payload
#define ALIGN_UP(value, alignment) ((value + (alignment - 1)) & ~(alignment - 1))

// Helper macros to get blocks size and see if a block is allocated
#define GET_BLOCK_SIZE(addr) ((*(uint64_t *)addr) & ~(FLAG_BIT))
#define IS_ALLOCATED(addr) ((*(uint64_t *)addr) & (FLAG_BIT))

// Turn a flag on or off in HEADER or FOOTER
#define TURN_OFF_FLAG(addr) ((*(uint64_t *)addr) = ((*(uint64_t *)addr) & ~(FLAG_BIT)))
#define TURN_ON_FLAG(addr) ((*(uint64_t *)addr) = ((*(uint64_t *)addr) | (FLAG_BIT)))

// Set HEADER and FOOTER metadata as required, with allocation flag ON/OFF
#define SET_METADATA_ACTIVE(addr, size) ((*(uint64_t *)addr) = (size) | (FLAG_BIT))
#define SET_METADATA_INACTIVE(addr, size) ((*(uint64_t *)addr) = (size) & ~(FLAG_BIT))

typedef struct free_list_alloc
{
    void *start;
    void *end;
    size_t size;
} FL;

/**DEFINITIONS */

// Obtain a large fixed size memory chunk from the OS
void *obtain_mem(unsigned int bytes);
// Initialize the free list with given bytes
void initialize_free_list(FL *free_list_alloc, size_t bytes);
// Allocate a block of memory to give to the user
void *list_alloc(FL *free_list_alloc, size_t bytes);
// Free a block of memory to the user, coalescing nearby blocks if needed
void free_block(FL *free_list_alloc, void *payload_pter);
// Coalesce blocks of free memory
void coalesce(void *left_block_header_addr, void *right_block_header_addr);
// Return memory allocated back to system
void delete_memory(FL *free_list_alloc);
// Helpful visual aid to visualise blocks of memory in free list
void toString(FL *free_list_alloc);

/**IMPLEMENTATIONS */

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

void initialize_free_list(FL *free_list_alloc, size_t bytes)
{
    // Obtain inital memory for allocator from sys call
    uint64_t initial_memory_size = ALIGN_UP(bytes, 16);

    // Set members of struct
    free_list_alloc->start = obtain_mem(initial_memory_size) + INITIAL_PADDING;
    free_list_alloc->end = (void *)((uintptr_t)free_list_alloc->start + (initial_memory_size - INITIAL_PADDING));
    free_list_alloc->size = initial_memory_size - INITIAL_PADDING;

    // Headers and footers hold allocation bits (highest bit), along with size of block
    uint64_t block_header_value = free_list_alloc->size;

    *(uint64_t *)free_list_alloc->start = block_header_value; // Get 64 bit pointer, and deference to store block_header_value in memory
}

void *list_alloc(FL *free_list_alloc, size_t bytes)
{
    /**
     * INITIALIZE PHASE
     * Initalizing all pters and block_sizes needed for searching phase
     */

    // Header pter used to traverse
    uintptr_t header_addr = (uintptr_t)free_list_alloc->start;

    uint64_t block_size = GET_BLOCK_SIZE(header_addr);

    /**
     * SEARCHING PHASE
     * Search via first-fit methodology to find a suitable block
     */
    while (bytes > (block_size - HEADER_SIZE - FOOTER_SIZE) || IS_ALLOCATED(header_addr))

    {
        // If the header_addr is >= to the end address, games done, no suitable allocations found
        header_addr += block_size;

        if (header_addr >= (uintptr_t)free_list_alloc->end)
        {
            printf("\nNo suitable allocation block found, returning NULL pter \n"
                   "HEADER ADDR PTR %p == END ADDR %p \n",
                   (void *)header_addr, (void *)free_list_alloc->end);

            return NULL;
        }

        block_size = GET_BLOCK_SIZE(header_addr);
    }

    /**
     * SPLIT DETERMINATION PHASE
     * Check if a split is warranted for our block that is found
     * We split if there is extra memory we don't need
     *
     * Important: SIBLING_LEFT_BLOCK will hold the memory our user requested
     *            SIBLING_RIGHT_BLOCK will hold the leftover memory not needed for now
     *
     * Quick Illustration:
     * /-----------SIBLING_LEFT_BLOCK-----------\ /---------SIBLING_RIGHT_BLOCK-------------\
     * HEADER <=> SIBLING_LEFT_PAYLOAD <=> FOOTER HEADER <=> SIBLING_RIGHT_PAYLOAD <=> FOOTER
     * \---------                    ORIGINAL BLOCK                     -------------------/
     */
    bool split = false;

    uintptr_t original_block_ptr = header_addr;
    uintptr_t original_block_size = GET_BLOCK_SIZE(original_block_ptr);

    // Ensure our left block size is 16 byte aligned, this will actually ensure our right payload is as well
    uint64_t left_sibling_block_size = ALIGN_UP((HEADER_SIZE + bytes + FOOTER_SIZE), 16);

    uint64_t right_sibling_block_size = original_block_size - (left_sibling_block_size);

    uintptr_t right_payload_ptr = original_block_ptr + left_sibling_block_size + HEADER_SIZE;

    // Validity check, if this is true we'll split (we only accept at least a 32 byte size for a split block)
    if (right_sibling_block_size >= (HEADER_SIZE + 16 + FOOTER_SIZE) &&
        right_payload_ptr % 16 == 0)
    {
        split = true;
    }

    /**
     * SPLIT/ALLOCATION PHASE
     * We want to now return the specified memory back to our user
     * Before this, if we determined we should split memory, we'll
     * do that and return the SIBLING_LEFT_BLOCK of memory.
     */

    uintptr_t curr_pter = original_block_ptr;
    uintptr_t startAlloc = original_block_ptr + HEADER_SIZE; // <-- This is the start of the memory we return to our user

    if (split)
    {
        /**
         * We will split the memory, creating two sibling payloads, one new Header and Footer
         */

        // Set the SIBLING_LEFT_BLOCK Headers address to hold sibling_left_payload_size and flag bit (ON)
        SET_METADATA_ACTIVE(curr_pter, left_sibling_block_size);

        curr_pter = curr_pter + (left_sibling_block_size - FOOTER_SIZE); // Advance current pter to start of footer for SIBLING_LEFT_BLOCK

        // Set the curr_pter's address (footer start) to hold the buffer between LEFT & RIGHT blocks and flag bit
        SET_METADATA_ACTIVE(curr_pter, left_sibling_block_size);

        curr_pter = curr_pter + FOOTER_SIZE;

        // Now we are at the start of SIBLING_RIGHT_BLOCK (Header)
        SET_METADATA_INACTIVE(curr_pter, right_sibling_block_size);

        curr_pter = curr_pter + (right_sibling_block_size - FOOTER_SIZE); // Advance current pter to start of footer for SIBLING_RIGHT_BLOCK

        SET_METADATA_INACTIVE(curr_pter, right_sibling_block_size);
    }
    else
    {
        // We aren't splitting the block, so just mark it as allocated
        TURN_ON_FLAG(header_addr);
    }

    // Return aligned address to user
    return (void *)startAlloc;
}

void free_block(FL *free_list_alloc, void *payload_pter)
{
    /**OVERVIEW OF FREEING
     * When freeing, we really only do a few things.
     * Check if the current block is free, and
     * if its left and right neighbour blocks are free
     *
     * Then we just coalesce blocks (if needed) and deallocate
     * the bit in the intended header and footer
     *
     * Situation in practical worst case (still O(1), coalesce all three blocks into one):
     * LEFT BLOCK - USER BLOCK - RIGHT BLOCK
     */
    bool not_right_combined = false; // Boolean value to indicate right block is not merged
    bool not_left_combined = false;

    // User block header pointer
    uintptr_t curr_block_header_addr = (uintptr_t)payload_pter - HEADER_SIZE;
    uint64_t curr_block_size = GET_BLOCK_SIZE(curr_block_header_addr);

    /** CHECKING RIGHT BLOCK COALESCING NEEDED */
    uintptr_t right_block_header_addr = curr_block_header_addr + curr_block_size;

    // If curr_block isn't the last block in the free list,
    // check its right block is unallocated and then coalesce
    if (curr_block_header_addr + curr_block_size < (uintptr_t)free_list_alloc->end &&
        !IS_ALLOCATED(right_block_header_addr))
    {
        coalesce((void *)curr_block_header_addr, (void *)right_block_header_addr);
    }
    else
    {
        not_right_combined = true;
    }

    /** CHECKING LEFT BLOCK COALESCING NEEDED */
    uintptr_t left_block_footer_addr = curr_block_header_addr - HEADER_SIZE;
    uint64_t left_block_size = GET_BLOCK_SIZE(left_block_footer_addr);
    uintptr_t left_block_header_addr = curr_block_header_addr - left_block_size;

    // If curr_block isn't the first block in the free list,
    // check its left block is unallocated and then coalesce
    if (curr_block_header_addr - HEADER_SIZE > (uintptr_t)free_list_alloc->start &&
        !IS_ALLOCATED(left_block_footer_addr))
    {
        coalesce((void *)left_block_header_addr, (void *)curr_block_header_addr);
    }
    else
    {
        not_left_combined = true;
    }

    /** Final case: NO COALESCING OCCURRED*/
    if (not_left_combined && not_right_combined)
    {
        // Turn off allocation
        TURN_OFF_FLAG(curr_block_header_addr);
        uintptr_t curr_block_footer_addr = curr_block_header_addr + (curr_block_size - HEADER_SIZE);
        TURN_OFF_FLAG(curr_block_footer_addr);
    }
}

void coalesce(void *left_block_header_addr, void *right_block_header_addr)
{
    /**
     * Merge the two specified blocks, return ptr to new blocks header
     * Place new block size in merged blocks footer and header
     */

    uint64_t left_block_size = GET_BLOCK_SIZE(left_block_header_addr);
    uint64_t right_block_size = GET_BLOCK_SIZE(right_block_header_addr);

    // Traverse to block two's footer
    uintptr_t right_block_footer_addr = ((uintptr_t)right_block_header_addr + right_block_size) - FOOTER_SIZE;

    uint64_t combined_block_size = left_block_size + right_block_size;

    SET_METADATA_INACTIVE(left_block_header_addr, combined_block_size);  // Setting header of new combined block
    SET_METADATA_INACTIVE(right_block_footer_addr, combined_block_size); // Setting footer of new combined block
}

void delete_memory(FL *free_list_alloc)
{
    if (free_list_alloc == NULL || free_list_alloc->start == NULL)
    {
        printf("Freeing invalid allocator");
        return;
    }

    /**
     * Function call: int munmap(void *addr, size_t len);
     * MAN PAGE: https://man7.org/linux/man-pages/man3/munmap.3p.html
     */
    int deletion = munmap(free_list_alloc->start - HEADER_SIZE, free_list_alloc->size + HEADER_SIZE);

    if (deletion == -1)
    {
        perror("Deletion of allocation failed");
    }

    free_list_alloc->start = NULL;
    free_list_alloc->end = NULL;
    free_list_alloc->size = 0;

    printf("\n\nMemory has been freed. No longer safely usable");
}

void toString(FL *free_list_alloc)
{
    printf("\n\nLIST (SIZE %zu):", free_list_alloc->size);
    printf("\n==============================================\n");

    uintptr_t curr_ptr = (uintptr_t)free_list_alloc->start;

    int block_num = 0;

    while (curr_ptr < (uintptr_t)free_list_alloc->end)
    {
        block_num++;

        void *header = (void *)curr_ptr;
        uint64_t block_size = GET_BLOCK_SIZE(header);
        bool is_set = *(uint64_t *)header & (FLAG_BIT);

        printf("\n\t\tBLOCK NUM %d\n", block_num);                // Print block number
        printf("%saddr: %p [8B ", is_set ? "" : "FREE ", header); // Print header + extra info
        printf("%luB", (block_size - HEADER_SIZE - FOOTER_SIZE)); // Print payload size

        curr_ptr += block_size - FOOTER_SIZE; // Go to footer address

        printf(" 8B] ");
        printf("<FOOTER addr: %p\n", (void *)curr_ptr); // Print footer address
        printf("%s",
               (curr_ptr + 8 < (uintptr_t)free_list_alloc->end)
                   ? "\t\t|||||||||||"
                   : ""); // Print header + extra info

        curr_ptr += FOOTER_SIZE; // Move to next block;
    }
}

int main()
{
    /**Simple test program which can be messed around with */
    FL free_list_alloc;

    initialize_free_list(&free_list_alloc, BUFFER_SIZE);

    toString(&free_list_alloc);

    /* Allocate and deallocate here */

    delete_memory(&free_list_alloc);
}
