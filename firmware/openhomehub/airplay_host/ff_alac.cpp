#include "ff_alac.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/log.h>
#include <libavutil/opt.h>
}
#include <string.h>

namespace ap {

namespace {

// One libavcodec ALAC encode of `frames` samples (a single, possibly short, frame or a run of full frames plus a short
// last one) -> its packets. libavcodec takes a frame shorter than its frame size only as the last of a stream.
bool encode_run(const int32_t* pcm, int frames, int channels, int bits, int rate, int frameSize, int minOrder,
                int maxOrder, std::vector<std::vector<uint8_t>>& pkts, std::vector<uint8_t>* cookie) {
  av_log_set_level(AV_LOG_ERROR);
  const AVCodec* c = avcodec_find_encoder(AV_CODEC_ID_ALAC);
  AVCodecContext* ctx = c ? avcodec_alloc_context3(c) : nullptr;
  AVFrame* f = av_frame_alloc();
  AVPacket* p = av_packet_alloc();
  bool ok = false;
  if (ctx && f && p) {
    ctx->sample_rate = rate;
    ctx->sample_fmt = bits > 16 ? AV_SAMPLE_FMT_S32P : AV_SAMPLE_FMT_S16P;
    ctx->bits_per_raw_sample = bits;
    av_channel_layout_default(&ctx->ch_layout, channels);
    if (minOrder >= 0) av_opt_set_int(ctx->priv_data, "min_prediction_order", minOrder, 0);
    if (maxOrder >= 0) av_opt_set_int(ctx->priv_data, "max_prediction_order", maxOrder, 0);
    if (avcodec_open2(ctx, c, nullptr) == 0) {
      if (cookie) cookie->assign(ctx->extradata, ctx->extradata + ctx->extradata_size);
      int fs = ctx->frame_size ? ctx->frame_size : frameSize;
      ok = true;
      for (int at = 0; ok && at < frames; at += fs) {
        int n = frames - at < fs ? frames - at : fs;
        av_frame_unref(f);
        f->nb_samples = n;
        f->format = ctx->sample_fmt;
        if (av_channel_layout_copy(&f->ch_layout, &ctx->ch_layout) < 0 || av_frame_get_buffer(f, 0) < 0) { ok = false; break; }
        for (int ch = 0; ch < channels; ch++)
          for (int i = 0; i < n; i++) {
            int32_t v = pcm[(size_t)(at + i) * channels + ch];
            if (bits > 16) ((int32_t*)f->data[ch])[i] = (int32_t)((uint32_t)v << (32 - bits));   // left-justified
            else ((int16_t*)f->data[ch])[i] = (int16_t)v;
          }
        if (avcodec_send_frame(ctx, f) < 0) { ok = false; break; }
        while (avcodec_receive_packet(ctx, p) == 0) {
          pkts.emplace_back(p->data, p->data + p->size);
          av_packet_unref(p);
        }
      }
      if (ok && avcodec_send_frame(ctx, nullptr) == 0)
        while (avcodec_receive_packet(ctx, p) == 0) {
          pkts.emplace_back(p->data, p->data + p->size);
          av_packet_unref(p);
        }
    }
  }
  av_packet_free(&p);
  av_frame_free(&f);
  avcodec_free_context(&ctx);
  return ok;
}

}  // namespace

std::vector<std::vector<uint8_t>> ff_alac_encode_stream(const int32_t* pcm, int frames, int channels, int bits,
                                                        int rate, int frameSize, std::vector<uint8_t>& cookie,
                                                        int minOrder, int maxOrder) {
  std::vector<std::vector<uint8_t>> pkts;
  cookie.clear();
  // libavcodec's ALAC frame size is fixed (4096): other sizes are made of one encoder per packet, each packet then the
  // short last frame of its own stream (it carries its sample count, the ALAC "has size" flag).
  if (frameSize == 4096) {
    if (!encode_run(pcm, frames, channels, bits, rate, frameSize, minOrder, maxOrder, pkts, &cookie)) pkts.clear();
    return pkts;
  }
  for (int at = 0; at < frames; at += frameSize) {
    int n = frames - at < frameSize ? frames - at : frameSize;
    if (!encode_run(pcm + (size_t)at * channels, n, channels, bits, rate, n, minOrder, maxOrder, pkts,
                    at ? nullptr : &cookie)) {
      pkts.clear();
      break;
    }
  }
  return pkts;
}

int ff_alac_decode_s32(const uint8_t* cookie24, const uint8_t* pkt, size_t len, std::vector<int32_t>& out,
                       int& channels) {
  av_log_set_level(AV_LOG_ERROR);
  const AVCodec* c = avcodec_find_decoder(AV_CODEC_ID_ALAC);
  AVCodecContext* ctx = c ? avcodec_alloc_context3(c) : nullptr;
  AVFrame* f = av_frame_alloc();
  AVPacket* p = av_packet_alloc();
  int got = -1;
  // libavcodec wants the cookie as an 'alac' atom: size, 'alac', version/flags, then the 24-byte config.
  uint8_t* x = (uint8_t*)av_mallocz(36 + AV_INPUT_BUFFER_PADDING_SIZE);
  if (ctx && f && p && x) {
    x[3] = 36;
    memcpy(x + 4, "alac", 4);
    memcpy(x + 12, cookie24, 24);
    ctx->extradata = x;
    ctx->extradata_size = 36;
    x = nullptr;
    int ch = cookie24[9], bits = cookie24[5];
    ctx->sample_rate = (int)((uint32_t)cookie24[20] << 24 | cookie24[21] << 16 | cookie24[22] << 8 | cookie24[23]);
    av_channel_layout_default(&ctx->ch_layout, ch);
    if (avcodec_open2(ctx, c, nullptr) == 0 && av_new_packet(p, (int)len) == 0) {
      memcpy(p->data, pkt, len);
      if (avcodec_send_packet(ctx, p) == 0 && avcodec_receive_frame(ctx, f) == 0) {
        channels = f->ch_layout.nb_channels;
        out.resize((size_t)f->nb_samples * channels);
        got = f->nb_samples;
        for (int i = 0; i < f->nb_samples; i++)
          for (int k = 0; k < channels; k++) {
            int32_t v;
            if (f->format == AV_SAMPLE_FMT_S16P) v = ((const int16_t*)f->data[k])[i];
            else if (f->format == AV_SAMPLE_FMT_S32P) v = ((const int32_t*)f->data[k])[i] >> (32 - bits);
            else { got = -1; break; }
            out[(size_t)i * channels + k] = v;
          }
      }
    }
  }
  av_free(x);
  av_packet_free(&p);
  av_frame_free(&f);
  avcodec_free_context(&ctx);
  return got;
}

std::vector<uint8_t> FfAlacEncoder::encode(const int16_t* pcm, int frames) {
  std::vector<int32_t> s(pcm, pcm + 2 * frames);
  std::vector<uint8_t> cookie;
  std::vector<std::vector<uint8_t>> p = ff_alac_encode_stream(s.data(), frames, 2, 16, rate_, frames, cookie);
  return p.size() == 1 ? p[0] : std::vector<uint8_t>();
}

}  // namespace ap
