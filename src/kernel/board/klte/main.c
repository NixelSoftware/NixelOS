/* NixelOS klte (SM-G900F): MMU + caches + generic timer bring-up.
 * Screen is our only debug channel; faults are painted on it. */
#include "font.h"
typedef unsigned int u32;
typedef unsigned long long u64;
#define R(a) (*(volatile u32 *)(a))

#define MDP_BASE  0xFD900000u
#define FB_BASE   0x03200000u
#define FB_BYTES  0x01F00000u
#define W 1080
#define H 1920
#define CTL0      (MDP_BASE + 0x600u)
#define PT_BASE   0x01F00000u          /* 16 KB, 16 KB aligned */
#define BENCH_ADDR 0x01000000u
#define BENCH_BYTES 0x00400000u

static const u32 BG = 0x00101830, FG = 0x00FFFFFF, DIM = 0x00A0A8C0;
static const u32 OKC = 0x0040E060, BADC = 0x00FF5050;
static u32 freq = 19200000u;      /* generic timer, 19.2 MHz on MSM8974 */

#ifndef KLTE_STOP
#define KLTE_STOP 99
#endif
#ifndef KLTE_MMU
#define KLTE_MMU 1
#endif

/* ---- drawing ---------------------------------------------------------- */
static void put(int x, int y, u32 c)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    R(FB_BASE + ((u32)y * W + (u32)x) * 4) = c;
}
static void rect(int x, int y, int w, int h, u32 c)
{
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) put(x + i, y + j, c);
}
static void text(int x, int y, const char *s, int sc, u32 fg, u32 bg)
{
    for (; *s; s++, x += 8 * sc) {
        const uint8_t *g = font_8x8[(unsigned char)*s & 0x7f];
        for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++)
            rect(x + c * sc, y + r * sc, sc, sc, (g[r] & (0x80 >> c)) ? fg : bg);
    }
}
static void hex(int x, int y, u32 v, int sc, u32 fg, u32 bg)
{
    char b[9]; for (int i = 0; i < 8; i++) b[i] = "0123456789ABCDEF"[(v >> (28 - 4 * i)) & 15];
    b[8] = 0; text(x, y, b, sc, fg, bg);
}
static void dec(int x, int y, u32 v, int sc, u32 fg, u32 bg)
{
    char b[11]; int n = 0; char t[11];
    if (!v) t[n++] = '0';
    while (v) { t[n++] = '0' + v % 10; v /= 10; }
    for (int i = 0; i < n; i++) b[i] = t[n - 1 - i];
    b[n] = ' '; b[n + 1] = ' '; b[n + 2] = ' '; b[n + 3] = 0;
    text(x, y, b, sc, fg, bg);
}

/* ---- generic timer + paced MDP kick -------------------------------------
 * Command-mode panel: a frame takes ~16 ms to send. Kicking again mid-transfer
 * scrambles the panel's write pointer, so kick() never fires faster than 25 Hz. */
static u64 cntpct(void)
{
    u32 lo, hi;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
    return ((u64)hi << 32) | lo;
}
static u32 ticks32(void) { return (u32)cntpct(); }

static u32 last_kick;
static void kick(void)
{
    while ((u32)(ticks32() - last_kick) < freq / 25) ;
    __asm__ volatile("dsb");
    R(CTL0 + 0x18) = 0xFFFFFFFFu;
    R(CTL0 + 0x1C) = 1;
    last_kick = ticks32();
}

static void take_over_pipe(void)
{
    u32 p = MDP_BASE + 0x1E00;         /* RGB0: the pipe Aboot leaves active */
    R(p + 0x00) = (H << 16) | W;
    R(p + 0x04) = (H << 16) | W;
    R(p + 0x08) = 0;
    R(p + 0x0C) = (H << 16) | W;
    R(p + 0x10) = 0;
    R(p + 0x14) = FB_BASE;
    R(p + 0x24) = W * 4;
    R(p + 0x30) = 0x000036FF;          /* XRGB8888 */
    R(p + 0x34) = 0x03020001;
    R(p + 0x38) = 0;
}

/* Progress squares along the bottom: last lit square = last stage reached. */
static void park(void)
{
    for (;;) kick();
}
static void stage(int n)
{
    rect(60 + n * 56, 1780, 44, 44, n == 8 ? 0x0040E060 : 0x00FFC000);
    kick();
    if (n == KLTE_STOP) park();
}

/* ---- cache / MMU ------------------------------------------------------ */
static void dcache_flush_inv_all(void)
{
    u32 clidr, loc;
    __asm__ volatile("mrc p15,1,%0,c0,c0,1" : "=r"(clidr));
    loc = (clidr >> 24) & 7;
    for (u32 lvl = 0; lvl < loc; lvl++) {
        u32 ct = (clidr >> (lvl * 3)) & 7, ccsidr;
        if (ct < 2) continue;
        __asm__ volatile("mcr p15,2,%0,c0,c0,0" :: "r"(lvl << 1));
        __asm__ volatile("isb");
        __asm__ volatile("mrc p15,1,%0,c0,c0,0" : "=r"(ccsidr));
        u32 line = (ccsidr & 7) + 4;
        u32 ways = (ccsidr >> 3) & 0x3FF;
        u32 sets = (ccsidr >> 13) & 0x7FFF;
        u32 wshift = __builtin_clz(ways);
        for (u32 w = 0; w <= ways; w++)
            for (u32 s = 0; s <= sets; s++) {
                u32 v = (w << wshift) | (s << line) | (lvl << 1);
                __asm__ volatile("mcr p15,0,%0,c7,c14,2" :: "r"(v));
            }
    }
    __asm__ volatile("dsb\n isb");
}

#define SEC_AP_RW   (3u << 10)
#define SEC_NORMAL_WB (SEC_AP_RW | (1u << 12) | (1u << 3) | (1u << 2) | 2u) /* TEX=1 C=1 B=1 */
#define SEC_NORMAL_NC (SEC_AP_RW | (1u << 12) | 2u)                          /* TEX=1 C=0 B=0 */
#define SEC_STRONG    (SEC_AP_RW | 2u)                                       /* strongly ordered */
#define SEC_DEVICE    (SEC_AP_RW | (1u << 2) | 2u)                           /* shared device */

static void mmu_enable(void)
{
    volatile u32 *pt = (volatile u32 *)PT_BASE;
    for (u32 i = 0; i < 4096; i++) pt[i] = 0;                 /* unmapped = fault */
    for (u32 i = 0; i < 256; i++)  pt[i] = (i << 20) | SEC_NORMAL_WB;  /* 0..256MB RAM */
    for (u32 a = FB_BASE >> 20; a < (FB_BASE + 0x02000000u) >> 20; a++)
#if KLTE_MMU == 2
        pt[a] = (a << 20) | SEC_STRONG;                       /* framebuffer: strongly ordered */
#else
        pt[a] = (a << 20) | SEC_NORMAL_NC;                    /* framebuffer: no cache */
#endif
    for (u32 i = 0xF90; i < 4096; i++) pt[i] = (i << 20) | SEC_DEVICE; /* SoC regs */

    stage(4);
    dcache_flush_inv_all();
    stage(5);
    __asm__ volatile("mcr p15,0,%0,c8,c7,0" :: "r"(0));       /* TLBIALL */
    __asm__ volatile("mcr p15,0,%0,c7,c5,0" :: "r"(0));       /* ICIALLU */
    __asm__ volatile("mcr p15,0,%0,c7,c5,6" :: "r"(0));       /* BPIALL  */
    __asm__ volatile("mcr p15,0,%0,c2,c0,2" :: "r"(0));       /* TTBCR=0 */
    __asm__ volatile("mcr p15,0,%0,c2,c0,0" :: "r"(PT_BASE | 0x4A)); /* TTBR0, WB cacheable walk */
    __asm__ volatile("mcr p15,0,%0,c3,c0,0" :: "r"(0xFFFFFFFFu)); /* DACR: all manager */
    __asm__ volatile("dsb\n isb");
    u32 s;
    __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(s));
    s |= (1u << 0) | (1u << 2) | (1u << 12) | (1u << 11);     /* M, C, I, Z */
    s &= ~(1u << 13);
    __asm__ volatile("mcr p15,0,%0,c1,c0,0" :: "r"(s));
    __asm__ volatile("isb");
    stage(6);
}

static u32 bench(void)             /* returns timer ticks for a 4 MB fill */
{
    u32 t0 = ticks32();
    for (u32 i = 0; i < BENCH_BYTES / 4; i++) R(BENCH_ADDR + i * 4) = 0xA5A5A5A5u;
    __asm__ volatile("dsb");
    return ticks32() - t0;
}

/* ---- fault handler ---------------------------------------------------- */
void klte_fault(u32 type, u32 pc)
{
    static const char *names[] = { "?", "UNDEFINED", "SVC", "PREFETCH ABORT",
                                   "DATA ABORT", "IRQ", "FIQ" };
    u32 dfsr, dfar, ifsr, ifar;
    __asm__ volatile("mrc p15,0,%0,c5,c0,0" : "=r"(dfsr));
    __asm__ volatile("mrc p15,0,%0,c6,c0,0" : "=r"(dfar));
    __asm__ volatile("mrc p15,0,%0,c5,c0,1" : "=r"(ifsr));
    __asm__ volatile("mrc p15,0,%0,c6,c0,2" : "=r"(ifar));
    take_over_pipe();
    for (u32 i = 0; i < FB_BYTES / 4; i++) R(FB_BASE + i * 4) = 0x00600000;
    text(70, 100, "NIXELOS FAULT", 6, FG, 0x00600000);
    text(70, 200, names[type < 7 ? type : 0], 4, FG, 0x00600000);
    text(70, 300, "PC", 3, DIM, 0x00600000);   hex(300, 300, pc, 3, FG, 0x00600000);
    text(70, 340, "DFSR", 3, DIM, 0x00600000); hex(300, 340, dfsr, 3, FG, 0x00600000);
    text(70, 380, "DFAR", 3, DIM, 0x00600000); hex(300, 380, dfar, 3, FG, 0x00600000);
    text(70, 420, "IFSR", 3, DIM, 0x00600000); hex(300, 420, ifsr, 3, FG, 0x00600000);
    text(70, 460, "IFAR", 3, DIM, 0x00600000); hex(300, 460, ifar, 3, FG, 0x00600000);
    for (;;) kick();
}

/* ---- main ------------------------------------------------------------- */
void klte_main(void)
{
    u32 midr, pfr1, cntfrq, sctlr0, sctlr1;
    take_over_pipe();                                /* beacon: orange = code is running */
    for (u32 i = 0; i < FB_BYTES / 4; i++) R(FB_BASE + i * 4) = 0x00FF8000;
    kick();
    __asm__ volatile("mrc p15,0,%0,c0,c0,0" : "=r"(midr));
    __asm__ volatile("mrc p15,0,%0,c0,c1,1" : "=r"(pfr1));
    __asm__ volatile("mrc p15,0,%0,c14,c0,0" : "=r"(cntfrq));
    __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(sctlr0));
    int has_gt = ((pfr1 >> 16) & 0xF) == 1;
    freq = cntfrq ? cntfrq : 19200000u;

    take_over_pipe();
    for (u32 i = 0; i < FB_BYTES / 4; i++) R(FB_BASE + i * 4) = BG;
    text(70, 70, "NIXELOS KLTE", 6, FG, BG);
    text(70, 1700, "STAGES 1-8 (LAST LIT = LAST REACHED)", 2, DIM, BG);
    stage(1);
    stage(has_gt ? 2 : 3);

    u32 off_ticks = 0, on_ticks = 0, t_a = 0, t_b = 0;
    if (has_gt) {
        off_ticks = bench();                         /* caches off */
        stage(3);
        t_a = ticks32(); for (volatile u32 i = 0; i < 100000; i++); t_b = ticks32();
    }
#if KLTE_MMU
    mmu_enable();
#else
    stage(4); stage(5); stage(6);
#endif
    __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(sctlr1));
    stage(7);
    if (has_gt) on_ticks = bench();                  /* caches on  */

    text(70, 70, "NIXELOS KLTE", 6, FG, BG);
    text(70, 140, "MMU + TIMER BRING-UP", 3, DIM, BG);
    int y = 220;
    text(70, y, "MIDR", 3, DIM, BG);      hex(420, y, midr, 3, FG, BG);   y += 40;
    text(70, y, "ID_PFR1", 3, DIM, BG);   hex(420, y, pfr1, 3, FG, BG);   y += 40;
    text(70, y, "GEN TIMER", 3, DIM, BG);
    text(420, y, has_gt ? "PRESENT" : "ABSENT", 3, has_gt ? OKC : BADC, BG); y += 40;
    text(70, y, "CNTFRQ", 3, DIM, BG);    hex(420, y, cntfrq, 3, FG, BG); y += 40;
    text(70, y, "SCTLR PRE", 3, DIM, BG); hex(420, y, sctlr0, 3, FG, BG); y += 40;
    text(70, y, "SCTLR POST", 3, DIM, BG); hex(420, y, sctlr1, 3, FG, BG); y += 40;
    text(70, y, "MMU/CACHE", 3, DIM, BG);
    text(420, y, (sctlr1 & 5) == 5 ? "ON" : "OFF", 3, (sctlr1 & 5) == 5 ? OKC : BADC, BG); y += 60;
    text(70, y, "4MB FILL, TIMER TICKS", 3, DIM, BG); y += 40;
    text(70, y, "CACHE OFF", 3, DIM, BG);  dec(420, y, off_ticks, 3, FG, BG); y += 40;
    text(70, y, "CACHE ON", 3, DIM, BG);   dec(420, y, on_ticks, 3, FG, BG);  y += 40;
    text(70, y, "TICKS/100K LOOP", 3, DIM, BG); dec(520, y, t_b - t_a, 3, FG, BG); y += 60;
    text(70, y, "UPTIME S", 3, DIM, BG);
    int uy = y;
    stage(8);

    u32 start = has_gt ? ticks32() : 0, last = 0xFFFFFFFFu;
    for (;;) {
        if (has_gt) {
            u32 sec = (ticks32() - start) / freq;
            if (sec != last) { last = sec; dec(420, uy, sec, 3, OKC, BG); }
        }
        kick();
    }
}
