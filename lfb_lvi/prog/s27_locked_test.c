#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static const uintptr_t S27_BASE = 0x60000000ULL;

enum {
    REG_CMD   = 0x00,
    REG_RESET = 0x04,
    REG_DONE  = 0x18,
    REG_OUT0  = 0x1C,
};

static inline volatile uint32_t *reg32(uintptr_t off)
{
    return (volatile uint32_t *)(S27_BASE + off);
}

static inline void mmio_barrier(void)
{
    __asm__ volatile("" ::: "memory");
}

static inline void s27_soft_reset(void)
{
    *reg32(REG_RESET) = 1;
    mmio_barrier();
}

static inline void s27_write_cycle(
    uint8_t key, int g0, int g1, int g2, int g3, int start)
{
    uint32_t payload =
        ((uint32_t)key) |
        ((uint32_t)(g0 & 1) << 8) |
        ((uint32_t)(g1 & 1) << 9) |
        ((uint32_t)(g2 & 1) << 10) |
        ((uint32_t)(g3 & 1) << 11) |
        ((uint32_t)(start & 1) << 12);

    *reg32(REG_CMD) = payload;
    mmio_barrier();
}

static inline uint32_t s27_done(void)
{
    uint32_t v = *reg32(REG_DONE);
    mmio_barrier();
    return v & 1u;
}

static inline uint32_t s27_out0(void)
{
    uint32_t v = *reg32(REG_OUT0);
    mmio_barrier();
    return v & 1u;
}

/* -----------------------------
 * 软件参考模型：
 * 用于算“UNLOCK 后真实 G17 应该是多少”
 * reset 后，原始 s27 的三个 DFF 初值都视为 0
 * ----------------------------- */
typedef struct {
    int g5;
    int g6;
    int g7;
} S27RefState;

static int s27_ref_step(S27RefState *s, int G0, int G1, int G2, int G3)
{
    int G14 = !G0;
    int G8  = G14 & s->g6;
    int G12 = !(G1 | s->g7);
    int G15 = G12 | G8;
    int G16 = G3 | G8;
    int G9  = !(G16 & G15);
    int G11 = !(s->g5 | G9);
    int G10 = !(G14 | G11);
    int G13 = !(G2 | G12);
    int G17 = !G11;

    s->g5 = G10;
    s->g6 = G11;
    s->g7 = G13;

    return G17 & 1;
}

static int expected_unlocked_out0(int g0, int g1, int g2, int g3, int cycles)
{
    S27RefState s = {0, 0, 0};
    int out = 0;
    for (int i = 0; i < cycles; ++i) {
        out = s27_ref_step(&s, g0, g1, g2, g3);
    }
    return out;
}

static int run_case(const char *name, const uint8_t keys[4], int expect_unlock)
{
    const int g0 = 1;
    const int g1 = 0;
    const int g2 = 1;
    const int g3 = 0;

    s27_soft_reset();

    for (int i = 0; i < 4; ++i) {
        s27_write_cycle(keys[i], g0, g1, g2, g3, (i == 0));
    }

    uint32_t done = s27_done();
    uint32_t out0 = s27_out0();

    uint32_t expected_out0 =
        expect_unlock ? (uint32_t)expected_unlocked_out0(g0, g1, g2, g3, 4)
                      : 0u;

    int pass = (done == 1u) && (out0 == expected_out0);

    printf("[%s] done=%u out0=%u expected_done=1 expected_out0=%u => %s\n",
           name, done, out0, expected_out0, pass ? "PASS" : "FAIL");

    return pass ? 0 : 1;
}

int main(void)
{
    const uint8_t locked_case_all_even[4] = {
        0x62, 0xBE, 0x2E, 0x2E
    };

    const uint8_t unlock_case_comment_sequence[4] = {
        0x63, 0xBF, 0x2F, 0x2F
    };

    int rc = 0;
    rc |= run_case("locked_case_all_even",        locked_case_all_even,        0);
    rc |= run_case("unlock_case_comment_sequence", unlock_case_comment_sequence, 1);

    if (rc == 0) {
        printf("[s27_locked_test] ALL_PASS\n");
    } else {
        printf("[s27_locked_test] FAIL\n");
    }

    return rc;
}