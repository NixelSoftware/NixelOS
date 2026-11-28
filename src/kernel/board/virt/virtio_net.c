#include "types.h"
#include "virtio_net.h"
#include "arch/arch.h"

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
#define REG_CONFIG       0x100u

#define STATUS_ACK          1u
#define STATUS_DRIVER       2u
#define STATUS_DRIVER_OK    4u
#define STATUS_FEATURES_OK  8u

#define DESC_F_WRITE 2u
#define NET_DEVICE_ID 1u
#define VRING_NUM 16u
#define RX_BUFFER_SIZE 2048u
#define NET_HEADER_SIZE 12u
#define TX_BUFFER_SIZE 2048u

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
static uint64_t mac_address;
static int ready;

static uint8_t rx_buffers[VRING_NUM][RX_BUFFER_SIZE] __attribute__((aligned(16)));
static uint8_t tx_buffer[TX_BUFFER_SIZE] __attribute__((aligned(16)));

static struct vring_desc rx_desc[VRING_NUM] __attribute__((aligned(16)));
static struct vring_desc tx_desc[VRING_NUM] __attribute__((aligned(16)));
static struct vring_avail rx_avail __attribute__((aligned(4096)));
static struct vring_avail tx_avail __attribute__((aligned(4096)));
static struct vring_used rx_used __attribute__((aligned(4096)));
static struct vring_used tx_used __attribute__((aligned(4096)));
static uint16_t rx_last_used, tx_last_used;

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
        if (*(volatile uint32_t*)(base + REG_DEVICE_ID) != NET_DEVICE_ID)
            continue;
        mmio_base = base;
        return 1;
    }
    return 0;
}

static int setup_queue(uint32_t index, struct vring_desc* desc,
                       struct vring_avail* avail, struct vring_used* used) {
    wr(REG_QUEUE_SEL, index);
    uint32_t max = rd(REG_QUEUE_MAX);
    if (max < VRING_NUM) return 0;
    wr(REG_QUEUE_NUM, VRING_NUM);
    wr(REG_DESC_LOW, (uint32_t)desc);
    wr(REG_DESC_HIGH, 0);
    wr(REG_AVAIL_LOW, (uint32_t)avail);
    wr(REG_AVAIL_HIGH, 0);
    wr(REG_USED_LOW, (uint32_t)used);
    wr(REG_USED_HIGH, 0);
    wr(REG_QUEUE_READY, 1);
    return 1;
}

int virtio_net_init(void) {
    ready = 0;
    if (!find_device()) return 0;

    wr(REG_STATUS, 0);
    wr(REG_STATUS, STATUS_ACK);
    wr(REG_STATUS, STATUS_ACK | STATUS_DRIVER);

    wr(REG_DEV_FEAT_SEL, 0);
    uint32_t low = rd(REG_DEV_FEAT);
    wr(REG_DEV_FEAT_SEL, 1);
    uint32_t high = rd(REG_DEV_FEAT);
    uint32_t driver_low = (low & (1u << 5)) ? (1u << 5) : 0;
    uint32_t driver_high = (high & 1u) ? 1u : 0;
    wr(REG_DRV_FEAT_SEL, 0);
    wr(REG_DRV_FEAT, driver_low);
    wr(REG_DRV_FEAT_SEL, 1);
    wr(REG_DRV_FEAT, driver_high);
    wr(REG_STATUS, STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK);
    if (!(rd(REG_STATUS) & STATUS_FEATURES_OK)) return 0;

    if (!setup_queue(0, rx_desc, &rx_avail, &rx_used)) return 0;
    if (!setup_queue(1, tx_desc, &tx_avail, &tx_used)) return 0;

    wr(REG_STATUS, STATUS_ACK | STATUS_DRIVER | STATUS_FEATURES_OK | STATUS_DRIVER_OK);

    if (driver_low & (1u << 5)) {
        mac_address = 0;
        for (uint32_t i = 0; i < 6u; i++)
            mac_address = (mac_address << 8) | ((volatile uint8_t*)(mmio_base + REG_CONFIG))[i];
    } else {
        mac_address = 0x525400123456ull;
    }

    for (uint32_t i = 0; i < VRING_NUM; i++) {
        rx_desc[i].addr = (uint32_t)rx_buffers[i];
        rx_desc[i].len = RX_BUFFER_SIZE;
        rx_desc[i].flags = DESC_F_WRITE;
        rx_desc[i].next = 0;
        rx_avail.ring[i] = (uint16_t)i;
    }
    tx_avail.idx = 0;
    rx_avail.idx = VRING_NUM;
    rx_last_used = tx_last_used = 0;
    dmb();
    wr(REG_QUEUE_NOTIFY, 0);
    ready = 1;
    return 1;
}

uint64_t virtio_net_mac(void) {
    return mac_address;
}

int virtio_net_receive(uint8_t* out, uint32_t capacity) {
    if (!ready || !out || !capacity) return 0;
    if (rx_used.idx == rx_last_used) return 0;
    dmb();
    uint32_t id = rx_used.ring[rx_last_used % VRING_NUM].id;
    uint32_t length = rx_used.ring[rx_last_used % VRING_NUM].len;
    rx_last_used++;
    if (id >= VRING_NUM) return 0;
    uint32_t frame_length = length > NET_HEADER_SIZE ? length - NET_HEADER_SIZE : 0;
    if (frame_length > capacity) frame_length = capacity;
    for (uint32_t i = 0; i < frame_length; i++)
        out[i] = rx_buffers[id][NET_HEADER_SIZE + i];
    rx_avail.ring[rx_avail.idx % VRING_NUM] = (uint16_t)id;
    dmb();
    rx_avail.idx++;
    dmb();
    wr(REG_QUEUE_NOTIFY, 0);
    return (int)frame_length;
}

int virtio_net_send(const uint8_t* data, uint32_t length) {
    if (!ready || !data || !length || length + NET_HEADER_SIZE > TX_BUFFER_SIZE)
        return 0;
    uint32_t irq = arch_irq_save();
    for (uint32_t i = 0; i < NET_HEADER_SIZE; i++) tx_buffer[i] = 0;
    uint8_t* destination = tx_buffer + NET_HEADER_SIZE;
    for (uint32_t i = 0; i < length; i++) destination[i] = data[i];
    tx_desc[0].addr = (uint32_t)tx_buffer;
    tx_desc[0].len = NET_HEADER_SIZE + length;
    tx_desc[0].flags = 0;
    tx_desc[0].next = 0;
    tx_avail.ring[tx_avail.idx % VRING_NUM] = 0;
    dmb();
    tx_avail.idx++;
    dmb();
    wr(REG_QUEUE_NOTIFY, 1);
    uint32_t spins = 0;
    while (tx_used.idx == tx_last_used && spins++ < 20000000u)
        dmb();
    if (tx_used.idx == tx_last_used) {
        arch_irq_restore(irq);
        return 0;
    }
    tx_last_used++;
    arch_irq_restore(irq);
    return 1;
}
