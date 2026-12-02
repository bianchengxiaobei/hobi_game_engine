#include <hbn/video/video.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/pixdesc.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}

namespace hbn::video {
namespace {

constexpr int kAvioBufferSize = 64 * 1024;
constexpr int kAudioOutputSampleRate = 48000;
constexpr int kAudioOutputChannels = 2;
constexpr std::size_t kAudioQueueCapacity = 128;

std::string ffmpegError(int code) {
    std::array<char, AV_ERROR_MAX_STRING_SIZE> buffer{};
    if (av_strerror(code, buffer.data(), buffer.size()) < 0) {
        return "ffmpeg error " + std::to_string(code);
    }
    return buffer.data();
}

std::string prefixError(std::string_view prefix, int code) {
    std::string result(prefix);
    result += ": ";
    result += ffmpegError(code);
    return result;
}

std::filesystem::path pathFromUtf8(std::string_view text) {
    std::u8string utf8;
    utf8.assign(reinterpret_cast<const char8_t*>(text.data()), text.size());
    return std::filesystem::path(utf8);
}

VideoPixelFormat pixelFormatFromAv(int format) {
    switch (format) {
    case AV_PIX_FMT_YUV420P:
    case AV_PIX_FMT_YUVJ420P:
        return VideoPixelFormat::I420;
    case AV_PIX_FMT_NV12:
        return VideoPixelFormat::NV12;
    default:
        return VideoPixelFormat::Other;
    }
}

VideoColorSpace colorSpaceFromAv(AVColorSpace space) {
    switch (space) {
    case AVCOL_SPC_BT709:
        return VideoColorSpace::BT709;
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_SMPTE170M:
        return VideoColorSpace::BT601;
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        return VideoColorSpace::BT2020;
    default:
        return VideoColorSpace::Unknown;
    }
}

VideoColorRange colorRangeFromAv(AVColorRange range) {
    switch (range) {
    case AVCOL_RANGE_JPEG:
        return VideoColorRange::Full;
    case AVCOL_RANGE_MPEG:
        return VideoColorRange::Limited;
    default:
        return VideoColorRange::Unknown;
    }
}

bool hasAlphaForAv(int format) {
    const AVPixFmtDescriptor* descriptor = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(format));
    return descriptor != nullptr && (descriptor->flags & AV_PIX_FMT_FLAG_ALPHA) != 0;
}

class ByteSource {
  public:
    virtual ~ByteSource() = default;
    virtual std::uint64_t size() const noexcept = 0;
    virtual int read(std::uint8_t* data, int size) = 0;
    virtual std::int64_t seek(std::int64_t offset, int whence) = 0;
};

class FileByteSource final : public ByteSource {
  public:
    bool open(std::string_view path) {
        file_.open(pathFromUtf8(path), std::ios::binary);
        if (!file_) {
            return false;
        }
        file_.seekg(0, std::ios::end);
        if (!file_) {
            return false;
        }
        const std::streamoff end = file_.tellg();
        if (end < 0) {
            return false;
        }
        size_ = static_cast<std::uint64_t>(end);
        file_.seekg(0, std::ios::beg);
        return file_.good();
    }

    std::uint64_t size() const noexcept override { return size_; }

    int read(std::uint8_t* data, int size) override {
        if (size <= 0) {
            return 0;
        }
        file_.read(reinterpret_cast<char*>(data), size);
        const std::streamsize count = file_.gcount();
        if (count <= 0) {
            return AVERROR_EOF;
        }
        return static_cast<int>(count);
    }

    std::int64_t seek(std::int64_t offset, int whence) override {
        std::ios::seekdir direction = std::ios::beg;
        if (whence == SEEK_CUR) {
            direction = std::ios::cur;
        } else if (whence == SEEK_END) {
            direction = std::ios::end;
        }
        file_.clear();
        file_.seekg(offset, direction);
        if (!file_) {
            return AVERROR_EOF;
        }
        const std::streamoff position = file_.tellg();
        if (position < 0 || static_cast<std::uint64_t>(position) > size_) {
            return AVERROR_EOF;
        }
        return static_cast<std::int64_t>(position);
    }

  private:
    std::ifstream file_;
    std::uint64_t size_ = 0;
};

class RawByteSource final : public ByteSource {
  public:
    explicit RawByteSource(std::unique_ptr<asset::RawAssetReader> reader)
        : reader_(std::move(reader)), size_(reader_ != nullptr ? reader_->size() : 0) {}

    std::uint64_t size() const noexcept override { return size_; }

    int read(std::uint8_t* data, int size) override {
        if (size <= 0) {
            return 0;
        }
        if (position_ >= size_) {
            return AVERROR_EOF;
        }
        const std::uint64_t remaining = size_ - position_;
        const std::size_t amount = std::min<std::size_t>(static_cast<std::size_t>(size),
                                                         static_cast<std::size_t>(remaining));
        std::string error;
        if (!reader_->read(position_,
                           std::span<std::byte>(reinterpret_cast<std::byte*>(data), amount),
                           &error)) {
            return AVERROR(EIO);
        }
        position_ += amount;
        return static_cast<int>(amount);
    }

    std::int64_t seek(std::int64_t offset, int whence) override {
        std::int64_t target = offset;
        if (whence == SEEK_CUR) {
            target += static_cast<std::int64_t>(position_);
        } else if (whence == SEEK_END) {
            target += static_cast<std::int64_t>(size_);
        } else if (whence != SEEK_SET) {
            return AVERROR(EINVAL);
        }
        if (target < 0 || static_cast<std::uint64_t>(target) > size_) {
            return AVERROR_EOF;
        }
        position_ = static_cast<std::uint64_t>(target);
        return target;
    }

  private:
    std::unique_ptr<asset::RawAssetReader> reader_;
    std::uint64_t size_ = 0;
    std::uint64_t position_ = 0;
};

struct AvioHolder {
    std::unique_ptr<ByteSource> source;
    AVIOContext* context = nullptr;

    ~AvioHolder() {
        if (context != nullptr) {
            av_freep(&context->buffer);
            avio_context_free(&context);
        }
    }

    bool open(std::unique_ptr<ByteSource> nextSource) {
        source = std::move(nextSource);
        auto* buffer = static_cast<unsigned char*>(av_malloc(kAvioBufferSize));
        if (buffer == nullptr) {
            return false;
        }
        context = avio_alloc_context(buffer, kAvioBufferSize, 0, this, readPacket, nullptr, seek);
        if (context == nullptr) {
            av_free(buffer);
            return false;
        }
        return true;
    }

    static int readPacket(void* opaque, std::uint8_t* buffer, int size) {
        auto* self = static_cast<AvioHolder*>(opaque);
        return self != nullptr && self->source != nullptr ? self->source->read(buffer, size)
                                                          : AVERROR_EOF;
    }

    static std::int64_t seek(void* opaque, std::int64_t offset, int whence) {
        auto* self = static_cast<AvioHolder*>(opaque);
        if (self == nullptr || self->source == nullptr) {
            return AVERROR_EOF;
        }
        if (whence == AVSEEK_SIZE) {
            return static_cast<std::int64_t>(self->source->size());
        }
        return self->source->seek(offset, whence);
    }
};

bool copyPlane(const AVFrame& frame, int index, std::size_t rowBytes, std::size_t rows,
               std::uint32_t& strideOut, std::vector<std::uint8_t>& out, std::string* error) {
    const std::uint8_t* source = frame.data[index];
    const int stride = frame.linesize[index];
    if (source == nullptr || stride == 0 || rowBytes > static_cast<std::size_t>(std::abs(stride))) {
        if (error != nullptr) {
            *error = "decoded frame has an invalid plane layout";
        }
        return false;
    }
    const std::size_t absoluteStride = static_cast<std::size_t>(std::abs(stride));
    if (absoluteStride > std::numeric_limits<std::uint32_t>::max()) {
        if (error != nullptr) {
            *error = "decoded frame stride is too large";
        }
        return false;
    }
    if (stride < 0) {
        source += static_cast<std::ptrdiff_t>(rows - 1) * stride;
    }
    out.resize(absoluteStride * rows);
    for (std::size_t row = 0; row < rows; ++row) {
        const std::ptrdiff_t rowOffset = stride < 0
                                             ? static_cast<std::ptrdiff_t>(row * absoluteStride)
                                             : static_cast<std::ptrdiff_t>(row) * stride;
        std::memcpy(out.data() + row * absoluteStride, source + rowOffset, rowBytes);
    }
    strideOut = static_cast<std::uint32_t>(absoluteStride);
    return true;
}

bool convertFrame(const AVFrame& source, AVRational timeBase, double fallbackPts,
                  VideoFrame& target, std::string* error) {
    const VideoPixelFormat format = pixelFormatFromAv(source.format);
    if (format == VideoPixelFormat::Other || source.width <= 0 || source.height <= 0) {
        if (error != nullptr) {
            *error = "unsupported decoded pixel format";
        }
        return false;
    }

    target.width = static_cast<std::uint32_t>(source.width);
    target.height = static_cast<std::uint32_t>(source.height);
    target.format = format;
    target.planes[0].clear();
    target.planes[1].clear();
    target.planes[2].clear();
    target.strides = {};
    target.ptsSeconds = fallbackPts;
    if (source.pts != AV_NOPTS_VALUE) {
        target.ptsSeconds = static_cast<double>(source.pts) * av_q2d(timeBase);
    }

    const std::size_t width = static_cast<std::size_t>(source.width);
    const std::size_t height = static_cast<std::size_t>(source.height);
    const std::size_t chromaWidth = (width + 1) / 2;
    const std::size_t chromaHeight = (height + 1) / 2;
    if (!copyPlane(source, 0, width, height, target.strides[0], target.planes[0], error)) {
        return false;
    }
    if (format == VideoPixelFormat::NV12) {
        return copyPlane(source, 1, width, chromaHeight, target.strides[1], target.planes[1],
                         error);
    }
    if (!copyPlane(source, 1, chromaWidth, chromaHeight, target.strides[1], target.planes[1],
                   error)) {
        return false;
    }
    return copyPlane(source, 2, chromaWidth, chromaHeight, target.strides[2], target.planes[2],
                     error);
}

} // namespace

struct VideoDecoder::Impl {
    std::unique_ptr<AvioHolder> avio;
    AVFormatContext* format = nullptr;
    AVCodecContext* codec = nullptr;
    AVCodecContext* audioCodec = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    AVFrame* audioFrame = nullptr;
    SwrContext* swr = nullptr;
    AVRational timeBase{1, 1};
    AVRational audioTimeBase{1, 1};
    int videoStream = -1;
    int audioStream = -1;
    VideoClipProbe clipProbe{};
    std::deque<VideoAudioFrame> audioQueue;
    bool open = false;
    bool inputEnded = false;
    bool flushSent = false;
    bool audioFlushSent = false;
    bool havePacket = false;
    bool finished = false;
    double lastPts = 0.0;
    double lastAudioPts = 0.0;

    ~Impl() { close(); }

    void close() noexcept {
        if (format != nullptr) {
            avformat_close_input(&format);
        }
        if (codec != nullptr) {
            avcodec_free_context(&codec);
        }
        if (audioCodec != nullptr) {
            avcodec_free_context(&audioCodec);
        }
        if (packet != nullptr) {
            av_packet_free(&packet);
        }
        if (frame != nullptr) {
            av_frame_free(&frame);
        }
        if (audioFrame != nullptr) {
            av_frame_free(&audioFrame);
        }
        if (swr != nullptr) {
            swr_free(&swr);
        }
        audioQueue.clear();
        avio.reset();
        timeBase = AVRational{1, 1};
        audioTimeBase = AVRational{1, 1};
        videoStream = -1;
        audioStream = -1;
        clipProbe = VideoClipProbe{};
        open = false;
        inputEnded = false;
        flushSent = false;
        audioFlushSent = false;
        havePacket = false;
        finished = false;
        lastPts = 0.0;
        lastAudioPts = 0.0;
    }

    bool configureAudio(const AVStream& stream, std::string* error) {
        const AVCodec* decoder = avcodec_find_decoder(stream.codecpar->codec_id);
        if (decoder == nullptr) {
            if (error != nullptr) {
                *error = "Opus decoder is unavailable";
            }
            return false;
        }
        audioCodec = avcodec_alloc_context3(decoder);
        if (audioCodec == nullptr) {
            if (error != nullptr) {
                *error = "failed to allocate Opus decoder";
            }
            return false;
        }
        int result = avcodec_parameters_to_context(audioCodec, stream.codecpar);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot initialize Opus decoder", result);
            }
            return false;
        }
        result = avcodec_open2(audioCodec, decoder, nullptr);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot open Opus decoder", result);
            }
            return false;
        }
        audioFrame = av_frame_alloc();
        if (audioFrame == nullptr) {
            if (error != nullptr) {
                *error = "failed to allocate Opus frame";
            }
            return false;
        }

        AVChannelLayout outputLayout = AV_CHANNEL_LAYOUT_STEREO;
        result = swr_alloc_set_opts2(&swr, &outputLayout, AV_SAMPLE_FMT_FLT, kAudioOutputSampleRate,
                                     &audioCodec->ch_layout, audioCodec->sample_fmt,
                                     audioCodec->sample_rate, 0, nullptr);
        if (result < 0 || swr == nullptr) {
            if (error != nullptr) {
                *error = prefixError("cannot configure Opus resampler", result);
            }
            return false;
        }
        result = swr_init(swr);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot initialize Opus resampler", result);
            }
            return false;
        }

        audioStream = stream.index;
        audioTimeBase = stream.time_base;
        return true;
    }

    void resetAudio() noexcept {
        audioQueue.clear();
        lastAudioPts = 0.0;
        audioFlushSent = false;
    }

    bool convertAudio(const AVFrame& source, std::string* error) {
        if (swr == nullptr) {
            return true;
        }
        const int capacity = swr_get_out_samples(swr, source.nb_samples);
        if (capacity <= 0) {
            if (error != nullptr) {
                *error = "cannot size Opus resampler output";
            }
            return false;
        }
        std::vector<float> samples(static_cast<std::size_t>(capacity) * kAudioOutputChannels);
        std::uint8_t* output[1] = {reinterpret_cast<std::uint8_t*>(samples.data())};
        const std::uint8_t* const* input =
            reinterpret_cast<const std::uint8_t* const*>(source.extended_data);
        const int converted = swr_convert(
            swr, output, capacity, const_cast<const std::uint8_t**>(input), source.nb_samples);
        if (converted < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot resample Opus audio", converted);
            }
            return false;
        }
        if (converted == 0) {
            return true;
        }
        samples.resize(static_cast<std::size_t>(converted) * kAudioOutputChannels);

        VideoAudioFrame outputFrame;
        outputFrame.ptsSeconds = std::max(0.0, lastAudioPts);
        if (source.pts != AV_NOPTS_VALUE) {
            outputFrame.ptsSeconds =
                std::max(0.0, static_cast<double>(source.pts) * av_q2d(audioTimeBase));
        }
        outputFrame.sampleRate = kAudioOutputSampleRate;
        outputFrame.channels = kAudioOutputChannels;
        lastAudioPts = outputFrame.ptsSeconds +
                       static_cast<double>(converted) / static_cast<double>(kAudioOutputSampleRate);
        outputFrame.samples = std::move(samples);
        if (audioQueue.size() >= kAudioQueueCapacity) {
            if (error != nullptr) {
                *error = "video audio queue is full";
            }
            return false;
        }
        audioQueue.push_back(std::move(outputFrame));
        return true;
    }

    bool receiveAudio(std::string* error) {
        if (audioCodec == nullptr) {
            return true;
        }
        for (;;) {
            const int result = avcodec_receive_frame(audioCodec, audioFrame);
            if (result == 0) {
                if (!convertAudio(*audioFrame, error)) {
                    av_frame_unref(audioFrame);
                    return false;
                }
                av_frame_unref(audioFrame);
                continue;
            }
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
                return true;
            }
            if (error != nullptr) {
                *error = prefixError("cannot decode Opus audio", result);
            }
            return false;
        }
    }

    bool submitAudioPacket(const AVPacket& audioPacket, std::string* error) {
        if (audioCodec == nullptr) {
            return true;
        }
        for (;;) {
            const int result = avcodec_send_packet(audioCodec, &audioPacket);
            if (result == 0) {
                break;
            }
            if (result == AVERROR(EAGAIN)) {
                if (!receiveAudio(error)) {
                    return false;
                }
                continue;
            }
            if (error != nullptr) {
                *error = prefixError("cannot submit Opus packet", result);
            }
            return false;
        }
        return receiveAudio(error);
    }

    bool flushAudio(std::string* error) {
        if (audioCodec == nullptr || audioFlushSent) {
            return true;
        }
        audioFlushSent = true;
        for (;;) {
            const int result = avcodec_send_packet(audioCodec, nullptr);
            if (result == 0 || result == AVERROR_EOF) {
                break;
            }
            if (result == AVERROR(EAGAIN)) {
                if (!receiveAudio(error)) {
                    return false;
                }
                continue;
            }
            if (error != nullptr) {
                *error = prefixError("cannot flush Opus decoder", result);
            }
            return false;
        }
        return receiveAudio(error);
    }

    void drainAudio(std::vector<VideoAudioFrame>& output) {
        while (!audioQueue.empty()) {
            output.push_back(std::move(audioQueue.front()));
            audioQueue.pop_front();
        }
    }

    bool openCommon(std::unique_ptr<ByteSource> source, std::string* error) {
        close();
        avio = std::make_unique<AvioHolder>();
        if (!avio->open(std::move(source))) {
            if (error != nullptr) {
                *error = "failed to allocate ffmpeg IO context";
            }
            close();
            return false;
        }

        format = avformat_alloc_context();
        if (format == nullptr) {
            if (error != nullptr) {
                *error = "failed to allocate ffmpeg format context";
            }
            close();
            return false;
        }
        format->pb = avio->context;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;

        int result = avformat_open_input(&format, nullptr, nullptr, nullptr);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot open video container", result);
            }
            close();
            return false;
        }

        result = avformat_find_stream_info(format, nullptr);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot read video stream info", result);
            }
            close();
            return false;
        }

        const char* container = format->iformat != nullptr ? format->iformat->name : "";
        if (container == nullptr || (std::strstr(container, "matroska") == nullptr &&
                                     std::strstr(container, "webm") == nullptr)) {
            if (error != nullptr) {
                *error = std::string("unsupported video container: ") +
                         (container != nullptr ? container : "");
            }
            close();
            return false;
        }

        AVStream* video = nullptr;
        AVStream* audio = nullptr;
        for (unsigned int index = 0; index < format->nb_streams; ++index) {
            AVStream* stream = format->streams[index];
            if (stream == nullptr || stream->codecpar == nullptr) {
                continue;
            }
            if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && video == nullptr) {
                video = stream;
            } else if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && audio == nullptr) {
                audio = stream;
            }
        }
        if (video == nullptr || video->codecpar == nullptr) {
            if (error != nullptr) {
                *error = "video stream is missing";
            }
            close();
            return false;
        }
        if (video->codecpar->codec_id != AV_CODEC_ID_VP9) {
            if (error != nullptr) {
                *error = std::string("unsupported video codec: ") +
                         avcodec_get_name(video->codecpar->codec_id) + " (only VP9 is allowed)";
            }
            close();
            return false;
        }
        if (audio != nullptr && audio->codecpar != nullptr &&
            audio->codecpar->codec_id != AV_CODEC_ID_OPUS) {
            if (error != nullptr) {
                *error = std::string("unsupported audio codec: ") +
                         avcodec_get_name(audio->codecpar->codec_id) + " (only Opus is allowed)";
            }
            close();
            return false;
        }

        const AVCodec* decoder = avcodec_find_decoder(video->codecpar->codec_id);
        if (decoder == nullptr) {
            if (error != nullptr) {
                *error = "VP9 decoder is unavailable";
            }
            close();
            return false;
        }
        codec = avcodec_alloc_context3(decoder);
        if (codec == nullptr) {
            if (error != nullptr) {
                *error = "failed to allocate VP9 decoder";
            }
            close();
            return false;
        }
        result = avcodec_parameters_to_context(codec, video->codecpar);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot initialize VP9 decoder", result);
            }
            close();
            return false;
        }
        result = avcodec_open2(codec, decoder, nullptr);
        if (result < 0) {
            if (error != nullptr) {
                *error = prefixError("cannot open VP9 decoder", result);
            }
            close();
            return false;
        }

        packet = av_packet_alloc();
        frame = av_frame_alloc();
        if (packet == nullptr || frame == nullptr) {
            if (error != nullptr) {
                *error = "failed to allocate ffmpeg decode buffers";
            }
            close();
            return false;
        }
        if (audio != nullptr && !configureAudio(*audio, error)) {
            close();
            return false;
        }

        videoStream = video->index;
        timeBase = video->time_base;
        clipProbe.container = container;
        clipProbe.width = static_cast<std::uint32_t>(video->codecpar->width);
        clipProbe.height = static_cast<std::uint32_t>(video->codecpar->height);
        clipProbe.pixelFormat = pixelFormatFromAv(video->codecpar->format);
        clipProbe.hasAlpha = hasAlphaForAv(video->codecpar->format);
        clipProbe.colorSpace = colorSpaceFromAv(video->codecpar->color_space);
        clipProbe.colorRange = colorRangeFromAv(video->codecpar->color_range);
        clipProbe.videoCodec = avcodec_get_name(video->codecpar->codec_id);
        const AVRational frameRate = av_guess_frame_rate(format, video, nullptr);
        if (frameRate.num > 0 && frameRate.den > 0) {
            clipProbe.frameRate = av_q2d(frameRate);
        }
        if (format->duration != AV_NOPTS_VALUE && format->duration > 0) {
            clipProbe.durationSeconds =
                static_cast<double>(format->duration) / static_cast<double>(AV_TIME_BASE);
        } else if (video->duration != AV_NOPTS_VALUE && video->duration > 0) {
            clipProbe.durationSeconds =
                static_cast<double>(video->duration) * av_q2d(video->time_base);
        }
        if (audio != nullptr && audio->codecpar != nullptr) {
            clipProbe.hasAudio = true;
            clipProbe.audioCodec = avcodec_get_name(audio->codecpar->codec_id);
            clipProbe.audioSampleRate = static_cast<std::uint32_t>(audio->codecpar->sample_rate);
            clipProbe.audioChannels =
                static_cast<std::uint16_t>(audio->codecpar->ch_layout.nb_channels);
        }

        open = true;
        return true;
    }
};

VideoDecoder::VideoDecoder() : impl_(std::make_unique<Impl>()) {}

VideoDecoder::~VideoDecoder() = default;

bool VideoDecoder::openFile(std::string_view path, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    impl_->close();
    if (path.empty()) {
        if (error != nullptr) {
            *error = "video path is empty";
        }
        return false;
    }
    auto source = std::make_unique<FileByteSource>();
    if (!source->open(path)) {
        if (error != nullptr) {
            *error = "cannot open video file: " + std::string(path);
        }
        return false;
    }
    return impl_->openCommon(std::move(source), error);
}

bool VideoDecoder::openAsset(asset::AssetService& assets, std::string_view location,
                             std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    impl_->close();
    std::string assetError;
    auto reader = assets.openRaw(location, &assetError);
    if (reader == nullptr || !reader->valid()) {
        if (error != nullptr) {
            *error = !assetError.empty() ? assetError
                                         : "cannot open video asset: " + std::string(location);
        }
        return false;
    }
    if (reader->size() == 0) {
        if (error != nullptr) {
            *error = "video asset is empty: " + std::string(location);
        }
        return false;
    }
    return impl_->openCommon(std::make_unique<RawByteSource>(std::move(reader)), error);
}

void VideoDecoder::close() noexcept { impl_->close(); }

bool VideoDecoder::isOpen() const noexcept { return impl_->open; }

const VideoClipProbe& VideoDecoder::probe() const noexcept { return impl_->clipProbe; }

VideoDecodeStatus VideoDecoder::decodeNext(VideoFramePtr& frame, std::string* error) {
    std::vector<VideoAudioFrame> ignoredAudio;
    return decodeNext(frame, ignoredAudio, error);
}

VideoDecodeStatus VideoDecoder::decodeNext(VideoFramePtr& frame,
                                           std::vector<VideoAudioFrame>& audio,
                                           std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    frame.reset();
    audio.clear();
    if (!impl_->open) {
        if (error != nullptr) {
            *error = "decoder is not open";
        }
        return VideoDecodeStatus::Error;
    }
    impl_->drainAudio(audio);

    for (;;) {
        const int receive = avcodec_receive_frame(impl_->codec, impl_->frame);
        if (receive == 0) {
            auto output = std::make_shared<VideoFrame>();
            const double fallback = impl_->lastPts;
            if (!convertFrame(*impl_->frame, impl_->timeBase, fallback, *output, error)) {
                av_frame_unref(impl_->frame);
                return VideoDecodeStatus::Error;
            }
            impl_->lastPts = output->ptsSeconds;
            av_frame_unref(impl_->frame);
            impl_->drainAudio(audio);
            frame = std::move(output);
            return VideoDecodeStatus::Frame;
        }
        if (receive == AVERROR_EOF) {
            impl_->finished = true;
            impl_->drainAudio(audio);
            return VideoDecodeStatus::EndOfStream;
        }
        if (receive != AVERROR(EAGAIN)) {
            if (error != nullptr) {
                *error = prefixError("cannot decode video frame", receive);
            }
            return VideoDecodeStatus::Error;
        }

        if (impl_->inputEnded) {
            if (!impl_->audioFlushSent && !impl_->flushAudio(error)) {
                return VideoDecodeStatus::Error;
            }
            if (!impl_->flushSent) {
                const int flush = avcodec_send_packet(impl_->codec, nullptr);
                if (flush == 0) {
                    impl_->flushSent = true;
                    continue;
                }
                if (flush == AVERROR(EAGAIN)) {
                    continue;
                }
                if (error != nullptr) {
                    *error = prefixError("cannot flush video decoder", flush);
                }
                return VideoDecodeStatus::Error;
            }
            impl_->finished = true;
            impl_->drainAudio(audio);
            return VideoDecodeStatus::EndOfStream;
        }

        if (!impl_->havePacket) {
            const int read = av_read_frame(impl_->format, impl_->packet);
            if (read == AVERROR_EOF) {
                impl_->inputEnded = true;
                continue;
            }
            if (read < 0) {
                if (error != nullptr) {
                    *error = prefixError("cannot read video packet", read);
                }
                return VideoDecodeStatus::Error;
            }
            if (impl_->packet->stream_index == impl_->audioStream) {
                const bool decoded = impl_->submitAudioPacket(*impl_->packet, error);
                av_packet_unref(impl_->packet);
                if (!decoded) {
                    return VideoDecodeStatus::Error;
                }
                continue;
            }
            if (impl_->packet->stream_index != impl_->videoStream) {
                av_packet_unref(impl_->packet);
                continue;
            }
            impl_->havePacket = true;
        }

        const int send = avcodec_send_packet(impl_->codec, impl_->packet);
        if (send == 0) {
            impl_->havePacket = false;
            av_packet_unref(impl_->packet);
            continue;
        }
        if (send == AVERROR(EAGAIN)) {
            continue;
        }
        if (error != nullptr) {
            *error = prefixError("cannot submit video packet", send);
        }
        return VideoDecodeStatus::Error;
    }
}
bool VideoDecoder::seek(double seconds, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!impl_->open) {
        if (error != nullptr) {
            *error = "decoder is not open";
        }
        return false;
    }
    if (!std::isfinite(seconds) || seconds < 0.0) {
        if (error != nullptr) {
            *error = "video seek time must be finite and non-negative";
        }
        return false;
    }
    if (impl_->clipProbe.durationSeconds > 0.0) {
        seconds = std::min(seconds, impl_->clipProbe.durationSeconds);
    }
    const std::int64_t timestamp = av_rescale_q(static_cast<std::int64_t>(seconds * AV_TIME_BASE),
                                                AV_TIME_BASE_Q, impl_->timeBase);
    const int result = avformat_seek_file(
        impl_->format, impl_->videoStream, std::numeric_limits<std::int64_t>::min(), timestamp,
        std::numeric_limits<std::int64_t>::max(), AVSEEK_FLAG_BACKWARD);
    if (result < 0) {
        if (error != nullptr) {
            *error = prefixError("cannot seek video", result);
        }
        return false;
    }
    avcodec_flush_buffers(impl_->codec);
    if (impl_->audioCodec != nullptr) {
        avcodec_flush_buffers(impl_->audioCodec);
        impl_->audioFlushSent = false;
        impl_->audioQueue.clear();
        impl_->lastAudioPts = seconds;
        if (impl_->swr != nullptr) {
            swr_close(impl_->swr);
            const int reset = swr_init(impl_->swr);
            if (reset < 0) {
                if (error != nullptr) {
                    *error = prefixError("cannot reset Opus resampler", reset);
                }
                return false;
            }
        }
    }
    impl_->inputEnded = false;
    impl_->flushSent = false;
    impl_->havePacket = false;
    impl_->finished = false;
    impl_->lastPts = seconds;
    av_packet_unref(impl_->packet);
    return true;
}

double VideoDecoder::time() const noexcept { return impl_->lastPts; }

bool VideoDecoder::finished() const noexcept { return impl_->finished; }

bool probeVideoClip(std::string_view path, VideoClipProbe& probe, std::string* error) {
    VideoDecoder decoder;
    if (!decoder.openFile(path, error)) {
        return false;
    }
    probe = decoder.probe();
    return true;
}

bool probeVideoClip(asset::AssetService& assets, std::string_view location, VideoClipProbe& probe,
                    std::string* error) {
    VideoDecoder decoder;
    if (!decoder.openAsset(assets, location, error)) {
        return false;
    }
    probe = decoder.probe();
    return true;
}

} // namespace hbn::video
