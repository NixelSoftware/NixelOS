#include "tpm.h"
#ifdef NIXEL_DEV_BUILD
#include "delay.h"
#include "../mm.h"

#define TIS_BASE   0xFED40000u
#define TIS_ACCESS 0x00u
#define TIS_STS    0x18u
#define TIS_FIFO   0x24u

#define ACCESS_VALID   0x80u
#define ACCESS_ACTIVE  0x20u
#define ACCESS_REQUEST 0x02u
#define STS_VALID      0x80u
#define STS_READY      0x40u
#define STS_GO         0x20u
#define STS_AVAIL      0x10u
#define STS_EXPECT     0x08u

static volatile uint8_t* regs;

static uint8_t rd8(uint32_t off) { return regs[off]; }
static void wr8(uint32_t off, uint8_t v) { regs[off] = v; }
static uint32_t sts(void) { return *(volatile uint32_t*)(regs + TIS_STS); }
static void wr_sts(uint8_t v) { wr8(TIS_STS, v); }

static int wait_sts(uint32_t mask, uint32_t want) {
    for (int i = 0; i < 200000; i++) {          /* ~2 s */
        if ((sts() & mask) == want) return 1;
        driver_delay_us(10);
    }
    return 0;
}

/* TPM2_Clear(authHandle = TPM_RH_LOCKOUT, empty password session). */
static const uint8_t clear_cmd[] = {
    0x80, 0x02,                   /* TPM_ST_SESSIONS */
    0x00, 0x00, 0x00, 0x1B,       /* commandSize = 27 */
    0x00, 0x00, 0x01, 0x26,       /* TPM_CC_Clear */
    0x40, 0x00, 0x00, 0x0A,       /* TPM_RH_LOCKOUT */
    0x00, 0x00, 0x00, 0x09,       /* authorizationSize */
    0x40, 0x00, 0x00, 0x09,       /* TPM_RS_PW */
    0x00, 0x00,                   /* nonce (empty) */
    0x00,                         /* session attributes */
    0x00, 0x00,                   /* hmac / password (empty) */
};

int tpm_dev_clear(void) {
    if (!paging_map_mmio_page(TIS_BASE)) return -1;
    regs = (volatile uint8_t*)TIS_BASE;
    uint8_t access = rd8(TIS_ACCESS);
    if (access == 0xFF || !(access & ACCESS_VALID)) return -2;   /* no TPM present */

    wr8(TIS_ACCESS, ACCESS_REQUEST);
    for (int i = 0; i < 100000 && !(rd8(TIS_ACCESS) & ACCESS_ACTIVE); i++) driver_delay_us(10);
    if (!(rd8(TIS_ACCESS) & ACCESS_ACTIVE)) return -3;

    int rc = -4;
    wr_sts(STS_READY);
    if (!wait_sts(STS_READY, STS_READY)) goto out;

    rc = -5;
    for (unsigned i = 0; i < sizeof(clear_cmd); i++) {
        for (int t = 0; ((sts() >> 8) & 0xFFFFu) == 0; t++) {     /* burst count */
            if (t > 100000) goto out;
            driver_delay_us(10);
        }
        wr8(TIS_FIFO, clear_cmd[i]);
    }
    if (!wait_sts(STS_VALID | STS_EXPECT, STS_VALID)) goto out;

    rc = -6;
    wr_sts(STS_GO);
    if (!wait_sts(STS_AVAIL, STS_AVAIL)) goto out;

    uint8_t resp[10];
    for (unsigned i = 0; i < sizeof(resp); i++) resp[i] = rd8(TIS_FIFO);
    uint32_t code = ((uint32_t)resp[6] << 24) | ((uint32_t)resp[7] << 16) |
                    ((uint32_t)resp[8] << 8) | resp[9];
    rc = code == 0 ? 0 : -7;                     /* TPM_RC_SUCCESS */
out:
    wr_sts(STS_READY);                           /* abort / finish the command */
    wr8(TIS_ACCESS, ACCESS_ACTIVE);              /* relinquish locality */
    return rc;
}
#endif
