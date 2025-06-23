#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>

void co_yield(void);
void co_restore(void *rsp);
void co_switch(void *rsp);

void co_new(void (*fn)(void));
void co_exit(void);

#define CO_STACK_SIZE (64 * 1024) /* 64 kb */
#define CO_CAP 10               /* simple for now */
typedef struct { void *base; void *rsp; } Context;
typedef struct Contexts Contexts;
struct Contexts {
    int32_t count;
    int32_t current;
    Context items[CO_CAP];
};
static const int32_t main_ctx = 0;
static Contexts global_ctx = {.count = 1, .current = main_ctx };

#define swap(T, x, y)                           \
    do {                                        \
        T *xx = &(x);                           \
        T *yy = &(y);                           \
        T temp = *xx;                           \
        *xx = *yy;                              \
        *yy = temp;                             \
    } while (0)


__attribute__((naked))
void co_exit(void)
{
    /* exit(69); */
    printf("exiting ...\n");
    free(global_ctx.items[global_ctx.current].base);
    global_ctx.items[global_ctx.current].base = NULL;
    global_ctx.items[global_ctx.current].rsp = NULL;
    swap(Context,
         global_ctx.items[global_ctx.current],
         global_ctx.items[global_ctx.count - 1]);
    --global_ctx.count;
    /* --global_ctx.current; */
    global_ctx.current %= global_ctx.count;
    co_restore(global_ctx.items[global_ctx.current].rsp);
}

__attribute__((naked))
void co_yield(void)
{
    __asm__(
        "pushq %rbx\n\t"
        "pushq %rbp\n\t"
        "pushq %r12\n\t"
        "pushq %r13\n\t"
        "pushq %r14\n\t"
        "pushq %r15\n\t"
        "movq %rsp, %rdi\n\t"
        "jmp co_switch\n\t"
        );
}

__attribute__((naked))
void co_restore(void *rsp)
{
    (void)rsp;
    __asm__(
        "movq %rdi, %rsp\n\t"
        "popq %r15\n\t"
        "popq %r14\n\t"
        "popq %r13\n\t"
        "popq %r12\n\t"
        "popq %rbp\n\t"
        "popq %rbx\n\t"
        "ret\n\t"
        /* this magic restores the pc/rip to it's value in the respective coroutine */
        );
}

void co_switch(void *rsp)
{
    global_ctx.items[global_ctx.current].rsp = rsp;
    global_ctx.current = (global_ctx.current + 1)%global_ctx.count;
    co_restore(global_ctx.items[global_ctx.current].rsp);
}

void co_new(void (*fn)(void))
{
#define push(rsp, v) (*(--rsp) = (uintptr_t)(v))
    void *base = malloc(CO_STACK_SIZE);
    /* aligned to 16-byte, since malloc returns a pointer aligned to 16-byte (usually)
     * and CO_STACK_SIZE is a multiple of 16
     */
    uintptr_t *ursp = (uintptr_t *)((uintptr_t)base + CO_STACK_SIZE);
    /* since exit can invoke a syscall, we need to align it to 16 byte,
     * push causes the stack to grow by 8-bytes (word size) messing up the
     * alignment, so we allocate additional zero-word, the order depends
     * on the endianess, my pc is little-endian, so the least significant byte
     * is stored at the lower memory address, so
     * low address | [exit][zero-word] | high address
     *               ^ stack-top
     * exit is store at the top, since the ret instruction pops return address (word) from
     * the stack.
     * swapping the following to instructions causes pc/rip to point to zero, a seg fault.
     * note that there are cases when pushing each once,
     * these are affected by epilogue and prologue.
     */
    push(ursp, 0);
    push(ursp, &co_exit);
    push(ursp, &co_exit);
    push(ursp, fn);

    push(ursp, 0);              /* rbx */
    push(ursp, 0);              /* rbp */
    push(ursp, 0);              /* r12 */
    push(ursp, 0);              /* r13 */
    push(ursp, 0);              /* r14 */
    push(ursp, 0);              /* r15 */
    global_ctx.items[global_ctx.count].base = base;
    global_ctx.items[global_ctx.count].rsp = ursp;
    ++global_ctx.count;
}

void counter(void)
{
    for (int32_t i = 0; i < 10; ++i) {
        printf("[%d] %d\n",global_ctx.current, i);
        co_yield();
    }
    printf("returning from counter ...\n");
    /* exit(96); */
}

int main(void)
{
    co_new(&counter);
    co_new(&counter);
    co_new(&counter);
    co_new(&counter);
    while(global_ctx.count > 1) {
     co_yield();
    }
    printf("voila! coroutines\n");
}
