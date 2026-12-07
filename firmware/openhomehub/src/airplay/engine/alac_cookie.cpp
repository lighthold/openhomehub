#include "../ap_config.h"
#if AIRPLAY_ENABLED
#include "alac_cookie.h"
#include <string.h>

namespace ap {

void alac_cookie(uint8_t c[24], uint32_t frameLength, uint8_t bitDepth, uint8_t channels, uint32_t sampleRate) {
  memset(c, 0, 24);
  c[0] = frameLength >> 24; c[1] = frameLength >> 16; c[2] = frameLength >> 8; c[3] = frameLength;
  c[4] = 0;            // compatibleVersion
  c[5] = bitDepth;
  c[6] = 40;           // pb
  c[7] = 10;           // mb
  c[8] = 14;           // kb
  c[9] = channels;
  c[10] = 0; c[11] = 255;   // maxRun
  // maxFrameBytes (12..15) and avgBitRate (16..19) unknown: 0
  c[20] = sampleRate >> 24; c[21] = sampleRate >> 16; c[22] = sampleRate >> 8; c[23] = sampleRate;
}

}  // namespace ap
#endif
