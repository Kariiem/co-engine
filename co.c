#include <setjmp.h>
#include <stdio.h>


#define co_init()       jmp_buf *co__active_env
#define co_set_env(env) co__active_env = &(env)

co_init();


#define go(fcall)                                       \
    do {                                                \
        static jmp_buf local_env = {0};                 \
        co__active_env = &local_env;                    \
        if (setjmp(*co__active_env) == 0) fcall;        \
        else ;                                          \
    } while (0)

#define yield() \
    do {        \
        if (setjmp(*co__active_env))
        longjmp(*co__active_env, 1)
    }

void counter(void)
{
    for (int i = 0; i < 10; ++i) {
        printf("%d\n", i);
        /* context switch */
        yield();
    }
}

int main()
{
    while (1) {
        go(counter());
        go(counter());
    }
    return 0;
}
