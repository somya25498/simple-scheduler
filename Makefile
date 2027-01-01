CFLAGS = -Wall -Wextra -Wpedantic -g

all: shell fib helloworld

shell: shell.c scheduler.c scheduler.h
	gcc $(CFLAGS) shell.c scheduler.c -o shell

fib: fib.c dummy_main.h
	gcc $(CFLAGS) fib.c -o fib

helloworld: helloworld.c dummy_main.h
	gcc $(CFLAGS) helloworld.c -o helloworld

clean:
	rm -f shell fib helloworld
