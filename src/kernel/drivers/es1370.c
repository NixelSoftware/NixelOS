#include "es1370.h"
#include "virt_pci.h"

/* The HAL serializes every entry point with audio_mutex. DAC2 loops over one
 * ring; the mixer's frequent polling follows the card's position, so no
 * interrupt handler is needed. Played samples are overwritten with silence,
 * and the DAC is stopped once everything queued has been played. */

#define REG_CONTROL     0x00u
#define REG_STATUS      0x04u
#define REG_MEMPAGE     0x0Cu
#define REG_CODEC       0x10u
#define REG_SERIAL      0x20u
#define REG_DAC2_COUNT  0x28u
#define REG_DAC2_FRAME  0x38u /* page 0x0C */
#define REG_DAC2_SIZE   0x3Cu /* page 0x0C: size-1, position in high half */

#define CTRL_CDC_EN     (1u << 1)
#define CTRL_DAC2_EN    (1u << 5)
#define CTRL_PCLKDIV(d) ((uint32_t)(d) << 16)
#define STATUS_CSTAT    (1u << 10)

#define SCTRL_P2_STEREO_16 ((1u << 2) | (1u << 3))
#define SCTRL_P2_END_INC   (2u << 19)

#define PAGE_DAC        0x0Cu
#define DAC2_CLOCK      1411200u

/* One interleaved stereo frame is one 32-bit word: about 185 ms at 44.1 kHz. */
#define RING_FRAMES     8192u
/* Never fill completely: position == write position must mean "empty". */
#define RING_LIMIT      (RING_FRAMES - 64u)

static uint32_t io_base;
static uint32_t ring[RING_FRAMES] __attribute__((aligned(4096)));
static uint32_t write_pos, play_pos, queued, divider, volume = 100;
static uint8_t opened, running;

static void reg_write32(uint32_t reg, uint32_t value) {
    *(volatile uint32_t*)(io_base + reg) = value;
}
static uint32_t reg_read32(uint32_t reg) {
    return *(volatile uint32_t*)(io_base + reg);
}
static void dma_barrier(void) {
    __asm__ volatile ("dsb" : : : "memory");
}

static void codec_write(uint8_t reg, uint8_t value) {
    for (uint32_t i = 0; i < 100000u && (reg_read32(REG_STATUS) & STATUS_CSTAT); i++) { }
    *(volatile uint16_t*)(io_base + REG_CODEC) = (uint16_t)((reg << 8) | value);
}

static void stop(void) {
    reg_write32(REG_CONTROL, CTRL_CDC_EN | CTRL_PCLKDIV(divider));
    dma_barrier();
    for (uint32_t i = 0; i < RING_FRAMES; i++) ring[i] = 0;
    write_pos = play_pos = queued = 0;
    running = 0;
}

/* Called with samples already in the ring, from position zero. */
static void start(void) {
    dma_barrier();
    reg_write32(REG_SERIAL, SCTRL_P2_STEREO_16 | SCTRL_P2_END_INC);
    reg_write32(REG_DAC2_COUNT, RING_FRAMES - 1u);
    reg_write32(REG_MEMPAGE, PAGE_DAC);
    reg_write32(REG_DAC2_FRAME, (uint32_t)ring);
    reg_write32(REG_DAC2_SIZE, RING_FRAMES - 1u); /* also rewinds */
    reg_write32(REG_CONTROL, CTRL_CDC_EN | CTRL_DAC2_EN | CTRL_PCLKDIV(divider));
    running = 1;
}

static void update(void) {
    if (!running) return;
    reg_write32(REG_MEMPAGE, PAGE_DAC);
    uint32_t position = (reg_read32(REG_DAC2_SIZE) >> 16) % RING_FRAMES;
    uint32_t played = (position + RING_FRAMES - play_pos) % RING_FRAMES;
    if (played >= queued) {
        stop();
        return;
    }
    queued -= played;
    while (play_pos != position) {
        ring[play_pos] = 0;
        play_pos = (play_pos + 1u) % RING_FRAMES;
    }
}

static int32_t es1370_init(uint32_t rate) {
    if (!io_base || opened || !rate) return -1;
    /* Accept only rates the DAC2 divider produces exactly (44100, 22050,
     * 11025, ...); the mixer resamples everything else. */
    if (DAC2_CLOCK % rate) return -1;
    uint32_t ratio = DAC2_CLOCK / rate;
    if (ratio < 2u || ratio - 2u > 0x1FFFu) return -1;
    divider = ratio - 2u;
    stop();
    opened = 1;
    return 0;
}

static int32_t scale(int16_t sample) {
    return (int32_t)sample * (int32_t)volume / 100;
}

static int32_t es1370_write(const void* data, uint32_t length) {
    if (!opened || !data || !length || length > AUDIO_BUFFER_CHUNK_SIZE || (length & 3u)) return -1;
    update();
    uint32_t frames = length / 4u;
    if (frames > RING_LIMIT - queued) frames = RING_LIMIT - queued;
    const int16_t* source = data;
    for (uint32_t i = 0; i < frames; i++) {
        uint32_t left = (uint16_t)scale(source[i * 2u]);
        uint32_t right = (uint16_t)scale(source[i * 2u + 1u]);
        ring[write_pos] = left | (right << 16);
        write_pos = (write_pos + 1u) % RING_FRAMES;
    }
    queued += frames;
    dma_barrier();
    if (!running && queued) start();
    return (int32_t)(frames * 4u);
}

static int32_t es1370_pending_frames(void) {
    if (!opened) return -1;
    update();
    return (int32_t)queued;
}

static int32_t es1370_status(void) {
    if (!opened) return -1;
    update();
    return queued ? 1 : 0;
}

/* Playback starts on the first write, so queued audio drains by itself. */
static int32_t es1370_drain(void) {
    return opened ? 0 : -1;
}

static void es1370_service(void) {
    if (opened) update();
}

static void es1370_shutdown(void) {
    if (!opened) return;
    stop();
    opened = 0;
}

/* Applied in software to samples queued from now on. */
static void es1370_set_volume(uint32_t value) {
    volume = value > 100u ? 100u : value;
}

int32_t es1370_probe(void) {
    io_base = virt_pci_enable_io(0x1274u, 0x5000u, 0x1000u);
    if (!io_base) return -1;
    divider = DAC2_CLOCK / 44100u - 2u;
    reg_write32(REG_SERIAL, 0);
    stop();
    /* AK4531 mixer: leave reset, then route the DAC to the output at 0 dB. */
    codec_write(0x16, 0x03);
    codec_write(0x00, 0x00); /* master left */
    codec_write(0x01, 0x00); /* master right */
    codec_write(0x02, 0x06); /* voice (DAC) left */
    codec_write(0x03, 0x06); /* voice (DAC) right */
    return 0;
}

const audio_driver_ops_t es1370_ops = {
    .name           = "Ensoniq ES1370",
    .init           = es1370_init,
    .write          = es1370_write,
    .status         = es1370_status,
    .drain          = es1370_drain,
    .pending_frames = es1370_pending_frames,
    .service        = es1370_service,
    .shutdown       = es1370_shutdown,
    .set_volume     = es1370_set_volume
};
