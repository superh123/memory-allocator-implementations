CFLAGS = -Wall -Wextra -Werror

bumpAllocator: bumpAllocator.o
	cc bumpAllocator.o -o bumpAllocator 

bumpAllocator.o: bumpAllocator.c
	cc $(CFLAGS) -DBUFFER_SIZE=$(BUFFER_SIZE) -c bumpAllocator.c -o bumpAllocator.o 

freeListAllocator: freeListAllocator.o
	cc freeListAllocator.o -o freeListAllocator 

freeListAllocator.o: freeListAllocator.c
	cc $(CFLAGS) -DBUFFER_SIZE=$(BUFFER_SIZE) -c freeListAllocator.c -o freeListAllocator.o 


testB-%:
	@echo " ===Testing with buffer size $*B==="
	$(MAKE) bumpAllocator BUFFER_SIZE=$*
	./bumpAllocator

testF-%:
	@echo " ===Testing F with buffer size$*B==="
	$(MAKE) freeListAllocator BUFFER_SIZE=$*
	./freeListAllocator


clean bump:
	rm -f bumpAllocator.o

clean list:
	rm -f freeListAllocator.o