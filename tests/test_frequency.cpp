// Host test for the CMT2300A frequency calculation (components/tuya_rf/rf_frequency.h).
// Run by tests/run_tests.sh.
//
// - The bands accepted here must be the ones __init__.py's validate_frequency
//   accepts (126.33-170, 189.5-340, 379-510, 758-1020 MHz, edges included):
//   before, 170/340/510 MHz passed config validation and failed at boot.
// - Register values are golden: those of the original RF_SetFrequency(), and
//   at 433.92 MHz the bank captured from the stock firmware.

#include <cstdint>
#include <cstdio>

#include "cmt2300a_defs.h"
#include "cmt2300a_params_captured.h"
#include "rf_frequency.h"

static int failures = 0;
#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                  \
    }                                                              \
  } while (0)

static int calc(uint32_t hz, uint8_t bank[8], uint8_t tx[2]) {
  return rf_frequency_registers(hz, g_cmt2300aFrequencyBank[7],
                                g_cmt2300aTxBank[CMT2300A_CUS_TX8 - CMT2300A_TX_BANK_ADDR],
                                g_cmt2300aTxBank[CMT2300A_CUS_TX9 - CMT2300A_TX_BANK_ADDR], bank, tx);
}

struct Golden {
  uint32_t hz;
  uint8_t bank[8];
  uint8_t tx[2];
};

static bool same(const uint8_t *a, const uint8_t *b, int n) {
  for (int i = 0; i < n; i++)
    if (a[i] != b[i])
      return false;
  return true;
}

int main() {
  uint8_t bank[8], tx[2];

  // 433.92 MHz reproduces the stock firmware's captured registers.
  CHECK(calc(433920000u, bank, tx) == 0);
  CHECK(same(bank, g_cmt2300aFrequencyBank, 8));
  CHECK(tx[0] == g_cmt2300aTxBank[CMT2300A_CUS_TX8 - CMT2300A_TX_BANK_ADDR]);
  CHECK(tx[1] == g_cmt2300aTxBank[CMT2300A_CUS_TX9 - CMT2300A_TX_BANK_ADDR]);

  // Every band's edges, as __init__.py's FREQUENCY_BANDS: inclusive.
  const uint32_t accepted[] = {126330000u, 170000000u, 189500000u, 340000000u,
                               379000000u, 510000000u, 758000000u, 1020000000u};
  for (uint32_t hz : accepted)
    CHECK(calc(hz, bank, tx) == 0);
  const uint32_t rejected[] = {126329999u, 170000001u, 189499999u, 340000001u, 378999999u,
                               510000001u, 757999999u, 1020000001u, 600000000u};
  for (uint32_t hz : rejected)
    CHECK(calc(hz, bank, tx) == -1);

  // Golden registers. Interior edges (140, 210, 280, 420, 840 MHz) start the
  // next table entry; 280-340 MHz uses the RFPDK 315 MHz PA values.
  const Golden golden[] = {
      {126330000u, {0x3A, 0x44, 0xFC, 0x36, 0x3A, 0x01, 0xE6, 0x64}, {0x37, 0x0A}},
      {139999999u, {0x40, 0xDF, 0xEE, 0x3B, 0x40, 0x9D, 0xD8, 0x69}, {0x37, 0x0A}},
      {140000000u, {0x40, 0xE0, 0xEE, 0x3B, 0x40, 0x9D, 0xD8, 0x19}, {0x37, 0x0A}},
      {189500000u, {0x3A, 0x7B, 0x50, 0x26, 0x3A, 0x4E, 0xEC, 0x64}, {0x37, 0x0A}},
      {210000000u, {0x40, 0xCA, 0x3C, 0x2B, 0x40, 0x9D, 0xD8, 0x19}, {0x37, 0x0A}},
      {252670000u, {0x4D, 0x1E, 0x4E, 0x2D, 0x4D, 0xF1, 0xE9, 0x1B}, {0x37, 0x0A}},
      {255000000u, {0x3A, 0xFA, 0x94, 0x5E, 0x3A, 0xD8, 0x89, 0x6D}, {0x37, 0x0A}},
      {280000000u, {0x40, 0xBE, 0xE3, 0x5A, 0x40, 0x9D, 0xD8, 0x19}, {0x49, 0x12}},
      {339999999u, {0x4E, 0x97, 0x6D, 0x58, 0x4E, 0x75, 0x62, 0x17}, {0x49, 0x12}},
      {379000000u, {0x3A, 0x65, 0x9E, 0x15, 0x3A, 0x4E, 0xEC, 0x64}, {0x37, 0x0A}},
      {420000000u, {0x40, 0xB3, 0x8A, 0x1A, 0x40, 0x9D, 0xD8, 0x19}, {0x37, 0x0A}},
      {509999999u, {0x4E, 0x8C, 0x14, 0x98, 0x4E, 0x75, 0x62, 0x17}, {0x37, 0x0A}},
      {758000000u, {0x3A, 0x59, 0x45, 0x85, 0x3A, 0x4E, 0xEC, 0x64}, {0x37, 0x0A}},
      {840000000u, {0x40, 0xA8, 0x31, 0x8A, 0x40, 0x9D, 0xD8, 0x19}, {0x37, 0x0A}},
      {1020000000u, {0x4E, 0x81, 0xBB, 0x87, 0x4E, 0x76, 0x62, 0x17}, {0x37, 0x0A}},
  };
  for (const Golden &g : golden) {
    CHECK(calc(g.hz, bank, tx) == 0);
    if (!same(bank, g.bank, 8) || !same(tx, g.tx, 2)) {
      std::printf("FAIL registers at %u Hz\n", (unsigned) g.hz);
      failures++;
    }
  }

  // An out-of-range frequency leaves the previous registers untouched.
  CHECK(calc(433920000u, bank, tx) == 0);
  CHECK(calc(600000000u, bank, tx) == -1);
  CHECK(same(bank, g_cmt2300aFrequencyBank, 8));

  if (failures) {
    std::printf("%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("frequency: all checks passed\n");
  return 0;
}
