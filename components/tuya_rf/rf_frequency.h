#ifndef __RF_FREQUENCY_H
#define __RF_FREQUENCY_H
/*
 * CMT2300A frequency bank calculation (AN199), free of hardware access so it
 * can be tested on the host (tests/test_frequency.cpp). Used by radio.c.
 */

#include <stdint.h>
#include <stddef.h>
#include "cmt2300a_defs.h"

#define RF_XTAL_HZ 26000000ULL

typedef struct {
    uint32_t min_hz;
    uint32_t max_hz;
    uint8_t  vco_bank;
    uint8_t  divx_code;
    uint8_t  divider;
    uint8_t  tx8;       /* PA power from RFPDK, 0 = use the 433.92 MHz value */
    uint8_t  tx9;
} RF_Band;

/* Table 3 of AN199 (CMT2300A RF frequency calculation guide) */
static const RF_Band rf_bands[] = {
    { 126330000, 140000000, 6, 3, 12, 0, 0 },
    { 140000000, 170000000, 1, 3, 12, 0, 0 },
    { 189500000, 210000000, 6, 2,  8, 0, 0 },
    { 210000000, 255000000, 1, 2,  8, 0, 0 },
    { 252670000, 280000000, 6, 5,  6, 0, 0 },
    /* PA values taken from an RFPDK 315 MHz export */
    { 280000000, 340000000, 1, 5,  6, 0x49, 0x12 },
    { 379000000, 420000000, 6, 1,  4, 0, 0 },
    { 420000000, 510000000, 1, 1,  4, 0, 0 },
    { 758000000, 840000000, 6, 0,  2, 0, 0 },
    { 840000000, 1020000000, 1, 0, 2, 0, 0 },
};

/* The band for a frequency, NULL if the CMT2300A cannot use it. The upper edge
   of each band (170, 340, 510, 1020 MHz) is valid too, as in the component's
   config validation; an interior edge belongs to the entry it starts. */
static inline const RF_Band *rf_find_band(uint32_t freq_hz)
{
    size_t i;
    for (i = 0; i < sizeof(rf_bands)/sizeof(rf_bands[0]); i++)
        if (freq_hz >= rf_bands[i].min_hz && freq_hz < rf_bands[i].max_hz)
            return &rf_bands[i];
    for (i = 0; i < sizeof(rf_bands)/sizeof(rf_bands[0]); i++)
        if (freq_hz == rf_bands[i].max_hz)
            return &rf_bands[i];
    return NULL;
}

/* Frequency bank (8 bytes from CMT2300A_FREQUENCY_BANK_ADDR) and PA power
   (CUS_TX8, CUS_TX9) for a carrier frequency. The RX LO is placed Fxtal/92
   above the carrier, N.K = Flo * DIVIDER / Fxtal, K truncated like RFPDK.
   fsk_swt_byte: the captured bank's byte 7 (FSK_SWT is kept as RFPDK made it);
   tx8/tx9_default: the captured PA values, used where the band has none.
   Returns 0, or -1 (outputs untouched) if the frequency is out of range. */
static inline int rf_frequency_registers(uint32_t freq_hz, uint8_t fsk_swt_byte, uint8_t tx8_default,
                                         uint8_t tx9_default, uint8_t bank[CMT2300A_FREQUENCY_BANK_SIZE],
                                         uint8_t tx_power[2])
{
    const RF_Band *band = rf_find_band(freq_hz);
    uint64_t rx, tx;
    uint32_t rx_n, rx_k, tx_n, tx_k;

    if (band == NULL)
        return -1;

    /* N.K * 2^20, rx uses Flo = Frf + Fxtal/92 */
    rx = (((uint64_t)freq_hz * 92 + RF_XTAL_HZ) * band->divider << 20) / (RF_XTAL_HZ * 92);
    tx = (((uint64_t)freq_hz) * band->divider << 20) / RF_XTAL_HZ;
    rx_n = (uint32_t)(rx >> 20);
    rx_k = (uint32_t)(rx & 0xFFFFF);
    tx_n = (uint32_t)(tx >> 20);
    tx_k = (uint32_t)(tx & 0xFFFFF);

    bank[0] = (uint8_t)rx_n;
    bank[1] = (uint8_t)rx_k;
    bank[2] = (uint8_t)(rx_k >> 8);
    bank[3] = (uint8_t)((freq_hz >= 500000000 ? CMT2300A_MASK_FREQ_PALDO_SEL : 0)
                        | (band->divx_code << 4)
                        | (uint8_t)(rx_k >> 16));
    bank[4] = (uint8_t)tx_n;
    bank[5] = (uint8_t)tx_k;
    bank[6] = (uint8_t)(tx_k >> 8);
    bank[7] = (uint8_t)((fsk_swt_byte & CMT2300A_MASK_FSK_SWT)
                        | (band->vco_bank << 4)
                        | (uint8_t)(tx_k >> 16));

    tx_power[0] = band->tx8 ? band->tx8 : tx8_default;
    tx_power[1] = band->tx8 ? band->tx9 : tx9_default;
    return 0;
}

#endif
