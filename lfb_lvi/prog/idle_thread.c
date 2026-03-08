#include <stdint.h>
#include <stdio.h>

int main(void)
{
    volatile uint64_t acc = 0;

    for (uint64_t i = 0; i < 200000ULL; ++i) {
        acc += (i ^ (acc << 1));
        __asm__ volatile("" : "+r"(acc) :: "memory");
    }

    printf("[idle_thread] done acc=%llu\n", (unsigned long long)acc);
    return 0;
}