#include <assert.h>
#include <stdalign.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

#include <unistd.h>

#define co_assert(expr)                                                 \
    do {                                                                \
        if (!(expr)) {                                                  \
            fprintf(stderr, "Assertion \"%s\" failed!\n", #expr);       \
            exit(1);                                                    \
        }                                                               \
    } while(0)

#define CO_STACK_SIZE (64 * 1024)
#define CO_CAP 10

typedef struct {
    int32_t id;
    jmp_buf env;
    void *base;
} Context;

typedef struct Contexts Contexts;
struct Contexts {
    int32_t count;
    int32_t current;
    Context items[CO_CAP];
};

static const int32_t main_ctx = 0;
static Contexts global_ctx = {.count = 1, .current = main_ctx };

typedef enum {
    LONGJMP_SWITCH = 1,
    LONGJMP_FREE_LAST = 2,
} longjmp_action;

void swap_ctx(Context *x, Context *y)
{
    Context tmp = *x;
    *x = *y;
    *y = tmp;
}

#define setsp(ptr) __asm__ volatile ("mov %0, %%rsp\n"::"r" (ptr):"memory")

#define co_new(fn)                                                      \
    do {                                                                \
        void *base = malloc(CO_STACK_SIZE);                             \
        co_assert(base);                                                \
        Context *ctx = &global_ctx.items[global_ctx.count];             \
        ctx->id = global_ctx.count;                                     \
        ctx->base = base;                                               \
        void *top = (char*)ctx->base + CO_STACK_SIZE;                   \
        if (setjmp(ctx->env)) {                                         \
            setsp(top);                                                 \
            fn;                                                         \
            co_exit();                                                  \
        }                                                               \
        ++global_ctx.count;                                             \
    } while (0)


void co_exit(void)
{
    assert(global_ctx.current != 0);
    assert(global_ctx.items[global_ctx.current].base != NULL);
    swap_ctx(&global_ctx.items[global_ctx.current],
             &global_ctx.items[global_ctx.count - 1]);

    --global_ctx.count;
    --global_ctx.current;
    longjmp(global_ctx.items[global_ctx.current].env, LONGJMP_FREE_LAST);
}

void co_yield(void)
{
    int ret = setjmp(global_ctx.items[global_ctx.current].env);
    if (!ret) {
        global_ctx.current = (global_ctx.current + 1) % global_ctx.count;
        longjmp(global_ctx.items[global_ctx.current].env, LONGJMP_SWITCH);

    } else if (ret == LONGJMP_FREE_LAST) {
        /* co_exit() swapped the exiting context to position 'count - 1'
         * and decremented count
         */
        Context *to_free = &global_ctx.items[global_ctx.count];
        assert(global_ctx.count != 0 );
        assert(to_free->base != NULL) ;
        free(to_free->base);
        to_free->base = NULL;
    }
}

void counter(int start, int end, int step)
{
    for (int i = start; i < end; i+= step) {
        printf("[%d] %d\n", global_ctx.current, i);
        co_yield();
    }
}

void ping(void)
{
    for (int i = 0; i < 100; ++i) {
        printf("[%d] ping\n", global_ctx.items[global_ctx.current].id);
        co_yield();
    }
}

void pong(void)
{
    for (int i = 0; i < 100; ++i) {
        printf("[%d] pong\n", global_ctx.items[global_ctx.current].id);
        co_yield();
    }
}

int main(void)
{
    co_new(counter(1, 10, 1));
    co_new(ping());
    co_new(pong());

    while(global_ctx.count > 1) co_yield();

    return 0;
}
