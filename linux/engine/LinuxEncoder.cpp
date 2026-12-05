// LinuxEncoder.cpp — Osmium Linux controlled-host video encoder.
//
// BGRA CPU frames (CapturedFrame) -> FFmpeg avcodec -> AnnexB raw stream
// packets (EncodedPacket). Kept diffable against the Windows reference
// native/osmium-engine/src/HostVideoEncoder.cpp (upstream PR comparison):
//   - encoder candidate table (h264_nvenc / hevc_nvenc / av1_nvenc) with strict
//     per-codec filtering and avcodec_find_encoder_by_name probing,
//   - bitrate / VBV / GOP rate-control setup,
//   - AnnexB start-code inspection & normalization, parameter-set extraction,
//     keyframe (IDR) handling and forced-IDR miss accounting,
//   - CachedKeyFrame retention of the newest keyframe for NACK/late-join repair.
//
// Linux specifics:
//   - Input is CPU BGRA; libswscale converts it to AV_PIX_FMT_NV12 for both the
//     NVENC and the software path.
//   - When no NVENC encoder is available the module falls back to libx264 so a
//     stream always flows (logged loudly; the wire codec becomes H.264).
//   - pts are taken from CapturedFrame::pts_us through a microsecond time base.

#include "LinuxEncoder.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/mathematics.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace osmium {
namespace linux_host {

namespace {

// ---------------------------------------------------------------------------
// Logging (fprintf-based; LinuxHost can later route these through its logger).
// ---------------------------------------------------------------------------

void LogLine(const char* level, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "[osmium][LinuxEncoder][%s] ", level);
    std::vfprintf(stderr, fmt, ap);
    std::fputc('\n', stderr);
    va_end(ap);
}

#define LOG_INFO(...) LogLine("INFO", __VA_ARGS__)
#define LOG_WARN(...) LogLine("WARN", __VA_ARGS__)
#define LOG_ERROR(...) LogLine("ERR", __VA_ARGS__)

// ---------------------------------------------------------------------------
// Encoder candidate table (mirrors HostVideoEncoder.cpp ~499-509, narrowed to
// the NVENC entries the Linux MVP targets). Config.codec: 1=H264 2=HEVC 3=AV1.
// ---------------------------------------------------------------------------

constexpr int kCodecH264 = 1;
constexpr int kCodecHevc = 2;
constexpr int kCodecAv1 = 3;

struct EncoderCandidate {
    const char* ffmpegName;
    int codecId;
    const char* codecDisplay;
    bool isHardware;
};

constexpr EncoderCandidate kNvencCandidates[] = {
    {"h264_nvenc", kCodecH264, "H.264", true},
    {"hevc_nvenc", kCodecHevc, "HEVC", true},
    {"av1_nvenc", kCodecAv1, "AV1", true},
};

// Final fallback: software H.264. Guarantees a picture even on machines with
// no NVENC at all (the negotiated codec may then differ from Config.codec).
constexpr EncoderCandidate kSoftwareFallback = {"libx264", kCodecH264, "H.264", false};

// ---------------------------------------------------------------------------
// VBV buffer sizing — same formula as HostVideoEncoder::ComputeVbvBufferBits
// (LAN branch; Linux MVP has no WAN route knob yet).
// ---------------------------------------------------------------------------

int ComputeVbvBufferBits(int bitrateKbps, int fps) {
    const int64_t bps = static_cast<int64_t>(std::clamp(bitrateKbps, 500, 500000)) * 1000LL;
    const int safeFps = std::max(1, fps);
    const int64_t minFramesVbv = (bps * 4LL) / safeFps;
    const int64_t windowVbv = bps / 10LL;
    return static_cast<int>(std::clamp<int64_t>(std::max<int64_t>(minFramesVbv, windowVbv), 320000LL, 4000000LL));
}

// ---------------------------------------------------------------------------
// AnnexB helpers (start-code scan semantics follow HostVideoEncoder).
// ---------------------------------------------------------------------------

struct AnnexBFrameInfo {
    bool hasIdr = false;
    bool hasCraOrBla = false;
    bool hasParamSets = false;
};

// Locate the next 00 00 01 / 00 00 00 01 start code at or after `from`.
// Returns the offset of the start code (== len when none) and its length.
size_t FindStartCode(const uint8_t* data, size_t len, size_t from, size_t* scLen) {
    for (size_t i = from; i + 2 < len; ++i) {
        if (data[i] == 0 && data[i + 1] == 0) {
            if (data[i + 2] == 1) {
                *scLen = 3;
                return i;
            }
            if (i + 3 < len && data[i + 2] == 0 && data[i + 3] == 1) {
                *scLen = 4;
                return i;
            }
        }
    }
    *scLen = 0;
    return len;
}

// AnnexB payloads begin with a start code at offset 0; AVCC/HVCC payloads are
// length-prefixed NAL units and never do.
bool StartsAnnexB(const uint8_t* data, size_t len) {
    if (!data || len < 4) return false;
    return (data[0] == 0 && data[1] == 0 && data[2] == 1) ||
           (data[0] == 0 && data[1] == 0 && data[2] == 0 && data[3] == 1);
}

// Emit one NAL with a uniform 4-byte start code (EncodedPacket::annexb must
// always carry 00 00 00 01).
void AppendNalWithStartCode(std::vector<uint8_t>& out, const uint8_t* nal, size_t nalLen) {
    out.push_back(0);
    out.push_back(0);
    out.push_back(0);
    out.push_back(1);
    out.insert(out.end(), nal, nal + nalLen);
}

bool IsParamSetNal(int codecId, const uint8_t* nal, bool* hasSps, bool* hasPps) {
    if (codecId == kCodecH264) {
        const uint8_t nalType = nal[0] & 0x1FU;
        if (nalType == 7) {
            *hasSps = true;
            return true;
        }
        if (nalType == 8) {
            *hasPps = true;
            return true;
        }
    } else if (codecId == kCodecHevc) {
        const uint8_t nalType = (nal[0] >> 1) & 0x3FU;
        if (nalType == 33) {
            *hasSps = true;
            return true;
        }
        if (nalType == 34) {
            *hasPps = true;
            return true;
        }
        return nalType == 32;  // VPS travels with the SPS/PPS set
    }
    return false;
}

// Collect SPS/PPS (HEVC: VPS/SPS/PPS) from AnnexB data, re-emitted with
// uniform 4-byte start codes. Semantics match
// HostVideoEncoder::ExtractAnnexBParamSets: both SPS and PPS must be present.
bool ExtractAnnexBParamSets(int codecId, const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
    if (!data || len < 5) return false;
    if (codecId != kCodecH264 && codecId != kCodecHevc) return false;

    std::vector<uint8_t> collected;
    bool hasSps = false;
    bool hasPps = false;
    size_t scLen = 0;
    size_t pos = FindStartCode(data, len, 0, &scLen);
    while (pos < len) {
        const size_t nalStart = pos + scLen;
        size_t nextScLen = 0;
        const size_t nextPos = FindStartCode(data, len, nalStart, &nextScLen);
        if (nalStart < nextPos) {
            if (IsParamSetNal(codecId, data + nalStart, &hasSps, &hasPps)) {
                AppendNalWithStartCode(collected, data + nalStart, nextPos - nalStart);
            }
        }
        pos = nextPos;
        scLen = nextScLen;
    }

    if (hasSps && hasPps && !collected.empty()) {
        out = std::move(collected);
        return true;
    }
    return false;
}

// Parse AVCC (H.264) / HVCC (HEVC) extradata: report the in-band NAL length
// size and re-emit the contained parameter sets as AnnexB.
bool ExtractAvccParamSets(int codecId, const uint8_t* data, size_t len, int* nalLengthSize,
                          std::vector<uint8_t>& out) {
    if (!data || len < 7) return false;
    std::vector<uint8_t> collected;
    bool hasSps = false;
    bool hasPps = false;

    if (codecId == kCodecH264) {
        // avcC: version, profile/compat/level, lengthSizeMinusOne, numSPS ...
        if (data[0] != 1) return false;
        if (nalLengthSize) *nalLengthSize = static_cast<int>(data[4] & 0x03U) + 1;
        size_t pos = 5;
        const size_t numSps = data[pos++] & 0x1FU;
        for (size_t i = 0; i < numSps && pos + 2 <= len; ++i) {
            const size_t nalLen = (static_cast<size_t>(data[pos]) << 8) | data[pos + 1];
            pos += 2;
            if (nalLen == 0 || pos + nalLen > len) return false;
            hasSps = true;
            AppendNalWithStartCode(collected, data + pos, nalLen);
            pos += nalLen;
        }
        if (pos >= len) return false;
        const size_t numPps = data[pos++];
        for (size_t i = 0; i < numPps && pos + 2 <= len; ++i) {
            const size_t nalLen = (static_cast<size_t>(data[pos]) << 8) | data[pos + 1];
            pos += 2;
            if (nalLen == 0 || pos + nalLen > len) return false;
            hasPps = true;
            AppendNalWithStartCode(collected, data + pos, nalLen);
            pos += nalLen;
        }
    } else if (codecId == kCodecHevc) {
        // hvcC: 22-byte header, then numArrays of (type, numNalus, nalus).
        if (len < 23) return false;
        if (nalLengthSize) *nalLengthSize = static_cast<int>(data[21] & 0x03U) + 1;
        size_t pos = 22;
        const size_t numArrays = data[pos++];
        for (size_t a = 0; a < numArrays && pos + 3 <= len; ++a) {
            const uint8_t nalType = data[pos++] & 0x3FU;
            const size_t numNalus = (static_cast<size_t>(data[pos]) << 8) | data[pos + 1];
            pos += 2;
            for (size_t i = 0; i < numNalus && pos + 2 <= len; ++i) {
                const size_t nalLen = (static_cast<size_t>(data[pos]) << 8) | data[pos + 1];
                pos += 2;
                if (nalLen == 0 || pos + nalLen > len) return false;
                if (nalType == 33) hasSps = true;
                else if (nalType == 34) hasPps = true;
                if (nalType == 32 || nalType == 33 || nalType == 34) {
                    AppendNalWithStartCode(collected, data + pos, nalLen);
                }
                pos += nalLen;
            }
        }
    } else {
        return false;  // AV1 carries no AnnexB parameter sets
    }

    if (hasSps && hasPps && !collected.empty()) {
        out = std::move(collected);
        return true;
    }
    return false;
}

// Unified parameter-set extraction for codec extradata / packet payloads:
// AnnexB input goes through ExtractAnnexBParamSets, AVCC/HVCC input through
// ExtractAvccParamSets (which also reports the NAL length size).
bool ExtractParamSets(int codecId, const uint8_t* data, size_t len, int* nalLengthSize,
                      std::vector<uint8_t>& out) {
    if (StartsAnnexB(data, len)) {
        return ExtractAnnexBParamSets(codecId, data, len, out);
    }
    return ExtractAvccParamSets(codecId, data, len, nalLengthSize, out);
}

// NAL-type inspection of an AnnexB packet (copied from
// HostVideoEncoder::InspectAnnexBFrame): NVENC occasionally forgets
// AV_PKT_FLAG_KEY on IDR packets, so verify against the bitstream.
AnnexBFrameInfo InspectAnnexBFrame(int codecId, const uint8_t* data, size_t len) {
    AnnexBFrameInfo info{};
    if (!data || len < 5) return info;
    if (codecId != kCodecH264 && codecId != kCodecHevc) return info;

    bool hasSps = false;
    bool hasPps = false;
    size_t scLen = 0;
    size_t pos = FindStartCode(data, len, 0, &scLen);
    while (pos < len) {
        const size_t nalStart = pos + scLen;
        size_t nextScLen = 0;
        const size_t nextPos = FindStartCode(data, len, nalStart, &nextScLen);
        if (nalStart < nextPos) {
            if (codecId == kCodecH264) {
                const uint8_t nalType = data[nalStart] & 0x1FU;
                if (nalType == 5) info.hasIdr = true;
                else if (nalType == 7) hasSps = true;
                else if (nalType == 8) hasPps = true;
            } else {
                const uint8_t nalType = (data[nalStart] >> 1) & 0x3FU;
                if (nalType == 19 || nalType == 20) info.hasIdr = true;
                else if ((nalType >= 16 && nalType <= 18) || nalType == 21) info.hasCraOrBla = true;
                else if (nalType == 33) hasSps = true;
                else if (nalType == 34) hasPps = true;
            }
        }
        pos = nextPos;
        scLen = nextScLen;
    }

    info.hasParamSets = hasSps && hasPps;
    return info;
}

// Rewrite a coded packet as AnnexB with uniform 00 00 00 01 start codes.
// AnnexB input is re-framed (3-byte codes promoted to 4-byte); length-prefixed
// AVCC/HVCC input is converted with the extradata NAL length size. AV1 has no
// AnnexB framing — its OBU stream is passed through unchanged.
bool NormalizeToAnnexB(int codecId, const uint8_t* data, size_t len, int nalLengthSize,
                       std::vector<uint8_t>& out) {
    out.clear();
    if (!data || len == 0) return false;

    if (codecId == kCodecAv1) {
        out.assign(data, data + len);
        return true;
    }

    if (StartsAnnexB(data, len)) {
        size_t scLen = 0;
        size_t pos = FindStartCode(data, len, 0, &scLen);
        while (pos < len) {
            const size_t nalStart = pos + scLen;
            size_t nextScLen = 0;
            const size_t nextPos = FindStartCode(data, len, nalStart, &nextScLen);
            if (nalStart < nextPos) {
                AppendNalWithStartCode(out, data + nalStart, nextPos - nalStart);
            }
            pos = nextPos;
            scLen = nextScLen;
        }
        return !out.empty();
    }

    // Length-prefixed (AVCC/HVCC) fallback; strictly validated so a corrupt
    // payload fails loudly instead of corrupting the stream.
    if (nalLengthSize >= 1 && nalLengthSize <= 4) {
        size_t pos = 0;
        while (pos + static_cast<size_t>(nalLengthSize) <= len) {
            uint32_t nalLen = 0;
            for (int i = 0; i < nalLengthSize; ++i) {
                nalLen = (nalLen << 8) | data[pos + static_cast<size_t>(i)];
            }
            pos += static_cast<size_t>(nalLengthSize);
            if (nalLen == 0 || pos + nalLen > len) return false;
            AppendNalWithStartCode(out, data + pos, nalLen);
            pos += nalLen;
        }
        if (pos != len) return false;
        return !out.empty();
    }
    return false;
}

// Announce an in-band parameter-set refresh on the packet the way FFmpeg marks
// extradata updates (AV_PKT_DATA_NEW_EXTRADATA); EncodedPacket consumers still
// receive the same bytes in-band through the AnnexB prepend below.
void AttachNewExtradataSideData(AVPacket* pkt, const std::vector<uint8_t>& paramSets) {
    if (!pkt || paramSets.empty()) return;
    size_t existing = 0;
    av_packet_get_side_data(pkt, AV_PKT_DATA_NEW_EXTRADATA, &existing);
    if (existing > 0) return;
    uint8_t* copy = static_cast<uint8_t*>(av_malloc(paramSets.size()));
    if (!copy) return;
    std::memcpy(copy, paramSets.data(), paramSets.size());
    if (av_packet_add_side_data(pkt, AV_PKT_DATA_NEW_EXTRADATA, copy, paramSets.size()) < 0) {
        av_free(copy);
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// LinuxEncoder::Impl
// ---------------------------------------------------------------------------

struct LinuxEncoder::Impl {
    Config config;

    AVCodecContext* codecCtx = nullptr;
    AVFrame* yuvFrame = nullptr;
    AVPacket* pkt = nullptr;
    SwsContext* swsCtx = nullptr;
    int swsSrcFmt = AV_PIX_FMT_NONE;
    int swsSrcW = 0;
    int swsSrcH = 0;

    std::string encoderName;
    std::string codecName;
    bool isNvenc = false;
    int activeFps = 60;
    int activeBitrateKbps = 0;
    int nalLengthSize = 4;  // in-band NAL framing for AVCC/HVCC conversion

    int64_t lastPts = AV_NOPTS_VALUE;
    std::atomic<bool> forceIdr{true};
    int64_t pendingForcedPts = -1;
    uint32_t forcedIdrMissCount = 0;
    uint32_t consecutiveForcedIdrMisses = 0;

    // Cached stream headers, re-prepended to any keyframe that arrives without
    // inline parameter sets (HostVideoEncoder::m_CachedParamSets semantics).
    std::vector<uint8_t> cachedParamSets;

    // CachedKeyFrame (mirrors OsmiumEngine::lastKeyCache): the newest complete
    // keyframe is retained so the transport layer can serve NACK/late-join
    // repairs without forcing another IDR re-encode (stage-2 wiring in LinuxHost).
    struct CachedKeyFrame {
        std::vector<uint8_t> annexb;
        int64_t pts_us = 0;
    };
    CachedKeyFrame cachedKeyFrame;

    bool TryOpenCandidate(const EncoderCandidate& cand, int outW, int outH);
    bool EnsureSwsContext(int srcFmt, int srcW, int srcH);
    bool EncodeFrame(const CapturedFrame& frame, std::vector<EncodedPacket>* out);
    void Close();
};

bool LinuxEncoder::Impl::TryOpenCandidate(const EncoderCandidate& cand, int outW, int outH) {
    const AVCodec* codec = avcodec_find_encoder_by_name(cand.ffmpegName);
    if (!codec) {
        LOG_INFO("encoder %s not present in this FFmpeg build", cand.ffmpegName);
        return false;
    }

    AVCodecContext* ctx = avcodec_alloc_context3(codec);
    if (!ctx) return false;

    ctx->width = outW;
    ctx->height = outH;
    // Microsecond time base: CapturedFrame::pts_us maps 1:1 onto encoder pts.
    ctx->time_base = AVRational{1, 1000000};
    ctx->framerate = AVRational{std::max(1, config.fps), 1};

    // CBR + VBV, same knob semantics as -b:v / -maxrate / -bufsize (Linux spec
    // picks strict CBR; upstream LAN used vbr with a 1.2x maxrate headroom).
    const int targetBitrateKbps = std::clamp(config.bitrate_kbps, 500, 500000);
    ctx->bit_rate = static_cast<int64_t>(targetBitrateKbps) * 1000LL;
    ctx->rc_max_rate = ctx->bit_rate;
    ctx->rc_buffer_size = ComputeVbvBufferBits(targetBitrateKbps, config.fps);
    ctx->rc_initial_buffer_occupancy = (ctx->rc_buffer_size * 3) / 4;

    // GOP = fps * 2 (Linux low-latency spec; upstream used fps * 10).
    ctx->gop_size = std::max(1, config.fps * 2);
    ctx->max_b_frames = 0;
    ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;

    // Feeds the chosen pixel format (converted from BGRA with swscale below).
    // HDR asks for 10-bit (P010); YUV 4:4:4 asks for the 444 layouts. The
    // pipeline degrades in the documented order when an encoder lacks one.
    AVPixelFormat chosenFmt = AV_PIX_FMT_NV12;
    const enum AVPixelFormat* supportedFmts = nullptr;
    int numFmts = 0;
    bool hasNv12 = false, hasYuv420p = false, hasP010 = false, hasYuv444p = false,
         hasYuv444p10 = false;
    if (avcodec_get_supported_config(ctx, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0,
                                     reinterpret_cast<const void**>(&supportedFmts), &numFmts) >= 0 &&
        supportedFmts && numFmts > 0) {
        for (int i = 0; i < numFmts; ++i) {
            if (supportedFmts[i] == AV_PIX_FMT_NV12) hasNv12 = true;
            else if (supportedFmts[i] == AV_PIX_FMT_YUV420P) hasYuv420p = true;
            else if (supportedFmts[i] == AV_PIX_FMT_P010) hasP010 = true;
            else if (supportedFmts[i] == AV_PIX_FMT_YUV444P) hasYuv444p = true;
            else if (supportedFmts[i] == AV_PIX_FMT_YUV444P10) hasYuv444p10 = true;
        }
        // Priority: HDR+444 -> 444 10-bit, HDR -> 10-bit, 444 -> 444 8-bit.
        if (config.hdr && config.yuv444 && hasYuv444p10) {
            chosenFmt = AV_PIX_FMT_YUV444P10;
        } else if (config.hdr && hasP010) {
            chosenFmt = AV_PIX_FMT_P010;
        } else if (config.yuv444 && hasYuv444p) {
            chosenFmt = AV_PIX_FMT_YUV444P;
        } else if (hasNv12) {
            chosenFmt = AV_PIX_FMT_NV12;
        } else if (hasYuv420p) {
            chosenFmt = AV_PIX_FMT_YUV420P;
        } else {
            chosenFmt = supportedFmts[0];
        }
        const bool wantedHdr = config.hdr;
        const bool wanted444 = config.yuv444;
        if (wantedHdr && !hasP010 && !hasYuv444p10) {
            LOG_WARN("encoder %s lacks 10-bit; HDR falls back to %d", cand.ffmpegName,
                     static_cast<int>(chosenFmt));
        }
        if (wanted444 && !hasYuv444p && !hasYuv444p10) {
            LOG_WARN("encoder %s lacks YUV 4:4:4; falls back to %d", cand.ffmpegName,
                     static_cast<int>(chosenFmt));
        }
    }
    ctx->pix_fmt = chosenFmt;

    // SDR color tagging (HDR is a stage-2 option, see Init()).
    ctx->color_primaries = AVCOL_PRI_BT709;
    ctx->color_trc = AVCOL_TRC_BT709;
    ctx->colorspace = AVCOL_SPC_BT709;
    ctx->color_range = AVCOL_RANGE_MPEG;

    const std::string name(cand.ffmpegName);
    const bool nvenc = (name.find("nvenc") != std::string::npos);
    if (nvenc) {
        // Low-latency NVENC tuning (option set follows HostVideoEncoder).
        av_opt_set(ctx->priv_data, "preset", "p1", 0);
        av_opt_set(ctx->priv_data, "tune", "ull", 0);
        av_opt_set(ctx->priv_data, "rc", "cbr", 0);
        av_opt_set(ctx->priv_data, "zerolatency", "1", 0);
        av_opt_set(ctx->priv_data, "delay", "0", 0);
        if (av_opt_set_int(ctx->priv_data, "forced-idr", 1, 0) < 0) {
            av_opt_set(ctx->priv_data, "forced-idr", "1", 0);
        }
        av_opt_set(ctx->priv_data, "b_ref_mode", "disabled", 0);
        av_opt_set(ctx->priv_data, "spatial-aq", "0", 0);
    } else {
        // libx264 software fallback: low-latency streaming tuning.
        av_opt_set(ctx->priv_data, "preset", "veryfast", 0);
        av_opt_set(ctx->priv_data, "tune", "zerolatency", 0);
    }

    const int openErr = avcodec_open2(ctx, codec, nullptr);
    if (openErr < 0) {
        char errBuf[AV_ERROR_MAX_STRING_SIZE] = {};
        av_make_error_string(errBuf, sizeof(errBuf), openErr);
        LOG_WARN("encoder %s open failed (%dx%d @ %dfps, %d kbps): %s (%d)", cand.ffmpegName, outW, outH,
                 std::max(1, config.fps), targetBitrateKbps, errBuf, openErr);
        avcodec_free_context(&ctx);
        return false;
    }

    codecCtx = ctx;
    activeFps = std::max(1, config.fps);
    activeBitrateKbps = targetBitrateKbps;
    encoderName = cand.ffmpegName;
    codecName = cand.codecDisplay;
    isNvenc = nvenc;

    yuvFrame = av_frame_alloc();
    pkt = av_packet_alloc();
    if (!yuvFrame || !pkt) {
        Close();
        return false;
    }
    yuvFrame->format = ctx->pix_fmt;
    yuvFrame->width = outW;
    yuvFrame->height = outH;
    yuvFrame->color_primaries = ctx->color_primaries;
    yuvFrame->color_trc = ctx->color_trc;
    yuvFrame->colorspace = ctx->colorspace;
    yuvFrame->color_range = ctx->color_range;
    if (av_frame_get_buffer(yuvFrame, 32) < 0) {
        Close();
        return false;
    }

    // Cache the stream headers (HostVideoEncoder::ExtractAnnexBParamSets path).
    // Accepts both AnnexB and avcC/hvcC extradata; the latter also fixes the
    // in-band NAL length size used for length-prefixed packet conversion.
    cachedParamSets.clear();
    nalLengthSize = 4;
    if (ctx->extradata && ctx->extradata_size > 0) {
        if (!ExtractParamSets(config.codec, ctx->extradata, static_cast<size_t>(ctx->extradata_size),
                              &nalLengthSize, cachedParamSets)) {
            LOG_WARN("encoder %s extradata carried no SPS/PPS; keyframes will rely on in-band sets",
                     cand.ffmpegName);
        }
    }

    if (!EnsureSwsContext(AV_PIX_FMT_BGRA, config.width, config.height)) {
        Close();
        return false;
    }

    LOG_INFO("LinuxEncoder initialized: %s (%s, %dx%d @ %dfps, %d kbps, vbv=%dB, gop=%d, pixfmt=%d)",
             encoderName.c_str(), codecName.c_str(), outW, outH, activeFps, activeBitrateKbps,
             codecCtx->rc_buffer_size / 8, codecCtx->gop_size, static_cast<int>(ctx->pix_fmt));
    return true;
}

bool LinuxEncoder::Impl::EnsureSwsContext(int srcFmt, int srcW, int srcH) {
    if (!codecCtx || !yuvFrame) return false;
    if (swsCtx && swsSrcFmt == srcFmt && swsSrcW == srcW && swsSrcH == srcH) return true;
    if (swsCtx) {
        sws_freeContext(swsCtx);
        swsCtx = nullptr;
    }
    const int swsFlags = (srcW == yuvFrame->width && srcH == yuvFrame->height) ? SWS_POINT : SWS_BILINEAR;
    swsCtx = sws_getContext(srcW, srcH, static_cast<AVPixelFormat>(srcFmt),
                            yuvFrame->width, yuvFrame->height, static_cast<AVPixelFormat>(yuvFrame->format),
                            swsFlags, nullptr, nullptr, nullptr);
    if (!swsCtx) {
        swsSrcFmt = AV_PIX_FMT_NONE;
        LOG_ERROR("sws_getContext failed (BGRA %dx%d -> pixfmt %d %dx%d)", srcW, srcH,
                  static_cast<int>(yuvFrame->format), yuvFrame->width, yuvFrame->height);
        return false;
    }
    // BT.709 coefficients for the SDR path (matches HostVideoEncoder).
    const int* csCoeff = sws_getCoefficients(SWS_CS_ITU709);
    sws_setColorspaceDetails(swsCtx, csCoeff, 1, csCoeff, 0, 0, 1 << 16, 1 << 16);
    swsSrcFmt = srcFmt;
    swsSrcW = srcW;
    swsSrcH = srcH;
    return true;
}

bool LinuxEncoder::Impl::EncodeFrame(const CapturedFrame& frame, std::vector<EncodedPacket>* out) {
    out->clear();
    if (!codecCtx || !yuvFrame || !pkt) {
        LOG_ERROR("Encode called without a successful Init");
        return false;
    }
    if (!frame.data || frame.width <= 0 || frame.height <= 0 || frame.stride < frame.width * 4) {
        LOG_ERROR("bad BGRA frame (data=%p %dx%d stride=%d)", static_cast<const void*>(frame.data),
                  frame.width, frame.height, frame.stride);
        return false;
    }

    if (!EnsureSwsContext(AV_PIX_FMT_BGRA, frame.width, frame.height)) return false;
    if (av_frame_make_writable(yuvFrame) < 0) return false;

    // BGRA -> NV12 CPU conversion (software path and MVP NVENC path alike).
    // TODO(stage-2): dmabuf/CUDA zero-copy import
    const uint8_t* srcSlices[4] = {frame.data, nullptr, nullptr, nullptr};
    int srcLinesizes[4] = {frame.stride, 0, 0, 0};
    if (sws_scale(swsCtx, srcSlices, srcLinesizes, 0, frame.height, yuvFrame->data,
                  yuvFrame->linesize) != yuvFrame->height) {
        LOG_ERROR("sws_scale failed (%dx%d -> %dx%d)", frame.width, frame.height,
                  yuvFrame->width, yuvFrame->height);
        return false;
    }

    // Timestamps: carry the capture clock through verbatim (us -> time_base).
    int64_t pts = av_rescale_q(frame.pts_us, AVRational{1, 1000000}, codecCtx->time_base);
    if (lastPts != AV_NOPTS_VALUE && pts <= lastPts) {
        pts = lastPts + 1;  // encoders reject non-monotonic pts
    }
    lastPts = pts;
    yuvFrame->pts = pts;

    // RequestIdr() marks the next frame as an IDR: AV_FRAME_FLAG_KEY +
    // pict_type I (NVENC additionally maps this to a real IDR via forced-idr=1).
    const bool forcedIdr = forceIdr.exchange(false);
    if (forcedIdr) {
        pendingForcedPts = pts;
        yuvFrame->pict_type = AV_PICTURE_TYPE_I;
        yuvFrame->flags |= AV_FRAME_FLAG_KEY;
    } else {
        yuvFrame->pict_type = AV_PICTURE_TYPE_NONE;
        yuvFrame->flags &= ~AV_FRAME_FLAG_KEY;
    }

    auto drainPackets = [&]() -> bool {
        while (true) {
            const int r = avcodec_receive_packet(codecCtx, pkt);
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
            if (r < 0) {
                LOG_WARN("avcodec_receive_packet failed: %d", r);
                return false;
            }

            // In-band parameter-set refresh: some encoders announce updated
            // SPS/PPS through AV_PKT_DATA_NEW_EXTRADATA side data.
            size_t sdSize = 0;
            const uint8_t* sd = av_packet_get_side_data(pkt, AV_PKT_DATA_NEW_EXTRADATA, &sdSize);
            if (sd && sdSize > 0) {
                std::vector<uint8_t> updated;
                if (ExtractParamSets(config.codec, sd, sdSize, nullptr, updated)) {
                    cachedParamSets = std::move(updated);
                }
            }

            bool isKey = (pkt->flags & AV_PKT_FLAG_KEY) != 0;
            if (!isKey && (config.codec == kCodecH264 || config.codec == kCodecHevc)) {
                const AnnexBFrameInfo nalInfo =
                    InspectAnnexBFrame(config.codec, pkt->data, static_cast<size_t>(pkt->size));
                if (nalInfo.hasIdr || (nalInfo.hasCraOrBla && codecCtx->max_b_frames == 0)) {
                    isKey = true;
                }
            }
            if (isKey) {
                consecutiveForcedIdrMisses = 0;
            }

            // Forced-IDR accounting (HostVideoEncoder semantics): if the
            // forced frame failed to come back as a keyframe, re-arm once.
            if (pendingForcedPts >= 0 && (pkt->pts == AV_NOPTS_VALUE || pkt->pts >= pendingForcedPts)) {
                pendingForcedPts = -1;
                if (!isKey) {
                    ++forcedIdrMissCount;
                    ++consecutiveForcedIdrMisses;
                    if (forcedIdrMissCount <= 5 || (forcedIdrMissCount % 25) == 0) {
                        LOG_WARN("forced IDR emitted non-keyframe packet (size=%dB, misses=%u, consec=%u)",
                                 pkt->size, forcedIdrMissCount, consecutiveForcedIdrMisses);
                    }
                    if (consecutiveForcedIdrMisses == 1) forceIdr.store(true);
                }
            }

            // Guarantee: EncodedPacket::annexb always starts with 00 00 00 01.
            std::vector<uint8_t> annexb;
            if (!NormalizeToAnnexB(config.codec, pkt->data, static_cast<size_t>(pkt->size),
                                   nalLengthSize, annexb)) {
                LOG_ERROR("failed to normalize packet to AnnexB (size=%dB)", pkt->size);
                av_packet_unref(pkt);
                return false;
            }

            if (isKey && (config.codec == kCodecH264 || config.codec == kCodecHevc)) {
                std::vector<uint8_t> inlinePs;
                if (ExtractParamSets(config.codec, pkt->data, static_cast<size_t>(pkt->size),
                                     nullptr, inlinePs)) {
                    // Inline parameter sets win and refresh the cache; mark
                    // the refresh for packet-level consumers.
                    const bool changed = (inlinePs != cachedParamSets);
                    cachedParamSets = std::move(inlinePs);
                    if (changed) AttachNewExtradataSideData(pkt, cachedParamSets);
                } else if (!cachedParamSets.empty()) {
                    // Prepend the cached SPS/PPS so every keyframe is
                    // self-contained (decodable without prior stream state).
                    AttachNewExtradataSideData(pkt, cachedParamSets);
                    std::vector<uint8_t> withPs;
                    withPs.reserve(cachedParamSets.size() + annexb.size());
                    withPs.insert(withPs.end(), cachedParamSets.begin(), cachedParamSets.end());
                    withPs.insert(withPs.end(), annexb.begin(), annexb.end());
                    annexb = std::move(withPs);
                }
            }

            EncodedPacket outPkt;
            outPkt.pts_us = frame.pts_us;
            if (pkt->pts != AV_NOPTS_VALUE) {
                outPkt.pts_us = av_rescale_q(pkt->pts, codecCtx->time_base, AVRational{1, 1000000});
            }
            outPkt.keyframe = isKey;
            if (isKey) {
                // CachedKeyFrame: retain the newest keyframe for NACK repair.
                cachedKeyFrame.annexb = annexb;
                cachedKeyFrame.pts_us = outPkt.pts_us;
            }
            outPkt.annexb = std::move(annexb);
            out->push_back(std::move(outPkt));
            av_packet_unref(pkt);
        }
    };

    int err = avcodec_send_frame(codecCtx, yuvFrame);
    if (err == AVERROR(EAGAIN)) {
        if (!drainPackets()) {
            if (forcedIdr) forceIdr.store(true);
            return false;
        }
        err = avcodec_send_frame(codecCtx, yuvFrame);
    }
    if (err < 0) {
        if (forcedIdr) forceIdr.store(true);
        if (err == AVERROR(EAGAIN)) {
            drainPackets();
            return !out->empty();
        }
        LOG_WARN("avcodec_send_frame failed: %d", err);
        return false;
    }

    if (!drainPackets()) {
        return false;
    }
    return true;
}

void LinuxEncoder::Impl::Close() {
    if (swsCtx) {
        sws_freeContext(swsCtx);
        swsCtx = nullptr;
    }
    swsSrcFmt = AV_PIX_FMT_NONE;
    swsSrcW = 0;
    swsSrcH = 0;
    if (pkt) av_packet_free(&pkt);
    if (yuvFrame) av_frame_free(&yuvFrame);
    if (codecCtx) avcodec_free_context(&codecCtx);
    cachedParamSets.clear();
    cachedKeyFrame = {};
    lastPts = AV_NOPTS_VALUE;
    pendingForcedPts = -1;
    forcedIdrMissCount = 0;
    consecutiveForcedIdrMisses = 0;
    forceIdr.store(true);
}

// ---------------------------------------------------------------------------
// LinuxEncoder public API
// ---------------------------------------------------------------------------

bool LinuxEncoder::Init(const Config& config) {
    Shutdown();


    impl_ = new Impl();
    impl_->config = config;

    // Candidate table with strict per-codec filtering (HostVideoEncoder
    // semantics): Config.codec 1/2/3 -> h264/hevc/av1_nvenc, probed with
    // avcodec_find_encoder_by_name.
    std::vector<EncoderCandidate> ordered;
    for (const auto& cand : kNvencCandidates) {
        if (cand.codecId == config.codec) ordered.push_back(cand);
    }
    if (ordered.empty()) {
        LOG_WARN("unknown codec=%d in Config; defaulting to H.264", config.codec);
        for (const auto& cand : kNvencCandidates) {
            if (cand.codecId == kCodecH264) ordered.push_back(cand);
        }
    }

    const int outW = std::max(256, config.width & ~1);
    const int outH = std::max(144, config.height & ~1);

    // Encoder preference (Windows HardwarePreference parity).
    // 2 = software only: skip the NVENC probe entirely.
    const bool forceSoftware = config.encoder == 2;
    if (!forceSoftware) {
        for (const auto& cand : ordered) {
            if (impl_->TryOpenCandidate(cand, outW, outH)) return true;
        }
    }

    // 1 = hardware only: do not silently degrade to CPU encoding.
    if (config.encoder == 1) {
        LOG_ERROR("encoder=hardware requested but no NVENC candidate opened (codec=%d)", config.codec);
        Shutdown();
        return false;
    }

    // Auto / software: libx264 fallback so video still flows.
    LOG_WARN("using software encoder for codec=%d (auto fallback or encoder=software); "
             "stream codec becomes H.264", config.codec);
    if (impl_->TryOpenCandidate(kSoftwareFallback, outW, outH)) return true;

    LOG_ERROR("no encoder candidate could be opened (codec=%d, %dx%d)", config.codec, outW, outH);
    Shutdown();
    return false;
}

bool LinuxEncoder::Encode(const CapturedFrame& frame, std::vector<EncodedPacket>* out) {
    if (!impl_ || !out) return false;
    return impl_->EncodeFrame(frame, out);
}

void LinuxEncoder::RequestIdr() {
    if (impl_) impl_->forceIdr.store(true);
}

void LinuxEncoder::Shutdown() {
    if (!impl_) return;
    impl_->Close();
    delete impl_;
    impl_ = nullptr;
}

}  // namespace linux_host
}  // namespace osmium
