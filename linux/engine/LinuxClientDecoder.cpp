// LinuxClientDecoder.cpp — Osmium Linux client video decode path.
//
// Straight libavcodec software decode of Annex-B H.264 / HEVC / AV1 into BGRA32
// so the Flutter side can paint frames without a platform texture plugin.
#include "LinuxClientDecoder.h"

#include "OsmiumProtocol.h"

#include <cstdio>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace osmium {
namespace linux_client {

struct LinuxClientDecoder::Impl {
    AVCodecContext* ctx = nullptr;
    AVFrame* frame = nullptr;
    SwsContext* sws = nullptr;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> bgra;
};

bool LinuxClientDecoder::Init(int codecId) {
    Shutdown();
    auto* im = new Impl();
    const AVCodecID id = codecId == 2 ? AV_CODEC_ID_HEVC
                         : codecId == 3 ? AV_CODEC_ID_AV1
                                        : AV_CODEC_ID_H264;
    const AVCodec* codec = avcodec_find_decoder(id);
    if (!codec) {
        std::fprintf(stderr, "[decoder] no libavcodec decoder for codecId=%d\n", codecId);
        delete im;
        return false;
    }
    im->ctx = avcodec_alloc_context3(codec);
    if (!im->ctx) {
        delete im;
        return false;
    }
    im->ctx->thread_count = 2;
    if (avcodec_open2(im->ctx, codec, nullptr) < 0) {
        std::fprintf(stderr, "[decoder] avcodec_open2 failed for codecId=%d\n", codecId);
        avcodec_free_context(&im->ctx);
        delete im;
        return false;
    }
    im->frame = av_frame_alloc();
    impl_ = im;
    return true;
}

bool LinuxClientDecoder::Decode(const uint8_t* annexb, size_t len, int64_t ptsUs,
                                std::vector<DecodedFrame>* out) {
    if (!impl_ || !annexb || len == 0) return false;
    if (out) out->clear();
    AVPacket* pkt = av_packet_alloc();
    if (!pkt) return false;
    if (av_new_packet(pkt, static_cast<int>(len)) < 0) {
        av_packet_free(&pkt);
        return false;
    }
    std::memcpy(pkt->data, annexb, len);
    pkt->pts = ptsUs;
    const int sent = avcodec_send_packet(impl_->ctx, pkt);
    av_packet_free(&pkt);
    if (sent < 0 && sent != AVERROR(EAGAIN)) return false;

    while (true) {
        const int rc = avcodec_receive_frame(impl_->ctx, impl_->frame);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) break;
        if (rc < 0) return false;
        AVFrame* f = impl_->frame;
        impl_->width = f->width;
        impl_->height = f->height;
        impl_->sws = sws_getCachedContext(impl_->sws, f->width, f->height,
                                          static_cast<AVPixelFormat>(f->format),
                                          f->width, f->height, AV_PIX_FMT_BGRA,
                                          SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!impl_->sws) return false;
        impl_->bgra.resize(static_cast<size_t>(f->width) * f->height * 4);
        uint8_t* dst[4] = {impl_->bgra.data(), nullptr, nullptr, nullptr};
        const int dstStride[4] = {f->width * 4, 0, 0, 0};
        sws_scale(impl_->sws, f->data, f->linesize, 0, f->height, dst, dstStride);
        if (out) {
            DecodedFrame df;
            df.bgra = impl_->bgra;
            df.width = f->width;
            df.height = f->height;
            df.pts_us = ptsUs;
            out->push_back(std::move(df));
        }
        av_frame_unref(f);
    }
    return true;
}

void LinuxClientDecoder::RequestKeyframe() {
    // Software decode recovers from the next IDR; the session layer forces one
    // by sending a VideoIdrRequest upstream.
}

void LinuxClientDecoder::Shutdown() {
    if (!impl_) return;
    if (impl_->sws) sws_freeContext(impl_->sws);
    if (impl_->frame) av_frame_free(&impl_->frame);
    if (impl_->ctx) avcodec_free_context(&impl_->ctx);
    delete impl_;
    impl_ = nullptr;
}

int LinuxClientDecoder::width() const { return impl_ ? impl_->width : 0; }
int LinuxClientDecoder::height() const { return impl_ ? impl_->height : 0; }

}  // namespace linux_client
}  // namespace osmium