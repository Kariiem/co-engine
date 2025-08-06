/*
gcc -Wall -Wextra -Wpedantic -o lazy lazy.c && ./lazy
*/
#include <assert.h>
#include <setjmp.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>


typedef jmp_buf thunk_t;

#define Lazy(rType)                                                     \
    struct { thunk_t thunk; thunk_t force_ctx; bool done; rType val;}


#define Force(l)                                \
    do {                                        \
        assert((l)->done == false);             \
        if (!setjmp((l)->force_ctx)) {          \
            longjmp((l)->thunk, 1);             \
        }                                       \
    } while (0)

#define Thunk(l, comp)                          \
    do {                                        \
        if (setjmp((l)->thunk)) {               \
            (l)->val = (comp);                  \
            (l)->done = true;                   \
            longjmp((l)->force_ctx, 1);         \
        }                                       \
    } while (0)

int64_t fact(int32_t n)
{
    if (n == 0) return 1;
    return n * fact(n - 1);
}

double sqrt(double n)
{
    double guess = n/2;
    for (int i = 0; i < 10; ++i) {
        guess = (guess + n/guess)/2;
    }
    return guess;
}



int main(void)
{
    printf("sizeof(jmp_buf) = %zu\n", sizeof(jmp_buf));
    printf("sizeof(Lazy(type)) = %zu\n", sizeof(Lazy(bool)));
    {
        Lazy(int64_t) comp = {0};
        Thunk(&comp, fact(5));
        if (comp.done) printf("Before forcing: fact(5) = %ld\n", comp.val);
        {
            Force(&comp);
        }
        if (comp.done) printf("After forcing: fact(5) = %ld\n", comp.val);
    }
    {
        Lazy(double) comp = {0};
        Thunk(&comp, sqrt(10));
        if (comp.done) printf("Before forcing: sqrt(10) = %f\n", comp.val);
        {
            Force(&comp);
        }
        if (comp.done) printf("After forcing: sqrt(10) = %f\n", comp.val);
    }


    return 0;
}
