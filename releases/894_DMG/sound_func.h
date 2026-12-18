#pragma once
#include "fifocom.h"

extern struct gb_s gb; 
extern uint8_t shadowAPU[];

extern volatile int debug_switch;

// Handles Game Boy APU register writes triggered by Peanut-GB.
inline __attribute__((always_inline))
void audio_write(uint16_t addr, const uint8_t val) {
    addr &= 0xFF;
	while (!push_in_fifo(gb.counter.cpu_time, (addr << 8) | val)) {tight_loop_contents();}
	shadowAPU[addr] = val;
}

// Handles Game Boy APU register reads triggered by Peanut-GB.
inline __attribute__((always_inline))
uint8_t audio_read(uint16_t addr) {
    
    uint8_t index = addr & 0xFF;    
    uint8_t value = shadowAPU[index];

    switch (index) {
        // Write-only registers: always read as 0xFF
        case 0x13: // NR13
        case 0x18: // NR23
        case 0x1B: // NR31
        case 0x1D: // NR33
        case 0x20: // NR41
            return 0xFF;

        // Unused bits read as 1; trigger bit is not readable
        case 0x14: // NR14
        case 0x19: // NR24
        case 0x1E: // NR34
        case 0x23: // NR44
            return (value & 0x40) | 0xBF;

        case 0x10: // NR10
            return (value & 0x7F) | 0x80;

        case 0x11: // NR11
        case 0x16: // NR21
            return (value & 0xC0) | 0x3F;

        case 0x1A: // NR30
            return (value & 0x80) | 0x7F;

        case 0x1C: // NR32
            return (value & 0x60) | 0x9F;

        case 0x26: // NR52
            // todo: Lower four bits should reflect live channel status.
			printf("reading FF26!\n");
            return (value & 0x80) | 0x70 | (value & 0x0F);

        default:
            // note: the mute function depends on FF25 returning a value
            return value;
    }
}

// Getter for LCD on/off
inline __attribute__((always_inline))
bool gb_is_lcd_on()
{
    return (gb.hram_io[0x40] & 0x80) != 0;
}

// Getter for CPU_time
inline __attribute__((always_inline))
uint32_t gb_cpu_time() 
{
    return gb.counter.cpu_time;
}

// Serial sync function for LSDJ
inline __attribute__((always_inline))
enum gb_serial_rx_ret_e serial_rx(struct gb_s* gb, uint8_t* rx)
{
    enum {
        WAIT_HALF,
        WAIT_FULL,
        WAIT_NEXT_PREDICTION
    };

    static uint32_t wait = 0;
    static uint32_t edge_handled = 0;
    static uint32_t state = WAIT_HALF;

    // under stable clock, at the half edge we can be sure a new prediction has arrived
    // this also handles the case when clock stopped (no new predictions) => sync halts
    if (state == WAIT_NEXT_PREDICTION) {
        if (edge_handled == next_sync_edge) return GB_SERIAL_RX_NO_CONNECTION;

        wait += next_sync_period >> 1;      // next deadline is the half period
        state = WAIT_HALF;
    }

    if (gb->counter.cpu_time - wait < 0x80000000u) {
        if (state == WAIT_HALF) {
            *rx = 0x00;
            wait = next_sync_edge;          // next deadline is the next_sync_edge 
            edge_handled = next_sync_edge;
            state = WAIT_FULL;
        } else {
            *rx = 0xFF;
            state = WAIT_NEXT_PREDICTION;
        }
        return GB_SERIAL_RX_SUCCESS;
    }

    // watch if next edge moves in front of dead line, then we resync to the predictor
    // this handles the case when a clock is restarted (long gap between pulses becomes short)
    if ((next_sync_edge - wait) > 0x80000000u) {
        wait = (state == WAIT_HALF)
            ? next_sync_edge - (next_sync_period >> 1)
            : next_sync_edge;
    }

    return GB_SERIAL_RX_NO_CONNECTION;
}