/*
gcc -Wall -Wextra -Wpedantic -o coro coro.c && ./coro
*/
#include <assert.h>
#include <stdalign.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>

#include <unistd.h>

#ifdef __SANITIZE_ADDRESS__
#    define HAS_ASAN 1
#endif

#if defined(__has_feature)
#    if __has_feature(address_sanitizer)
#        define HAS_ASAN 1
#    endif
#endif

#if HAS_ASAN
extern void __sanitizer_start_switch_fiber(void **fake_stack_save,
                                           const void *bottom,
                                           size_t size);
extern void __sanitizer_finish_switch_fiber(void *fake_stack_save,
                                            const void **bottom_old,
                                            size_t *size_old);
#endif

#define co_assert(expr)                                                 \
    do {                                                                \
        if (!(expr)) {                                                  \
            fprintf(stderr, "Assertion \"%s\" failed!\n", #expr);       \
            exit(1);                                                    \
        }                                                               \
    } while(0)

#define CO_STACK_SIZE (16 * 1024)
#define CO_CAP 10

typedef struct {
    int32_t id;
    size_t stack_size;
    jmp_buf env;
    void *base;
#if HAS_ASAN
    void *fake_stack;
#endif
} Context;

typedef struct Contexts Contexts;
struct Contexts {
    int32_t count;
    int32_t current;
#if HAS_ASAN
    int32_t prev;
#endif
    Context items[CO_CAP];
};

static int32_t const main_ctx = 0;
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

#define align_fwd(n, a)          _align_fwd_mask(n, (a) - 1)
#define _align_fwd_mask(n, mask) (((n) + (mask)) & ~(mask))

#define align_bwd(n,a)           _align_bwd_mask(n, (a) - 1)
#define _align_bwd_mask(n, mask) ((n) & ~(mask))

#define setsp(ptr) __asm__ volatile ("mov %0, %%rsp\n\t"::"r" (ptr):"memory")

#if HAS_ASAN
#    define co_init_fake_stack(ctx) ctx->fake_stack = NULL
#else
#    define co_init_fake_stack(ctx)
#endif

#if HAS_ASAN
#    define asan_finish                                                 \
    do {                                                                \
        if (global_ctx.prev != main_ctx) {                              \
            void *fake_stack_save = global_ctx.items[global_ctx.prev].fake_stack; \
            __sanitizer_finish_switch_fiber(fake_stack_save, NULL, NULL); \
        }                                                               \
    } while (0)
#else
#    define asan_finish
#endif

/* decls */
void co_exit(void);
void co_yield(void);

#define co_new_prepare_stack(_stack_size)                               \
    (global_ctx.items[global_ctx.count].id = global_ctx.count,          \
     global_ctx.items[global_ctx.count].base = malloc(_stack_size),     \
     global_ctx.items[global_ctx.count].stack_size = _stack_size,       \
     ((char *)global_ctx.items[global_ctx.count].base) + _stack_size)

#define co_new(fn)                                              \
    ({                                                          \
        void *top = co_new_prepare_stack(CO_STACK_SIZE);        \
        Context *ctx = &global_ctx.items[global_ctx.count];     \
        ++global_ctx.count;                                     \
        if (setjmp(ctx->env)) {                                 \
            setsp(top);                                         \
            asan_finish;                                        \
            fn;                                                 \
            co_exit();                                          \
        }                                                       \
        ctx->id;                                                \
    })


#define co_new_1(fn)                                            \
    do {                                                        \
        void *top = co_new_prepare_stack(CO_STACK_SIZE);        \
        Context *ctx = &global_ctx.items[global_ctx.count];     \
        ++global_ctx.count;                                     \
        if (setjmp(ctx->env)) {                                 \
            setsp(top);                                         \
            asan_finish;                                        \
            fn;                                                 \
            co_exit();                                          \
        }                                                       \
    } while (0)

#define co_new_0(fn)                                            \
    do {                                                        \
        void *base = malloc(CO_STACK_SIZE);                     \
        assert(base);                                           \
        ctx->id = global_ctx.count;                             \
        ctx->stack_size = CO_STACK_SIZE;                        \
        ctx->base = base;                                       \
        co_init_fake_stack(ctx);                                \
        void *top = (char*)ctx->base + CO_STACK_SIZE;           \
        ++global_ctx.count;                                     \
        if (setjmp(ctx->env)) {                                 \
            setsp(top);                                         \
            asan_finish;                                        \
            fn;                                                 \
            co_exit();                                          \
        }                                                       \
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
    if (ret == 0) {
#if HAS_ASAN
        global_ctx.prev    = global_ctx.current;
        if (global_ctx.current != main_ctx) {
            void **fake_stack_save = &global_ctx.items[global_ctx.current].fake_stack;
            const void *bottom     = global_ctx.items[global_ctx.current].base;
            size_t size            = global_ctx.items[global_ctx.current].stack_size;

            __sanitizer_start_switch_fiber(fake_stack_save, bottom, size);
        }
#endif
        global_ctx.current = (global_ctx.current + 1) % global_ctx.count;
        longjmp(global_ctx.items[global_ctx.current].env, LONGJMP_SWITCH);
    } else if (ret == LONGJMP_SWITCH) {
#if HAS_ASAN
        if (global_ctx.prev != main_ctx) {
            void *fake_stack_save = global_ctx.items[global_ctx.prev].fake_stack;
            __sanitizer_finish_switch_fiber(fake_stack_save, NULL, NULL);
        }
#endif
    }
    else if (ret == LONGJMP_FREE_LAST) {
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
    int sign = step > 0 ? 1 : -1;
    for (int i = start; i * sign < end; i+= step) {
        printf("[%d] %d\n", global_ctx.items[global_ctx.current].id, i);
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
    int32_t c1 = co_new(counter(1, 10, 1));
    co_new(counter(9, 0, -1));

    int i = 0;
    co_new(
        for (; i < 10; ++i) {
            printf("loop: i = %d\n", i);
            co_yield();
        });

    while(global_ctx.count > 1) co_yield();

    return 0;
}
