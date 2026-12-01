#include "types.h"
#include "s5l_i2c.h"

#define I2C_BASE 0x3C600000u
#define IICCON   0x00u
#define IICSTAT  0x04u
#define IICDS    0x0Cu
#define IICSTATUS 0x20u

#define IICCON_ACKGEN     0x80u
#define IICCON_INTPENDING 0x10u

#define IICSTAT_MASTERTX_START 0xF0u
#define IICSTAT_MASTERRX_START 0xB0u
#define IICSTAT_MASTERTX_STOP  0xD0u
#define IICSTAT_MASTERRX_STOP  0x80u
#define IICSTAT_ACK            0x01u

#define OP_SEND   0x100u
#define OP_CHANGE 0x2000u

#define STATUS_CLEAR_ALL 0x3F00u

#define CLOCK_GATES_CL3 0x3C50004Cu
#define I2C0_GATE_BIT   4u

#define TRANSFER_GUARD 400
#define STATUS_GUARD   64
#define STATE_GUARD    32

static uint32_t settings;
static uint32_t stat_value;
static uint8_t slave_address;
static uint8_t write_mode;
static const uint8_t* register_bytes;
static int register_count;
static uint8_t* transfer_data;
static int transfer_length;
static int transfer_cursor;
static int phase;
static uint32_t pending;
static int failed;

static inline void i2c_store(uint32_t offset, uint32_t value) {
    *(volatile uint32_t*)(I2C_BASE + offset) = value;
}

static inline uint32_t i2c_load(uint32_t offset) {
    return *(volatile uint32_t*)(I2C_BASE + offset);
}

static void abort_transfer(void) {
    i2c_store(IICSTAT, write_mode ? IICSTAT_MASTERTX_STOP : IICSTAT_MASTERRX_STOP);
    failed = 1;
    phase = 8;
}

static void run_states(void) {
    int proceed = 1;

    for (int guard = 0; guard < STATE_GUARD && (pending == 0 || proceed); guard++) {
        proceed = 0;

        switch (phase) {
        case 0:
            if (register_count) {
                i2c_store(IICCON, settings);
                i2c_store(IICDS, slave_address & 0xFEu);
                pending = OP_SEND;
                stat_value = IICSTAT_MASTERTX_START;
                i2c_store(IICSTAT, stat_value);
                transfer_cursor = 0;
                phase = 1;
            } else {
                pending = 0;
                phase = 3;
                proceed = 1;
            }
            break;
        case 1:
            if ((i2c_load(IICSTAT) & IICSTAT_ACK) == 0) {
                if (transfer_cursor != register_count) {
                    pending = OP_SEND;
                    i2c_store(IICDS, register_bytes[transfer_cursor++]);
                    i2c_store(IICCON, settings | IICCON_INTPENDING);
                } else {
                    phase = 2;
                    proceed = 1;
                }
            } else {
                abort_transfer();
            }
            break;
        case 2:
            if (write_mode) {
                phase = 3;
                proceed = 1;
            } else {
                pending = OP_CHANGE;
                stat_value = IICSTAT_MASTERRX_START;
                i2c_store(IICSTAT, stat_value);
                i2c_store(IICCON, settings | IICCON_INTPENDING);
                phase = 3;
                proceed = 1;
            }
            break;
        case 3:
            i2c_store(IICCON, settings | IICCON_ACKGEN);
            pending = OP_SEND;
            if (write_mode) {
                i2c_store(IICDS, slave_address & 0xFEu);
                stat_value = IICSTAT_MASTERTX_START;
            } else {
                i2c_store(IICDS, slave_address | 1u);
                stat_value = IICSTAT_MASTERRX_START;
            }
            i2c_store(IICSTAT, stat_value);
            transfer_cursor = 0;
            phase = write_mode ? 4 : 5;
            break;
        case 4:
            if ((i2c_load(IICSTAT) & IICSTAT_ACK) == 0) {
                if (transfer_cursor != transfer_length) {
                    pending = OP_SEND;
                    i2c_store(IICDS, transfer_data[transfer_cursor++]);
                    i2c_store(IICCON, settings | IICCON_INTPENDING | IICCON_ACKGEN);
                } else {
                    phase = 7;
                    proceed = 1;
                }
            } else {
                abort_transfer();
            }
            break;
        case 5:
            if (transfer_cursor != 0 || (i2c_load(IICSTAT) & IICSTAT_ACK) == 0) {
                if (transfer_cursor != transfer_length) {
                    if (transfer_length - transfer_cursor == 1)
                        settings &= ~IICCON_ACKGEN;
                    pending = OP_SEND;
                    i2c_store(IICCON, settings | IICCON_INTPENDING);
                    phase = 6;
                } else {
                    phase = 7;
                }
            } else {
                abort_transfer();
            }
            break;
        case 6:
            transfer_data[transfer_cursor++] = (uint8_t)i2c_load(IICDS);
            phase = 5;
            proceed = 1;
            break;
        case 7:
            pending = OP_CHANGE;
            stat_value &= ~0x20u;
            if (write_mode)
                stat_value &= ~0xC0u;
            i2c_store(IICSTAT, stat_value);
            i2c_store(IICCON, settings | IICCON_INTPENDING);
            phase = 8;
            break;
        default:
            return;
        }

        if (failed)
            return;
    }
}

static int transfer(void) {
    phase = 0;
    pending = 0;
    failed = 0;

    i2c_store(IICCON, settings);
    settings |= IICCON_ACKGEN;
    i2c_store(IICSTATUS, STATUS_CLEAR_ALL);

    run_states();

    for (int guard = 0; guard < TRANSFER_GUARD && !failed; guard++) {
        uint32_t status;
        int spins = 0;

        do {
            status = i2c_load(IICSTATUS);
            i2c_store(IICSTATUS, status);
            pending &= ~status;
        } while (status != 0 && ++spins < STATUS_GUARD);

        if (phase == 8)
            break;
        run_states();
    }

    if (failed || phase != 8) {
        abort_transfer();
        return -1;
    }
    return 0;
}

void s5l_i2c_init(void) {
    *(volatile uint32_t*)CLOCK_GATES_CL3 &= ~(1u << I2C0_GATE_BIT);

    uint32_t current = i2c_load(IICCON);
    if (current == 0 || current == 0xFFFFFFFFu)
        current = 0x3F01u;
    settings = current & ~(IICCON_ACKGEN | IICCON_INTPENDING);
}

int s5l_i2c_write(uint8_t address, const uint8_t* data, int length) {
    if (!data || length <= 0)
        return -1;
    slave_address = address;
    write_mode = 1;
    register_bytes = 0;
    register_count = 0;
    transfer_data = (uint8_t*)data;
    transfer_length = length;
    return transfer();
}

int s5l_i2c_read(uint8_t address, uint8_t reg, uint8_t* out, int length) {
    if (!out || length <= 0)
        return -1;
    slave_address = address;
    write_mode = 0;
    register_bytes = &reg;
    register_count = 1;
    transfer_data = out;
    transfer_length = length;
    return transfer();
}
