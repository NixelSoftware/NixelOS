#include "types.h"
#include "virtio_rng.h"
#include "arch/arch.h"
#include "serial.h"

#define MMIO_BASE   0x0A000000u
#define MMIO_STRIDE 0x200u
#define MMIO_SLOTS  32u

#define REG_MAGIC        0x000u
#define REG_VERSION      0x004u
#define REG_DEVICE_ID    0x008u
#define REG_DEV_FEAT     0x010u
#define REG_DEV_FEAT_SEL 0x014u
#define REG_DRV_FEAT     0x020u
#define REG_DRV_FEAT_SEL 0x024u
#define REG_QUEUE_SEL    0x030u
#define REG_QUEUE_MAX    0x034u
#define REG_QUEUE_NUM    0x038u
#define REG_QUEUE_READY  0x044u
#define REG_QUEUE_NOTIFY 0x050u
#define REG_STATUS       0x070u
#define REG_DESC_LOW     0x080u
#define REG_DESC_HIGH    0x084u
#define REG_AVAIL_LOW    0x090u
#define REG_AVAIL_HIGH   0x094u
#define REG_USED_LOW     0x0A0u
#define REG_USED_HIGH    0x0A4u

#define STATUS_ACK          1u
#define STATUS_DRIVER       2u
#define STATUS_DRIVER_OK    4u
#define STATUS_FEATURES_OK  8u

#define DESC_F_WRITE 2u
#define RNG_DEVICE_ID 4u
#define VRING_NUM 8u
#define RNG_BUFFER_SIZE 256u

struct vring_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed));

struct vring_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[VRING_NUM];
    uint16_t used_event;
} __attribute__((aligned(2)));

struct vring_used {
    uint16_t flags;
    uint16_t idx;
    struct { uint32_t id, len; } ring[VRING_NUM];
    uint16_t avail_event;
} __attribute__((aligned(4)));

static uint32_t mmio_base;
static uint16_t last_used;
static int ready;
static uint8_t rng_buffer[RNG_BUFFER_SIZE] __attribute__((aligned(16)));

static struct vring_desc desc[VRING_NUM] __attribute__((aligned(16)));
static struct vring_avail avail __attribute__((aligned(4096)));
static struct vring_used used __attribute__((aligned(4096)));

static inline void wr(uint32_t reg, uint32_t value) {
    *(volatile uint32_t*)(mmio_base + reg) = value;
}

static inline uint32_t rd(uint32_t reg) {
    return *(volatile uint32_t*)(mmio_base + reg);
}

static inline void dmb(void) { __asm__ volatile ("dmb" : : : "memory"); }

static int find_device(void) {
    for (uint32_t i = 0; i < MMIO_SLOTS; i++) {
        uint32_t base = MMIO_BASE + i * MMIO_STRIDE;
        if (*(volatile uint32_t*)(base + REG_MAGIC) != 0x74726976u)
            continue;
        if (*(volatile uint32_t*)(base + REG_VERSION) != 2u)
            continue;
        if (*(volatile uint32_t*)(base + REG_DEVICE_ID) != RNG_DEVICE_ID)
            continue;
        mmio_base = base;
        return 1;
    }
    return 0;
}

int virtio_rng_init(void) {
    ready = 0;
    if (!find_device()) return 0;

    wr(REG_STATUS, 0);
    wr(REG_STATUS, STATUS_ACK);
    wr(REG_STATUS, STATUS_ACK | STATUS_DRIVER);

    wr(REG_DEV_FEAT_SEL, 1);
    (void)rd(REG_DEV_FEAT);
    wr(REG_DRV_FEAT_SEL, 1);
    wr(REG_DRV_FEAT, 1u);
    wr(REG_STATUS, STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK);

    wr(REG_QUEUE_SEL, 0);
    if (rd(REG_QUEUE_MAX) < VRING_NUM) return 0;
    wr(REG_QUEUE_NUM, VRING_NUM);
    wr(REG_DESC_LOW, (uint32_t)desc);
    wr(REG_DESC_HIGH, 0);
    wr(REG_AVAIL_LOW, (uint32_t)&avail);
    wr(REG_AVAIL_HIGH, 0);
    wr(REG_USED_LOW, (uint32_t)&used);
    wr(REG_USED_HIGH, 0);
    wr(REG_QUEUE_READY, 1);
    wr(REG_STATUS, STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK | STATUS_DRIVER_OK);

    for (uint32_t i = 0; i < VRING_NUM; i++) {
        desc[i].addr = 0;
        desc[i].len = 0;
        desc[i].flags = 0;
        desc[i].next = 0;
    }
    avail.idx = 0;
    used.idx = 0;
    last_used = 0;
    dmb();
    ready = 1;
    return 1;
}

int virtio_rng_read(void* buffer, uint32_t length) {
    if (!ready || !buffer || !length || length > RNG_BUFFER_SIZE) return -1;
    uint32_t irq = arch_irq_save();
    desc[0].addr = (uint32_t)rng_buffer;
    desc[0].len = length;
    desc[0].flags = DESC_F_WRITE;
    desc[0].next = 0;
    uint16_t slot = avail.idx % VRING_NUM;
    avail.ring[slot] = 0;
    dmb();
    avail.idx++;
    dmb();
    wr(REG_QUEUE_NOTIFY, 0);
    uint32_t spins = 0;
    while (used.idx == last_used && spins++ < 20000000u)
        dmb();
    if (used.idx == last_used) {
        arch_irq_restore(irq);
        return -1;
    }
    dmb();
    uint32_t used_len = used.ring[last_used % VRING_NUM].len;
    last_used++;
    arch_irq_restore(irq);
    if (used_len > length) used_len = length;
    uint8_t* out = buffer;
    for (uint32_t i = 0; i < used_len; i++) out[i] = rng_buffer[i];
    return (int)used_len;
}

static uint32_t fallback_state;

static uint32_t fallback_next(void) {
    uint32_t x = fallback_state;
    if (!x) x = (uint32_t)arch_timer_ticks() ^ (uint32_t)&x;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    fallback_state = x;
    return x;
}

int kernel_entropy(void* context, uint8_t* out, unsigned length) {
    (void)context;
    if (!out) return -1;
    unsigned done = 0;
    while (done < length) {
        uint32_t chunk = length - done;
        if (chunk > RNG_BUFFER_SIZE) chunk = RNG_BUFFER_SIZE;
        int got = virtio_rng_read(out + done, chunk);
        if (got <= 0) {
            for (unsigned i = done; i < length; i++) out[i] = (uint8_t)fallback_next();
            return 0;
        }
        done += (unsigned)got;
    }
    return 0;
}
