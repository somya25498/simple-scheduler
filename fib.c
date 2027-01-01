#include <stdio.h>
#include "dummy_main.h"

static unsigned long long fib(int n){
    return n < 2 ? (unsigned long long)n : fib(n - 1) + fib(n - 2);
}

int main(int argc, char **argv){
    (void)argc; (void)argv;
    printf("Fibonacci(40) = %llu\n", fib(40));
    return 0;
}
