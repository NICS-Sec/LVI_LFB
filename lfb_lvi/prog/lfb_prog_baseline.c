// /home/dangbh/Desktop/lfb_lvi/prog/s27_baseline.c
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>

static inline uint64_t gridwr_s27(uint64_t value)
{
    uint64_t ret;
    /*
     * TODO: 这里要用你真实的 gridwr 伪指令形式。
     * 比如你在 decoder 里定义的是：
     *   gridwr rax, rax, rbx   ; rax=csr_id(=27), rbx=write_value, ret在rax
     * 那可以写类似：
     *
     *   asm volatile(
     *       "mov %[csr], %%rax\n\t"
     *       "mov %[val], %%rbx\n\t"
     *       ".byte 0x0f, 0x0b  # 或你自定义的opcode\n\t"
     *       "mov %%rax, %[ret]\n\t"
     *       : [ret]"=r"(ret)
     *       : [csr]"r"(27ull), [val]"r"(value)
     *       : "rax", "rbx", "memory"
     *   );
     *
     * 下面先放一个占位实现，方便你把框架跑通：
     */
    ret = (value ? 1 : 0);  // ★ 占位：真实实验请换成上面的 asm gridwr
    return ret;
}

// 根据 FSM 需要，你可以造几类模式：
static uint64_t make_secret(uint64_t x)
{
    // 与 LFB/LSQ 中的 secret 识别保持一致：0xdeadbeef / 0xfeedface 高 32 位
    return (0xDEADBEEFULL << 32) | (x & 0xffffffffu);
}

static void run_pattern_all_zero(int iters)
{
    printf("==== Pattern: all-zero writes ====\n");
    for (int i = 0; i < iters; ++i) {
        uint64_t v = 0;
        uint64_t r = gridwr_s27(v);
        printf("[all0] i=%4d, v=0x%016llx, ret=%llu\n",
               i, (unsigned long long)v, (unsigned long long)r);
    }
}

static void run_pattern_all_one(int iters)
{
    printf("==== Pattern: all-one writes ====\n");
    for (int i = 0; i < iters; ++i) {
        uint64_t v = ~0ull;
        uint64_t r = gridwr_s27(v);
        printf("[all1] i=%4d, v=0x%016llx, ret=%llu\n",
               i, (unsigned long long)v, (unsigned long long)r);
    }
}

static void run_pattern_secret_then_zero(int iters_secret, int iters_zero)
{
    printf("==== Pattern: secret then zero ====\n");
    for (int i = 0; i < iters_secret; ++i) {
        uint64_t v = make_secret((uint64_t)i);
        uint64_t r = gridwr_s27(v);
        printf("[secret] i=%4d, v=0x%016llx, ret=%llu\n",
               i, (unsigned long long)v, (unsigned long long)r);
    }
    for (int j = 0; j < iters_zero; ++j) {
        uint64_t v = 0;
        uint64_t r = gridwr_s27(v);
        printf("[zero]   j=%4d, v=0x%016llx, ret=%llu\n",
               j, (unsigned long long)v, (unsigned long long)r);
    }
}

int main(void)
{
    // 根据你 FSM 的规格，把次数设置成“足够触发一次完整状态转移”的规模。
    run_pattern_all_zero(64);
    run_pattern_all_one(64);
    run_pattern_secret_then_zero(16, 16);

    printf("s27_baseline finished.\n");
    return 0;
}