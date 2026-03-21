CFLAGS = -Wall -Wextra -Werror

bumpAllocator: bumpAllocator.o
	cc bumpAllocator.o -o bumpAllocator 

bumpAllocator.o: bumpAllocator.c
	cc $(CFLAGS) -DBUFFER_SIZE=$(BUFFER_SIZE) -c bumpAllocator.c -o bumpAllocator.o 

test-%:
	@echo " ===Testing with buffer size $*B==="
	$(MAKE) bumpAllocator BUFFER_SIZE=$*
	./bumpAllocator

clean:
	rm -f bumpAllocator.o