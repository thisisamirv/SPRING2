// Chooses read-reordering shift_step / maxshift from read length and
// compression level (same policy used by reorder_main).

#ifndef SPRING_REORDER_SHIFT_CONFIG_H_
#define SPRING_REORDER_SHIFT_CONFIG_H_

#include <algorithm>

namespace spring {

// Illumina-scale short PE (including 151 bp) stays in the dense search regime
// at default compression levels. Above this, reorder prefers the faster
// coarse search unless --level is 9.
inline constexpr int kIlluminaShortMaxReadlen = 300;

// Cap used by the coarse (speed) search path.
inline constexpr int kCoarseMaxReorderShift = 50;

// Coarse long-read step (halves shift iterations vs 1 bp).
inline constexpr int kCoarseReorderShiftStep = 2;

// Levels >= this use dense search for Illumina-scale reads (DEFAULT is 6).
inline constexpr int kDenseReorderMinLevel = 6;

// Level 9 always uses dense search, including ultra-long reads.
inline constexpr int kMaxCompressReorderLevel = 9;

struct ReorderShiftSettings {
  int maxshift = 0;
  int shift_step = 1;
  bool dense = true;
};

// Dense: step=1, maxshift=readlen/2 (SPRING1-like sensitivity).
// Coarse: step=2 when readlen>100, maxshift=min(readlen/2, 50).
inline ReorderShiftSettings
compute_reorder_shift_settings(int max_readlen, int compression_level) {
  const bool illumina_short = max_readlen <= kIlluminaShortMaxReadlen;
  const bool dense =
      compression_level >= kMaxCompressReorderLevel ||
      (compression_level >= kDenseReorderMinLevel && illumina_short) ||
      (compression_level < kDenseReorderMinLevel && max_readlen <= 100);

  ReorderShiftSettings settings;
  settings.dense = dense;
  if (dense) {
    settings.maxshift = max_readlen / 2;
    settings.shift_step = 1;
  } else {
    settings.maxshift = std::min(max_readlen / 2, kCoarseMaxReorderShift);
    settings.shift_step = (max_readlen > 100) ? kCoarseReorderShiftStep : 1;
  }
  return settings;
}

} // namespace spring

#endif // SPRING_REORDER_SHIFT_CONFIG_H_
