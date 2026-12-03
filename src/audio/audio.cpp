#include <hbn/audio/audio.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/timeline/timeline.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_HAS_OPENAL)
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#endif

#define STB_VORBIS_HEADER_ONLY
#include "../../third_party/stb/stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY

namespace hbn::audio {
namespace {

std::uint16_t read16(const std::span<const std::byte> bytes, const std::size_t offset) {
    return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
           static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset + 1]) << 8);
}

std::uint32_t read32(const std::span<const std::byte> bytes, const std::size_t offset) {
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 2])) << 16) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + 3])) << 24);
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

constexpr std::size_t kAudioBusCount = 4;

std::size_t busIndex(const AudioBus bus) noexcept {
    const auto index = static_cast<std::size_t>(bus);
    return index < kAudioBusCount ? index : static_cast<std::size_t>(AudioBus::Sfx);
}

struct WavFormat {
    std::uint16_t encoding = 0;
    std::uint16_t channels = 0;
    std::uint16_t bits = 0;
    std::uint32_t sampleRate = 0;
    std::size_t dataOffset = 0;
    std::size_t dataBytes = 0;

    std::size_t bytesPerSample() const noexcept { return bits / 8U; }
    std::size_t bytesPerFrame() const noexcept { return bytesPerSample() * channels; }
};

bool parseWav(const std::span<const std::byte> bytes, WavFormat& format, std::string* error) {
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        return fail(error, "audio clip is not a RIFF/WAVE file");
    }

    std::size_t offset = 12;
    while (offset + 8 <= bytes.size()) {
        const std::uint32_t size = read32(bytes, offset + 4);
        const std::size_t payload = offset + 8;
        if (size > bytes.size() - payload) {
            return fail(error, "audio clip has a truncated WAV chunk");
        }
        if (std::memcmp(bytes.data() + offset, "fmt ", 4) == 0 && size >= 16) {
            format.encoding = read16(bytes, payload);
            format.channels = read16(bytes, payload + 2);
            format.sampleRate = read32(bytes, payload + 4);
            format.bits = read16(bytes, payload + 14);
        } else if (std::memcmp(bytes.data() + offset, "data", 4) == 0) {
            format.dataOffset = payload;
            format.dataBytes = size;
        }
        offset = payload + size + (size & 1U);
    }

    if (format.channels == 0 || format.sampleRate == 0 || format.dataBytes == 0) {
        return fail(error, "audio clip has no usable WAV format/data");
    }
    if (format.encoding == 1 && format.bits != 8 && format.bits != 16 && format.bits != 24 &&
        format.bits != 32) {
        return fail(error, "unsupported PCM WAV bit depth");
    }
    if (format.encoding != 1 && !(format.encoding == 3 && format.bits == 32)) {
        return fail(error, "unsupported WAV encoding");
    }
    if (format.bytesPerSample() == 0 || format.dataBytes % format.bytesPerFrame() != 0) {
        return fail(error, "audio clip has a malformed WAV data chunk");
    }
    return true;
}

bool decodeWavSamples(const std::span<const std::byte> data, const WavFormat& format,
                      std::vector<float>& samples, std::string* error) {
    if (format.bytesPerSample() == 0 || data.size() % format.bytesPerFrame() != 0) {
        return fail(error, "audio clip has a malformed WAV data chunk");
    }
    samples.resize(data.size() / format.bytesPerSample());
    for (std::size_t index = 0; index < samples.size(); ++index) {
        const std::size_t base = index * format.bytesPerSample();
        if (format.encoding == 3) {
            float value = 0.0f;
            std::memcpy(&value, data.data() + base, sizeof(value));
            samples[index] = value;
        } else if (format.bits == 8) {
            samples[index] =
                (static_cast<float>(std::to_integer<std::uint8_t>(data[base])) - 128.0f) / 128.0f;
        } else if (format.bits == 16) {
            const auto value = static_cast<std::int16_t>(
                static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[base])) |
                static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(data[base + 1])) << 8);
            samples[index] = static_cast<float>(value) / 32768.0f;
        } else if (format.bits == 24) {
            const auto value = static_cast<std::int32_t>(
                static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[base])) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[base + 1])) << 8) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[base + 2])) << 16));
            const std::int32_t signedValue = (value & 0x800000) != 0 ? value | ~0xffffff : value;
            samples[index] = static_cast<float>(signedValue) / 8388608.0f;
        } else {
            const auto value = static_cast<std::int32_t>(read32(data, base));
            samples[index] = static_cast<float>(value) / 2147483648.0f;
        }
    }
    return true;
}

bool decodeWav(const std::span<const std::byte> bytes, std::vector<float>& samples,
               std::uint32_t& sampleRate, std::uint16_t& channels, std::string* error) {
    samples.clear();
    WavFormat format;
    if (!parseWav(bytes, format, error)) {
        return false;
    }
    sampleRate = format.sampleRate;
    channels = format.channels;
    return decodeWavSamples(bytes.subspan(format.dataOffset, format.dataBytes), format, samples,
                            error);
}

std::filesystem::path pathFromUtf8(const std::string_view value) {
    const auto* begin = reinterpret_cast<const char8_t*>(value.data());
    return std::filesystem::path(std::u8string(begin, begin + value.size()));
}

class AudioStream {
  public:
    virtual ~AudioStream() = default;

    virtual bool readFrames(std::vector<float>& samples, std::size_t maxFrames,
                            std::string* error) = 0;
    virtual void rewind() noexcept = 0;
    virtual std::size_t totalFrames() const noexcept = 0;
    virtual double duration() const noexcept = 0;
    virtual std::uint32_t sampleRate() const noexcept = 0;
    virtual std::uint16_t channels() const noexcept = 0;

    AudioStreamKind kind = AudioStreamKind::Clip;
    std::string source;
    bool loop = false;
    bool endReached = false;
};

class WavStream final : public AudioStream {
  public:
    bool openFile(const std::string_view path, std::string* error) {
        file_.open(pathFromUtf8(path), std::ios::binary);
        if (!file_) {
            return fail(error, "audio stream could not open file");
        }
        file_.seekg(0, std::ios::end);
        const std::streamoff end = file_.tellg();
        if (end < 12) {
            return fail(error, "audio stream is not a RIFF/WAVE file");
        }
        file_.seekg(0, std::ios::beg);

        std::array<std::byte, 12> riff{};
        if (!read(riff)) {
            return fail(error, "audio stream has a truncated RIFF header");
        }
        if (std::memcmp(riff.data(), "RIFF", 4) != 0 ||
            std::memcmp(riff.data() + 8, "WAVE", 4) != 0) {
            return fail(error, "audio stream is not a RIFF/WAVE file");
        }

        WavFormat parsed;
        const std::uint64_t fileSize = static_cast<std::uint64_t>(end);
        std::uint64_t offset = 12;
        std::array<std::byte, 16> formatBytes{};
        while (offset + 8 <= fileSize) {
            std::array<std::byte, 8> header{};
            file_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
            if (!read(header)) {
                return fail(error, "audio stream has a truncated WAV chunk");
            }
            const std::uint32_t size = read32(header, 4);
            const std::uint64_t payload = offset + 8;
            if (size > fileSize - payload) {
                return fail(error, "audio stream has a truncated WAV chunk");
            }
            if (std::memcmp(header.data(), "fmt ", 4) == 0 && size >= 16) {
                formatBytes.fill(std::byte{0});
                file_.seekg(static_cast<std::streamoff>(payload), std::ios::beg);
                if (!read(std::span<std::byte>(formatBytes.data(), 16))) {
                    return fail(error, "audio stream has a truncated WAV format");
                }
                parsed.encoding = read16(formatBytes, 0);
                parsed.channels = read16(formatBytes, 2);
                parsed.sampleRate = read32(formatBytes, 4);
                parsed.bits = read16(formatBytes, 14);
            } else if (std::memcmp(header.data(), "data", 4) == 0) {
                parsed.dataOffset = static_cast<std::size_t>(payload);
                parsed.dataBytes = size;
            }
            offset = payload + size + (size & 1U);
        }
        if (parsed.channels == 0 || parsed.sampleRate == 0 || parsed.dataBytes == 0) {
            return fail(error, "audio stream has no usable WAV format/data");
        }
        if (parsed.encoding != 1 && !(parsed.encoding == 3 && parsed.bits == 32)) {
            return fail(error, "unsupported WAV encoding");
        }
        if (parsed.encoding == 1 && parsed.bits != 8 && parsed.bits != 16 && parsed.bits != 24 &&
            parsed.bits != 32) {
            return fail(error, "unsupported PCM WAV bit depth");
        }
        if (parsed.bytesPerSample() == 0 || parsed.dataBytes % parsed.bytesPerFrame() != 0) {
            return fail(error, "audio stream has a malformed WAV data chunk");
        }
        format_ = parsed;
        kind = AudioStreamKind::File;
        source = std::string(path);
        cursor_ = 0;
        endReached = false;
        return true;
    }

    bool openMemory(const AudioStreamKind streamKind, const std::string_view name,
                    std::vector<std::byte> bytes, std::string* error) {
        memory_ = std::move(bytes);
        WavFormat parsed;
        if (!parseWav(std::span<const std::byte>(memory_.data(), memory_.size()), parsed, error)) {
            return false;
        }
        format_ = parsed;
        kind = streamKind;
        source = std::string(name);
        cursor_ = 0;
        endReached = false;
        return true;
    }

    bool openAsset(std::unique_ptr<asset::RawAssetReader> reader, const std::string_view name,
                   std::string* error) {
        if (!reader || !reader->valid()) {
            return fail(error, "audio stream has no raw asset reader");
        }
        const std::uint64_t fileSize = reader->size();
        if (fileSize < 12 || fileSize > std::numeric_limits<std::size_t>::max()) {
            return fail(error, "audio stream is not a RIFF/WAVE file");
        }

        std::array<std::byte, 12> riff{};
        if (!reader->read(0, std::span<std::byte>(riff.data(), riff.size()), error)) {
            return false;
        }
        if (std::memcmp(riff.data(), "RIFF", 4) != 0 ||
            std::memcmp(riff.data() + 8, "WAVE", 4) != 0) {
            return fail(error, "audio stream is not a RIFF/WAVE file");
        }

        WavFormat parsed;
        std::uint64_t offset = 12;
        std::array<std::byte, 16> formatBytes{};
        while (offset + 8 <= fileSize) {
            std::array<std::byte, 8> header{};
            if (!reader->read(offset, std::span<std::byte>(header.data(), header.size()), error)) {
                return false;
            }
            const std::uint32_t chunkSize = read32(header, 4);
            const std::uint64_t payload = offset + 8;
            if (chunkSize > fileSize - payload) {
                return fail(error, "audio stream has a truncated WAV chunk");
            }
            if (std::memcmp(header.data(), "fmt ", 4) == 0 && chunkSize >= 16) {
                formatBytes.fill(std::byte{0});
                if (!reader->read(payload, std::span<std::byte>(formatBytes.data(), 16), error)) {
                    return false;
                }
                parsed.encoding = read16(formatBytes, 0);
                parsed.channels = read16(formatBytes, 2);
                parsed.sampleRate = read32(formatBytes, 4);
                parsed.bits = read16(formatBytes, 14);
            } else if (std::memcmp(header.data(), "data", 4) == 0) {
                parsed.dataOffset = static_cast<std::size_t>(payload);
                parsed.dataBytes = chunkSize;
            }
            offset = payload + chunkSize + (chunkSize & 1U);
        }
        if (parsed.channels == 0 || parsed.sampleRate == 0 || parsed.dataBytes == 0) {
            return fail(error, "audio stream has no usable WAV format/data");
        }
        if (parsed.encoding != 1 && !(parsed.encoding == 3 && parsed.bits == 32)) {
            return fail(error, "unsupported WAV encoding");
        }
        if (parsed.encoding == 1 && parsed.bits != 8 && parsed.bits != 16 && parsed.bits != 24 &&
            parsed.bits != 32) {
            return fail(error, "unsupported PCM WAV bit depth");
        }
        if (parsed.bytesPerSample() == 0 || parsed.dataBytes % parsed.bytesPerFrame() != 0) {
            return fail(error, "audio stream has a malformed WAV data chunk");
        }
        asset_ = std::move(reader);
        format_ = parsed;
        kind = AudioStreamKind::Asset;
        source = std::string(name);
        cursor_ = 0;
        endReached = false;
        return true;
    }

    bool readFrames(std::vector<float>& samples, const std::size_t maxFrames,
                    std::string* error) override {
        samples.clear();
        if (kind == AudioStreamKind::Clip || maxFrames == 0) {
            return false;
        }
        if (cursor_ >= format_.dataBytes) {
            if (!loop) {
                endReached = true;
                return false;
            }
            cursor_ = 0;
        }
        const std::size_t availableFrames = (format_.dataBytes - cursor_) / format_.bytesPerFrame();
        const std::size_t frames = std::min(maxFrames, availableFrames);
        if (frames == 0) {
            endReached = true;
            return false;
        }
        const std::size_t byteCount = frames * format_.bytesPerFrame();
        std::vector<std::byte> raw(byteCount);
        if (kind == AudioStreamKind::File) {
            file_.seekg(static_cast<std::streamoff>(format_.dataOffset + cursor_), std::ios::beg);
            if (!read(raw)) {
                return fail(error, "audio stream could not read WAV data");
            }
        } else if (kind == AudioStreamKind::Asset) {
            if (!asset_ || !asset_->read(format_.dataOffset + cursor_,
                                         std::span<std::byte>(raw.data(), raw.size()), error)) {
                return false;
            }
        } else {
            std::memcpy(raw.data(), memory_.data() + format_.dataOffset + cursor_, byteCount);
        }
        if (!decodeWavSamples(std::span<const std::byte>(raw.data(), raw.size()), format_, samples,
                              error)) {
            return false;
        }
        cursor_ += byteCount;
        if (cursor_ >= format_.dataBytes && !loop) {
            endReached = true;
        }
        return true;
    }

    void rewind() noexcept override {
        cursor_ = 0;
        endReached = false;
    }

    std::size_t totalFrames() const noexcept override {
        return format_.bytesPerFrame() == 0 ? 0 : format_.dataBytes / format_.bytesPerFrame();
    }

    double duration() const noexcept override {
        return format_.sampleRate == 0
                   ? 0.0
                   : static_cast<double>(totalFrames()) / static_cast<double>(format_.sampleRate);
    }

    std::uint32_t sampleRate() const noexcept override { return format_.sampleRate; }
    std::uint16_t channels() const noexcept override { return format_.channels; }

  private:
    bool read(const std::span<std::byte> data) {
        file_.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
        return file_.gcount() == static_cast<std::streamsize>(data.size());
    }

    std::ifstream file_;
    std::vector<std::byte> memory_;
    std::unique_ptr<asset::RawAssetReader> asset_;
    WavFormat format_{};
    std::size_t cursor_ = 0;
};

bool hasOggMagic(const std::span<const std::byte> bytes) noexcept {
    return bytes.size() >= 4 && std::memcmp(bytes.data(), "OggS", 4) == 0;
}

bool isOggFile(const std::string_view path) {
    std::ifstream file(pathFromUtf8(path), std::ios::binary);
    std::array<char, 4> magic{};
    file.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    return file.gcount() == static_cast<std::streamsize>(magic.size()) &&
           std::memcmp(magic.data(), "OggS", 4) == 0;
}

class OggStream final : public AudioStream {
  public:
    ~OggStream() override { close(); }

    bool openFile(const std::string_view path, std::string* error) {
        close();
        const std::string filePath(path);
        int errorCode = 0;
        handle_ = stb_vorbis_open_filename(filePath.c_str(), &errorCode, nullptr);
        if (handle_ == nullptr) {
            return fail(error, "audio stream could not open OGG file");
        }
        if (!initialize(AudioStreamKind::File, path, error)) {
            return false;
        }
        return true;
    }

    bool openMemory(const AudioStreamKind streamKind, const std::string_view name,
                    std::vector<std::byte> bytes, std::string* error) {
        close();
        if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            return fail(error, "audio stream is too large");
        }
        memory_ = std::move(bytes);
        int errorCode = 0;
        handle_ = stb_vorbis_open_memory(reinterpret_cast<const unsigned char*>(memory_.data()),
                                         static_cast<int>(memory_.size()), &errorCode, nullptr);
        if (handle_ == nullptr) {
            return fail(error, "audio stream could not open OGG memory");
        }
        if (!initialize(streamKind, name, error)) {
            return false;
        }
        return true;
    }

    bool readFrames(std::vector<float>& samples, const std::size_t maxFrames,
                    std::string* error) override {
        samples.clear();
        if (handle_ == nullptr || maxFrames == 0 || channels_ == 0) {
            return false;
        }
        if (totalFrames_ != 0 && cursor_ >= totalFrames_) {
            if (!loop) {
                endReached = true;
                return false;
            }
            rewind();
        }
        if (maxFrames > static_cast<std::size_t>(std::numeric_limits<int>::max()) / channels_) {
            return fail(error, "audio stream chunk is too large");
        }
        const std::size_t sampleCount = maxFrames * channels_;
        std::vector<float> buffer(sampleCount);
        int decoded = stb_vorbis_get_samples_float_interleaved(
            handle_, static_cast<int>(channels_), buffer.data(), static_cast<int>(sampleCount));
        if (decoded <= 0 && loop) {
            rewind();
            decoded = stb_vorbis_get_samples_float_interleaved(
                handle_, static_cast<int>(channels_), buffer.data(), static_cast<int>(sampleCount));
        }
        if (decoded <= 0) {
            endReached = true;
            return false;
        }
        buffer.resize(static_cast<std::size_t>(decoded) * channels_);
        samples = std::move(buffer);
        cursor_ += static_cast<std::size_t>(decoded);
        if (totalFrames_ != 0 && cursor_ >= totalFrames_ && !loop) {
            endReached = true;
        }
        return true;
    }

    void rewind() noexcept override {
        if (handle_ != nullptr) {
            stb_vorbis_seek_start(handle_);
            cursor_ = 0;
            endReached = false;
        }
    }

    std::size_t totalFrames() const noexcept override { return totalFrames_; }
    double duration() const noexcept override {
        return sampleRate_ == 0
                   ? 0.0
                   : static_cast<double>(totalFrames_) / static_cast<double>(sampleRate_);
    }
    std::uint32_t sampleRate() const noexcept override { return sampleRate_; }
    std::uint16_t channels() const noexcept override { return channels_; }

  private:
    bool initialize(const AudioStreamKind streamKind, const std::string_view name,
                    std::string* error) {
        const stb_vorbis_info info = stb_vorbis_get_info(handle_);
        if (info.sample_rate == 0 || info.channels <= 0 || info.channels > 65535) {
            close();
            return fail(error, "audio stream has an invalid OGG format");
        }
        sampleRate_ = info.sample_rate;
        channels_ = static_cast<std::uint16_t>(info.channels);
        totalFrames_ = stb_vorbis_stream_length_in_samples(handle_);
        cursor_ = 0;
        kind = streamKind;
        source = std::string(name);
        endReached = false;
        return true;
    }

    void close() noexcept {
        if (handle_ != nullptr) {
            stb_vorbis_close(handle_);
            handle_ = nullptr;
        }
        memory_.clear();
        sampleRate_ = 0;
        channels_ = 0;
        totalFrames_ = 0;
        cursor_ = 0;
    }

    stb_vorbis* handle_ = nullptr;
    std::vector<std::byte> memory_;
    std::uint32_t sampleRate_ = 0;
    std::uint16_t channels_ = 0;
    std::size_t totalFrames_ = 0;
    std::size_t cursor_ = 0;
};

class StreamDecoder final {
  public:
    StreamDecoder(std::unique_ptr<AudioStream> stream, const std::uint32_t chunkFrames)
        : state_(std::make_shared<State>()) {
        state_->stream = std::move(stream);
        state_->chunkFrames = chunkFrames == 0 ? 4096 : chunkFrames;
        prefill();
        thread_ = std::thread([state = state_] { run(state); });
    }

    ~StreamDecoder() { stop(); }

    StreamDecoder(const StreamDecoder&) = delete;
    StreamDecoder& operator=(const StreamDecoder&) = delete;

    bool pop(std::vector<float>& samples, bool& finished) {
        std::lock_guard lock(state_->mutex);
        if (state_->chunks.empty()) {
            finished = state_->finished;
            return false;
        }
        samples = std::move(state_->chunks.front());
        state_->chunks.pop_front();
        finished = state_->finished && state_->chunks.empty();
        state_->space.notify_one();
        return true;
    }

    std::uint64_t decodedFrames() const {
        std::lock_guard lock(state_->mutex);
        return state_->decodedFrames;
    }

    bool finished() const {
        std::lock_guard lock(state_->mutex);
        return state_->finished;
    }

  private:
    struct State {
        std::mutex mutex;
        std::condition_variable space;
        std::deque<std::vector<float>> chunks;
        std::unique_ptr<AudioStream> stream;
        std::uint32_t chunkFrames = 4096;
        std::uint64_t decodedFrames = 0;
        bool finished = false;
        bool stopped = false;
    };

    static constexpr std::size_t kQueueCapacity = 3;

    bool decodeChunk(std::vector<float>& samples) {
        if (state_->stream == nullptr) {
            return false;
        }
        std::string error;
        if (!state_->stream->readFrames(samples, state_->chunkFrames, &error)) {
            return false;
        }
        if (samples.empty() || state_->stream->channels() == 0) {
            return false;
        }
        state_->decodedFrames +=
            static_cast<std::uint64_t>(samples.size() / state_->stream->channels());
        return true;
    }

    void prefill() {
        for (std::size_t index = 0; index < kQueueCapacity; ++index) {
            std::vector<float> samples;
            if (!decodeChunk(samples)) {
                state_->finished = true;
                break;
            }
            state_->chunks.push_back(std::move(samples));
        }
    }

    static void run(const std::shared_ptr<State>& state) {
        for (;;) {
            {
                std::unique_lock lock(state->mutex);
                state->space.wait(lock, [&state] {
                    return state->stopped || state->finished ||
                           state->chunks.size() < kQueueCapacity;
                });
                if (state->stopped || state->finished) {
                    return;
                }
            }
            std::vector<float> samples;
            std::string error;
            const bool decoded = state->stream != nullptr &&
                                 state->stream->readFrames(samples, state->chunkFrames, &error);
            std::lock_guard lock(state->mutex);
            if (state->stopped) {
                return;
            }
            if (!decoded || samples.empty() || state->stream == nullptr ||
                state->stream->channels() == 0) {
                state->finished = true;
                return;
            }
            state->decodedFrames +=
                static_cast<std::uint64_t>(samples.size() / state->stream->channels());
            state->chunks.push_back(std::move(samples));
        }
    }

    void stop() {
        {
            std::lock_guard lock(state_->mutex);
            if (state_->stopped) {
                return;
            }
            state_->stopped = true;
        }
        state_->space.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    std::shared_ptr<State> state_;
    std::thread thread_;
};
Vec3 rotate(const Quat rotation, const Vec3 value) noexcept {
    const Vec3 q{rotation.x, rotation.y, rotation.z};
    const Vec3 t{2.0f * (q.y * value.z - q.z * value.y), 2.0f * (q.z * value.x - q.x * value.z),
                 2.0f * (q.x * value.y - q.y * value.x)};
    return Vec3{value.x + rotation.w * t.x + (q.y * t.z - q.z * t.y),
                value.y + rotation.w * t.y + (q.z * t.x - q.x * t.z),
                value.z + rotation.w * t.z + (q.x * t.y - q.y * t.x)};
}

Quat normalize(const Quat rotation) noexcept {
    const float lengthSquared = rotation.x * rotation.x + rotation.y * rotation.y +
                                rotation.z * rotation.z + rotation.w * rotation.w;
    if (lengthSquared <= 1.0e-12f) {
        return Quat::identity();
    }
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    return Quat{rotation.x * inverseLength, rotation.y * inverseLength, rotation.z * inverseLength,
                rotation.w * inverseLength};
}

Quat multiply(const Quat lhs, const Quat rhs) noexcept {
    return Quat{lhs.w * rhs.x + lhs.x * rhs.w + lhs.y * rhs.z - lhs.z * rhs.y,
                lhs.w * rhs.y - lhs.x * rhs.z + lhs.y * rhs.w + lhs.z * rhs.x,
                lhs.w * rhs.z + lhs.x * rhs.y - lhs.y * rhs.x + lhs.z * rhs.w,
                lhs.w * rhs.w - lhs.x * rhs.x - lhs.y * rhs.y - lhs.z * rhs.z};
}

bool resolveWorldTransform(World& world, const entt::entity entity, Vec3& position,
                           Quat& rotation) {
    if (entity == entt::null || !world.registry().valid(entity)) {
        return false;
    }
    std::vector<entt::entity> chain;
    chain.reserve(8);
    entt::entity current = entity;
    for (std::size_t depth = 0; depth < 64; ++depth) {
        chain.push_back(current);
        const Parent* parent = world.registry().try_get<Parent>(current);
        if (parent == nullptr || parent->value == entt::null ||
            !world.registry().valid(parent->value)) {
            break;
        }
        current = parent->value;
        if (depth == 63) {
            return false;
        }
    }

    position = Vec3{};
    rotation = Quat::identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};
    for (auto iterator = chain.rbegin(); iterator != chain.rend(); ++iterator) {
        const LocalTransform* local = world.registry().try_get<LocalTransform>(*iterator);
        if (local == nullptr) {
            continue;
        }
        const Vec3 scaled{local->position.x * scale.x, local->position.y * scale.y,
                          local->position.z * scale.z};
        const Vec3 offset = rotate(rotation, scaled);
        position = Vec3{position.x + offset.x, position.y + offset.y, position.z + offset.z};
        rotation = normalize(multiply(rotation, local->rotation));
        scale = Vec3{scale.x * local->scale.x, scale.y * local->scale.y, scale.z * local->scale.z};
    }
    return true;
}

#if defined(HBN_HAS_OPENAL)
ALenum openalFormat(const std::uint16_t channels) {
    return channels == 1 ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32;
}

struct EfxApi {
    LPALGENEFFECTS genEffects = nullptr;
    LPALDELETEEFFECTS deleteEffects = nullptr;
    LPALEFFECTI effecti = nullptr;
    LPALEFFECTF effectf = nullptr;
    LPALGENAUXILIARYEFFECTSLOTS genSlots = nullptr;
    LPALDELETEAUXILIARYEFFECTSLOTS deleteSlots = nullptr;
    LPALAUXILIARYEFFECTSLOTI sloti = nullptr;
    LPALAUXILIARYEFFECTSLOTF slotf = nullptr;
    LPALGENFILTERS genFilters = nullptr;
    LPALDELETEFILTERS deleteFilters = nullptr;
    LPALFILTERI filteri = nullptr;
    LPALFILTERF filterf = nullptr;

    bool complete() const noexcept {
        return genEffects != nullptr && deleteEffects != nullptr && effecti != nullptr &&
               effectf != nullptr && genSlots != nullptr && deleteSlots != nullptr &&
               sloti != nullptr && slotf != nullptr && genFilters != nullptr &&
               deleteFilters != nullptr && filteri != nullptr && filterf != nullptr;
    }
};
#endif

AudioLowPassSettings normalizeLowPass(AudioLowPassSettings settings) noexcept {
    settings.gain = std::clamp(settings.gain, 0.0f, 1.0f);
    settings.gainHighFrequency = std::clamp(settings.gainHighFrequency, 0.0f, 1.0f);
    return settings;
}

AudioOcclusionSettings normalizeOcclusion(AudioOcclusionSettings settings) noexcept {
    if (!std::isfinite(settings.amount)) {
        settings.amount = 0.0f;
    }
    settings.amount = std::clamp(settings.amount, 0.0f, 1.0f);
    settings.gain = std::clamp(settings.gain, 0.0f, 1.0f);
    settings.lowPassGain = std::clamp(settings.lowPassGain, 0.0f, 1.0f);
    settings.lowPassGainHighFrequency = std::clamp(settings.lowPassGainHighFrequency, 0.0f, 1.0f);
    if (settings.amount <= 0.0f) {
        settings.gain = 1.0f;
        settings.lowPassGain = 1.0f;
        settings.lowPassGainHighFrequency = 1.0f;
    }
    return settings;
}

AudioEnvironmentZone normalizeEnvironmentZone(AudioEnvironmentZone zone) noexcept {
    zone.halfExtents.x = std::abs(zone.halfExtents.x);
    zone.halfExtents.y = std::abs(zone.halfExtents.y);
    zone.halfExtents.z = std::abs(zone.halfExtents.z);
    zone.transitionSeconds = std::max(0.0f, zone.transitionSeconds);
    return zone;
}

bool contains(const AudioEnvironmentZone& zone, const Vec3 position) noexcept {
    return position.x >= zone.center.x - zone.halfExtents.x &&
           position.x <= zone.center.x + zone.halfExtents.x &&
           position.y >= zone.center.y - zone.halfExtents.y &&
           position.y <= zone.center.y + zone.halfExtents.y &&
           position.z >= zone.center.z - zone.halfExtents.z &&
           position.z <= zone.center.z + zone.halfExtents.z;
}

AudioReverbSettings normalizeReverb(AudioReverbSettings settings) noexcept {
    settings.density = std::clamp(settings.density, 0.0f, 1.0f);
    settings.diffusion = std::clamp(settings.diffusion, 0.0f, 1.0f);
    settings.gain = std::clamp(settings.gain, 0.0f, 1.0f);
    settings.gainHighFrequency = std::clamp(settings.gainHighFrequency, 0.0f, 1.0f);
    settings.decayTime = std::clamp(settings.decayTime, 0.1f, 20.0f);
    return settings;
}

AudioReverbSettings blendReverb(const AudioReverbSettings& start, const AudioReverbSettings& target,
                                const float amount) noexcept {
    const auto blend = [amount](const float from, const float to) {
        return from + (to - from) * amount;
    };
    AudioReverbSettings result = target;
    result.density = blend(start.density, target.density);
    result.diffusion = blend(start.diffusion, target.diffusion);
    result.gain = blend(start.gain, target.gain);
    result.gainHighFrequency = blend(start.gainHighFrequency, target.gainHighFrequency);
    result.decayTime = blend(start.decayTime, target.decayTime);
    result.enabled = start.enabled || target.enabled;
    return result;
}

struct PcmStreamState {
    mutable std::mutex mutex;
    std::deque<std::vector<float>> chunks;
    std::uint32_t sampleRate = 0;
    std::uint16_t channels = 0;
    std::uint64_t pushedFrames = 0;
    std::uint64_t playedFrames = 0;
    std::uint64_t maxQueuedFrames = 0;
    double baseTime = 0.0;
    double time = 0.0;
    float speed = 1.0f;
    bool paused = false;
};

} // namespace

AudioReverbSettings makeReverbPreset(const AudioReverbPreset preset) noexcept {
    AudioReverbSettings result;
    switch (preset) {
    case AudioReverbPreset::Off:
        result.enabled = false;
        result.gain = 0.0f;
        result.gainHighFrequency = 0.0f;
        result.decayTime = 0.1f;
        break;
    case AudioReverbPreset::Generic:
        result.enabled = true;
        result.density = 1.0f;
        result.diffusion = 1.0f;
        result.gain = 0.32f;
        result.gainHighFrequency = 0.89f;
        result.decayTime = 1.49f;
        break;
    case AudioReverbPreset::Room:
        result.enabled = true;
        result.density = 0.7f;
        result.diffusion = 0.8f;
        result.gain = 0.25f;
        result.gainHighFrequency = 0.5f;
        result.decayTime = 0.8f;
        break;
    case AudioReverbPreset::Hall:
        result.enabled = true;
        result.density = 0.9f;
        result.diffusion = 0.9f;
        result.gain = 0.35f;
        result.gainHighFrequency = 0.6f;
        result.decayTime = 3.5f;
        break;
    case AudioReverbPreset::Cave:
        result.enabled = true;
        result.density = 0.9f;
        result.diffusion = 0.9f;
        result.gain = 0.4f;
        result.gainHighFrequency = 0.3f;
        result.decayTime = 2.8f;
        break;
    case AudioReverbPreset::Outdoor:
        result.enabled = true;
        result.density = 0.5f;
        result.diffusion = 0.5f;
        result.gain = 0.15f;
        result.gainHighFrequency = 0.8f;
        result.decayTime = 1.0f;
        break;
    }
    return normalizeReverb(result);
}

class AudioService::Impl {
  public:
    struct Clip {
        std::string name;
        AudioClipInfo info{};
        std::vector<float> samples;
        bool alive = true;
#if defined(HBN_HAS_OPENAL)
        ALuint buffer = 0;
#endif
    };

    struct Voice {
        AudioClipId clip{};
        AudioBus bus = AudioBus::Sfx;
        std::string name;
        Vec3 position{};
        float volume = 1.0f;
        float pitch = 1.0f;
        float pan = 0.0f;
        AudioOcclusionSettings occlusion{};
        float minDistance = 1.0f;
        float maxDistance = 500.0f;
        bool loop = false;
        bool spatial = true;
        bool paused = false;
        bool active = true;
        bool streaming = false;
        bool finished = false;
        std::uint32_t chunkFrames = 0;
        std::size_t streamCursor = 0;
        std::uint64_t decodedFrames = 0;
        AudioStreamKind streamKind = AudioStreamKind::Clip;
        std::string streamSource;
        std::uint32_t streamSampleRate = 0;
        std::uint16_t streamChannels = 0;
        double streamDuration = 0.0;
        bool streamEnded = false;
        bool auxiliarySend = false;
        bool environmentSend = false;
        bool directFilter = false;
        std::unique_ptr<StreamDecoder> streamDecoder;
        std::vector<float> streamSamples;
        std::shared_ptr<PcmStreamState> pcm;
        double time = 0.0;
#if defined(HBN_HAS_OPENAL)
        ALuint source = 0;
        ALuint occlusionFilter = 0;
        std::deque<std::pair<ALuint, std::uint32_t>> pcmBuffers;
#endif
    };

    struct TimelineKey {
        PersistentId player{};
        PersistentId target{};
        std::string clip;
        bool operator==(const TimelineKey&) const = default;
    };

    struct TimelineKeyHash {
        std::size_t operator()(const TimelineKey& key) const noexcept {
            std::size_t hash = std::hash<PersistentId>{}(key.player);
            hash ^=
                std::hash<PersistentId>{}(key.target) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
            hash ^= std::hash<std::string>{}(key.clip) + 0x9e3779b9U + (hash << 6U) + (hash >> 2U);
            return hash;
        }
    };

    struct ReverbTransition {
        AudioReverbSettings start{};
        AudioReverbSettings target{};
        double elapsed = 0.0;
        double duration = 0.0;
        bool active = false;
    };

    bool initialize(const AudioDeviceConfig& config, std::string* error) {
        (void)error;
        if (initialized_) {
            return true;
        }
        hrtfRequested_ = config.requestHrtf;
        efxRequested_ = config.requestEfx;
#if defined(HBN_HAS_OPENAL)
        if (config.openDevice) {
            device_ = alcOpenDevice(nullptr);
            if (device_ != nullptr) {
                hrtfAvailable_ = alcIsExtensionPresent(device_, "ALC_SOFT_HRTF") == ALC_TRUE;
                if (hrtfRequested_ && hrtfAvailable_) {
                    const ALCint attributes[] = {ALC_HRTF_SOFT, ALC_TRUE, 0};
                    context_ = alcCreateContext(device_, attributes);
                }
                if (context_ == nullptr) {
                    context_ = alcCreateContext(device_, nullptr);
                }
                if (context_ != nullptr && alcMakeContextCurrent(context_)) {
                    deviceAvailable_ = true;
                    alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
                    alListener3f(AL_POSITION, 0.0f, 0.0f, 0.0f);
                    readHrtfInfo();
                    initializeEfx(config.requestEfx);
                }
            }
        }
#else
        (void)error;
#endif
        initialized_ = true;
        return true;
    }

    void shutdown() {
        stopAll();
        cleanupEfx();
        deleteClips();
        environmentZones_.clear();
        activeEnvironmentZone_ = -1;
        activeEnvironmentPreset_ = AudioReverbPreset::Off;
        activeEnvironmentTransitionSeconds_ = 0.5f;
        environmentReverb_ = {};
        environmentTransition_ = {};
#if defined(HBN_HAS_OPENAL)
        if (context_ != nullptr) {
            alcMakeContextCurrent(nullptr);
            alcDestroyContext(context_);
            context_ = nullptr;
        }
        if (device_ != nullptr) {
            alcCloseDevice(device_);
            device_ = nullptr;
        }
#endif
        deviceAvailable_ = false;
        efxRequested_ = false;
        efxAvailable_ = false;
        auxiliarySends_ = 0;
        hrtfRequested_ = false;
        hrtfAvailable_ = false;
        hrtfEnabled_ = false;
        hrtfSpecifier_.clear();
        initialized_ = false;
    }

    void readHrtfInfo() {
#if defined(HBN_HAS_OPENAL)
        if (!deviceAvailable_ || !hrtfAvailable_) {
            return;
        }
        ALCint status = 0;
        alcGetIntegerv(device_, ALC_HRTF_STATUS_SOFT, 1, &status);
        hrtfEnabled_ =
            status == ALC_HRTF_ENABLED_SOFT || status == ALC_HRTF_HEADPHONES_DETECTED_SOFT;
        if (!hrtfEnabled_) {
            return;
        }
        const auto getString =
            reinterpret_cast<LPALCGETSTRINGISOFT>(alcGetProcAddress(device_, "alcGetStringiSOFT"));
        if (getString == nullptr) {
            return;
        }
        const ALCchar* specifier = getString(device_, ALC_HRTF_SPECIFIER_SOFT, 0);
        if (specifier != nullptr) {
            hrtfSpecifier_ = specifier;
        }
#endif
    }

    void initializeEfx(const bool request) {
#if defined(HBN_HAS_OPENAL)
        if (!request || !deviceAvailable_ ||
            alcIsExtensionPresent(device_, "ALC_EXT_EFX") != ALC_TRUE) {
            return;
        }
        ALCint sends = 0;
        alcGetIntegerv(device_, ALC_MAX_AUXILIARY_SENDS, 1, &sends);
        if (sends <= 0) {
            return;
        }

        EfxApi api;
        api.genEffects = reinterpret_cast<LPALGENEFFECTS>(alGetProcAddress("alGenEffects"));
        api.deleteEffects =
            reinterpret_cast<LPALDELETEEFFECTS>(alGetProcAddress("alDeleteEffects"));
        api.effecti = reinterpret_cast<LPALEFFECTI>(alGetProcAddress("alEffecti"));
        api.effectf = reinterpret_cast<LPALEFFECTF>(alGetProcAddress("alEffectf"));
        api.genSlots = reinterpret_cast<LPALGENAUXILIARYEFFECTSLOTS>(
            alGetProcAddress("alGenAuxiliaryEffectSlots"));
        api.deleteSlots = reinterpret_cast<LPALDELETEAUXILIARYEFFECTSLOTS>(
            alGetProcAddress("alDeleteAuxiliaryEffectSlots"));
        api.sloti =
            reinterpret_cast<LPALAUXILIARYEFFECTSLOTI>(alGetProcAddress("alAuxiliaryEffectSloti"));
        api.slotf =
            reinterpret_cast<LPALAUXILIARYEFFECTSLOTF>(alGetProcAddress("alAuxiliaryEffectSlotf"));
        api.genFilters = reinterpret_cast<LPALGENFILTERS>(alGetProcAddress("alGenFilters"));
        api.deleteFilters =
            reinterpret_cast<LPALDELETEFILTERS>(alGetProcAddress("alDeleteFilters"));
        api.filteri = reinterpret_cast<LPALFILTERI>(alGetProcAddress("alFilteri"));
        api.filterf = reinterpret_cast<LPALFILTERF>(alGetProcAddress("alFilterf"));
        if (!api.complete()) {
            return;
        }

        efxApi_ = api;
        efxAvailable_ = true;
        auxiliarySends_ = static_cast<std::uint32_t>(sends);
        for (std::size_t index = 0; index < kAudioBusCount; ++index) {
            efxApi_.genSlots(1, &effectSlots_[index]);
            if (effectSlots_[index] == 0) {
                cleanupEfx();
                return;
            }
            efxApi_.genEffects(1, &effects_[index]);
            if (effects_[index] == 0) {
                cleanupEfx();
                return;
            }
            efxApi_.genFilters(1, &filters_[index]);
            if (filters_[index] == 0) {
                cleanupEfx();
                return;
            }
            efxApi_.effecti(effects_[index], AL_EFFECT_TYPE, AL_EFFECT_REVERB);
            efxApi_.slotf(effectSlots_[index], AL_EFFECTSLOT_GAIN, 1.0f);
            efxApi_.filteri(filters_[index], AL_FILTER_TYPE, AL_FILTER_LOWPASS);
            efxApi_.filterf(filters_[index], AL_LOWPASS_GAIN, 1.0f);
            efxApi_.filterf(filters_[index], AL_LOWPASS_GAINHF, 1.0f);
        }
        if (sends >= 2) {
            efxApi_.genSlots(1, &environmentEffectSlot_);
            if (environmentEffectSlot_ != 0) {
                efxApi_.genEffects(1, &environmentEffect_);
                if (environmentEffect_ == 0) {
                    efxApi_.deleteSlots(1, &environmentEffectSlot_);
                    environmentEffectSlot_ = 0;
                } else {
                    efxApi_.effecti(environmentEffect_, AL_EFFECT_TYPE, AL_EFFECT_REVERB);
                    efxApi_.slotf(environmentEffectSlot_, AL_EFFECTSLOT_GAIN, 1.0f);
                    environmentAvailable_ = true;
                }
            }
        }
        for (std::size_t index = 0; index < kAudioBusCount; ++index) {
            applyReverbEffect(index);
            applyLowPass(index);
        }
        applyEnvironmentEffect();
#else
        (void)request;
#endif
    }

    void cleanupEfx() {
#if defined(HBN_HAS_OPENAL)
        if (efxAvailable_) {
            if (environmentEffectSlot_ != 0) {
                efxApi_.sloti(environmentEffectSlot_, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
            }
            for (std::size_t index = 0; index < kAudioBusCount; ++index) {
                if (effectSlots_[index] != 0) {
                    efxApi_.sloti(effectSlots_[index], AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
                }
            }
            if (environmentEffectSlot_ != 0) {
                efxApi_.deleteSlots(1, &environmentEffectSlot_);
                environmentEffectSlot_ = 0;
            }
            if (environmentEffect_ != 0) {
                efxApi_.deleteEffects(1, &environmentEffect_);
                environmentEffect_ = 0;
            }
            for (std::size_t index = 0; index < kAudioBusCount; ++index) {
                if (effectSlots_[index] != 0) {
                    efxApi_.deleteSlots(1, &effectSlots_[index]);
                    effectSlots_[index] = 0;
                }
                if (effects_[index] != 0) {
                    efxApi_.deleteEffects(1, &effects_[index]);
                    effects_[index] = 0;
                }
                if (filters_[index] != 0) {
                    efxApi_.deleteFilters(1, &filters_[index]);
                    filters_[index] = 0;
                }
            }
        }
#endif
        efxAvailable_ = false;
        environmentAvailable_ = false;
        auxiliarySends_ = 0;
    }

    void applyReverbEffect(const std::size_t index) {
#if defined(HBN_HAS_OPENAL)
        if (!efxAvailable_ || index >= kAudioBusCount) {
            return;
        }
        AudioReverbSettings& settings = busReverbs_[index];
        settings.density = std::clamp(settings.density, 0.0f, 1.0f);
        settings.diffusion = std::clamp(settings.diffusion, 0.0f, 1.0f);
        settings.gain = std::clamp(settings.gain, 0.0f, 1.0f);
        settings.gainHighFrequency = std::clamp(settings.gainHighFrequency, 0.0f, 1.0f);
        settings.decayTime = std::clamp(settings.decayTime, 0.1f, 20.0f);
        if (settings.enabled) {
            efxApi_.effecti(effects_[index], AL_EFFECT_TYPE, AL_EFFECT_REVERB);
            efxApi_.effectf(effects_[index], AL_REVERB_DENSITY, settings.density);
            efxApi_.effectf(effects_[index], AL_REVERB_DIFFUSION, settings.diffusion);
            efxApi_.effectf(effects_[index], AL_REVERB_GAIN, settings.gain);
            efxApi_.effectf(effects_[index], AL_REVERB_GAINHF, settings.gainHighFrequency);
            efxApi_.effectf(effects_[index], AL_REVERB_DECAY_TIME, settings.decayTime);
            efxApi_.sloti(effectSlots_[index], AL_EFFECTSLOT_EFFECT,
                          static_cast<ALint>(effects_[index]));
        } else {
            efxApi_.sloti(effectSlots_[index], AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
        }
        for (Voice& voice : voices_) {
            if (voice.source != 0 && busIndex(voice.bus) == index) {
                applyAuxiliarySend(voice);
            }
        }
#else
        (void)index;
#endif
    }

    void applyEnvironmentEffect() {
#if defined(HBN_HAS_OPENAL)
        if (!environmentAvailable_) {
            return;
        }
        AudioReverbSettings& settings = environmentReverb_;
        settings = normalizeReverb(settings);
        if (settings.enabled) {
            efxApi_.effecti(environmentEffect_, AL_EFFECT_TYPE, AL_EFFECT_REVERB);
            efxApi_.effectf(environmentEffect_, AL_REVERB_DENSITY, settings.density);
            efxApi_.effectf(environmentEffect_, AL_REVERB_DIFFUSION, settings.diffusion);
            efxApi_.effectf(environmentEffect_, AL_REVERB_GAIN, settings.gain);
            efxApi_.effectf(environmentEffect_, AL_REVERB_GAINHF, settings.gainHighFrequency);
            efxApi_.effectf(environmentEffect_, AL_REVERB_DECAY_TIME, settings.decayTime);
            efxApi_.sloti(environmentEffectSlot_, AL_EFFECTSLOT_EFFECT,
                          static_cast<ALint>(environmentEffect_));
        } else {
            efxApi_.sloti(environmentEffectSlot_, AL_EFFECTSLOT_EFFECT, AL_EFFECT_NULL);
        }
        for (Voice& voice : voices_) {
            if (voice.source != 0) {
                applyAuxiliarySend(voice);
            }
        }
#endif
    }

    void setBusReverb(const AudioBus bus, const AudioReverbSettings& settings) {
        const std::size_t index = busIndex(bus);
        busReverbs_[index] = normalizeReverb(settings);
        reverbTransitions_[index].active = false;
        applyReverbEffect(index);
    }

    void setBusReverbPreset(const AudioBus bus, const AudioReverbPreset preset,
                            const double transitionSeconds) {
        const std::size_t index = busIndex(bus);
        const AudioReverbSettings target = makeReverbPreset(preset);
        if (transitionSeconds <= 0.0) {
            setBusReverb(bus, target);
            return;
        }
        ReverbTransition& transition = reverbTransitions_[index];
        transition.start = busReverbs_[index];
        transition.target = target;
        transition.elapsed = 0.0;
        transition.duration = transitionSeconds;
        transition.active = true;
        busReverbs_[index].enabled = transition.start.enabled || target.enabled;
        applyReverbEffect(index);
    }

    AudioReverbSettings busReverb(const AudioBus bus) const noexcept {
        return busReverbs_[busIndex(bus)];
    }

    bool busReverbTransitioning(const AudioBus bus) const noexcept {
        return reverbTransitions_[busIndex(bus)].active;
    }

    void advanceReverbTransitions(const double deltaSeconds) {
        if (deltaSeconds <= 0.0) {
            return;
        }
        for (std::size_t index = 0; index < kAudioBusCount; ++index) {
            ReverbTransition& transition = reverbTransitions_[index];
            if (!transition.active) {
                continue;
            }
            transition.elapsed += deltaSeconds;
            const double amount = std::min(1.0, transition.elapsed / transition.duration);
            if (amount >= 1.0) {
                busReverbs_[index] = transition.target;
                transition.active = false;
            } else {
                busReverbs_[index] =
                    blendReverb(transition.start, transition.target, static_cast<float>(amount));
            }
            applyReverbEffect(index);
        }
        if (environmentTransition_.active) {
            environmentTransition_.elapsed += deltaSeconds;
            const double amount =
                std::min(1.0, environmentTransition_.elapsed / environmentTransition_.duration);
            if (amount >= 1.0) {
                environmentReverb_ = environmentTransition_.target;
                environmentTransition_.active = false;
            } else {
                environmentReverb_ =
                    blendReverb(environmentTransition_.start, environmentTransition_.target,
                                static_cast<float>(amount));
            }
            applyEnvironmentEffect();
        }
    }

    void setBusLowPass(const AudioBus bus, const AudioLowPassSettings& settings) {
        const std::size_t index = busIndex(bus);
        busLowPass_[index] = normalizeLowPass(settings);
        applyLowPass(index);
    }

    AudioLowPassSettings busLowPass(const AudioBus bus) const noexcept {
        return busLowPass_[busIndex(bus)];
    }

    void setEnvironmentZones(const std::span<const AudioEnvironmentZone> zones) {
        environmentZones_.clear();
        environmentZones_.reserve(zones.size());
        for (const AudioEnvironmentZone& zone : zones) {
            environmentZones_.push_back(normalizeEnvironmentZone(zone));
        }
        evaluateEnvironmentZone(false);
    }

    void clearEnvironmentZones() {
        if (environmentZones_.empty() && activeEnvironmentZone_ < 0 &&
            !environmentTransition_.active) {
            return;
        }
        environmentZones_.clear();
        activeEnvironmentZone_ = -1;
        activeEnvironmentPreset_ = AudioReverbPreset::Off;
        beginEnvironmentTransition(makeReverbPreset(AudioReverbPreset::Off), 0.5f);
    }

    std::size_t environmentZoneCount() const noexcept { return environmentZones_.size(); }

    std::int32_t activeEnvironmentZone() const noexcept { return activeEnvironmentZone_; }

    AudioReverbSettings environmentReverb() const noexcept { return environmentReverb_; }

    bool environmentReverbTransitioning() const noexcept { return environmentTransition_.active; }

    void evaluateEnvironmentZone(const bool force) {
        std::int32_t selected = -1;
        for (std::size_t index = 0; index < environmentZones_.size(); ++index) {
            const AudioEnvironmentZone& zone = environmentZones_[index];
            if (!zone.enabled || !contains(zone, listenerPosition_)) {
                continue;
            }
            if (selected < 0 ||
                zone.priority > environmentZones_[static_cast<std::size_t>(selected)].priority) {
                selected = static_cast<std::int32_t>(index);
            }
        }
        if (!force && selected == activeEnvironmentZone_) {
            const AudioReverbPreset preset =
                selected >= 0 ? environmentZones_[static_cast<std::size_t>(selected)].preset
                              : AudioReverbPreset::Off;
            if (preset == activeEnvironmentPreset_) {
                return;
            }
        }
        activeEnvironmentZone_ = selected;
        const AudioReverbPreset preset =
            selected >= 0 ? environmentZones_[static_cast<std::size_t>(selected)].preset
                          : AudioReverbPreset::Off;
        activeEnvironmentPreset_ = preset;
        if (selected >= 0) {
            activeEnvironmentTransitionSeconds_ =
                environmentZones_[static_cast<std::size_t>(selected)].transitionSeconds;
        }
        const AudioReverbSettings target = makeReverbPreset(preset);
        beginEnvironmentTransition(target, activeEnvironmentTransitionSeconds_);
    }

    void beginEnvironmentTransition(const AudioReverbSettings& target,
                                    const float transitionSeconds) {
        if (transitionSeconds <= 0.0f || (!environmentReverb_.enabled && !target.enabled)) {
            environmentReverb_ = normalizeReverb(target);
            environmentTransition_.active = false;
            applyEnvironmentEffect();
            return;
        }
        environmentTransition_.start = environmentReverb_;
        environmentTransition_.target = normalizeReverb(target);
        environmentTransition_.elapsed = 0.0;
        environmentTransition_.duration = transitionSeconds;
        environmentTransition_.active = true;
        environmentReverb_.enabled =
            environmentTransition_.start.enabled || environmentTransition_.target.enabled;
        applyEnvironmentEffect();
    }

    void applyLowPass(const std::size_t index) {
#if defined(HBN_HAS_OPENAL)
        if (!efxAvailable_ || index >= kAudioBusCount) {
            return;
        }
        AudioLowPassSettings& settings = busLowPass_[index];
        settings = normalizeLowPass(settings);
        if (settings.enabled) {
            efxApi_.filteri(filters_[index], AL_FILTER_TYPE, AL_FILTER_LOWPASS);
            efxApi_.filterf(filters_[index], AL_LOWPASS_GAIN, settings.gain);
            efxApi_.filterf(filters_[index], AL_LOWPASS_GAINHF, settings.gainHighFrequency);
        }
        for (Voice& voice : voices_) {
            if (voice.source != 0 && busIndex(voice.bus) == index) {
                applyDirectFilter(voice);
            }
        }
#else
        (void)index;
#endif
    }

    AudioDeviceInfo deviceInfo() const {
        AudioDeviceInfo result;
        result.deviceAvailable = deviceAvailable_;
        result.efxRequested = efxRequested_;
        result.efxAvailable = efxAvailable_;
        result.auxiliarySends = auxiliarySends_;
        result.hrtfRequested = hrtfRequested_;
        result.hrtfAvailable = hrtfAvailable_;
        result.hrtfEnabled = hrtfEnabled_;
        result.hrtfSpecifier = hrtfSpecifier_;
        return result;
    }

    void deleteClips() {
#if defined(HBN_HAS_OPENAL)
        for (Clip& clip : clips_) {
            if (clip.buffer != 0) {
                alDeleteBuffers(1, &clip.buffer);
                clip.buffer = 0;
            }
        }
#endif
        clipNames_.clear();
        clips_.clear();
    }

    AudioClipId loadWav(const std::string_view name, const std::span<const std::byte> bytes,
                        std::string* error) {
        Clip clip;
        if (!decodeWav(bytes, clip.samples, clip.info.sampleRate, clip.info.channels, error)) {
            return 0;
        }
        clip.name = std::string(name);
        clip.info.duration = static_cast<double>(clip.samples.size()) /
                             static_cast<double>(clip.info.channels) /
                             static_cast<double>(clip.info.sampleRate);
#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            alGenBuffers(1, &clip.buffer);
            if (clip.buffer != 0) {
                alBufferData(clip.buffer, openalFormat(clip.info.channels), clip.samples.data(),
                             static_cast<ALsizei>(clip.samples.size() * sizeof(float)),
                             static_cast<ALsizei>(clip.info.sampleRate));
            }
        }
#endif
        clips_.push_back(std::move(clip));
        const AudioClipId id = static_cast<AudioClipId>(clips_.size());
        clipNames_[std::string(name)] = id;
        return id;
    }

    bool readAssetBytes(asset::AssetService& assets, const std::string_view location,
                        std::vector<std::byte>& bytes, std::string* error) {
        auto reader = assets.openRaw(location, error);
        if (!reader) {
            if (error == nullptr || error->empty()) {
                setError(error, "audio asset could not be opened: " + std::string(location));
            }
            return false;
        }
        const std::uint64_t size = reader->size();
        if (size > std::numeric_limits<std::size_t>::max()) {
            setError(error, "audio asset is too large: " + std::string(location));
            return false;
        }
        bytes.resize(static_cast<std::size_t>(size));
        return reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error);
    }

    AudioClipId findClip(const std::string_view name) const {
        const auto found = clipNames_.find(std::string(name));
        return found != clipNames_.end() ? found->second : 0;
    }

    Clip* clip(const AudioClipId id) {
        if (id == 0 || id > clips_.size() || !clips_[id - 1].alive) {
            return nullptr;
        }
        return &clips_[id - 1];
    }

    const Clip* clip(const AudioClipId id) const {
        if (id == 0 || id > clips_.size() || !clips_[id - 1].alive) {
            return nullptr;
        }
        return &clips_[id - 1];
    }

    void unloadClip(const AudioClipId id) {
        Clip* target = clip(id);
        if (target == nullptr) {
            return;
        }
        clipNames_.erase(target->name);
#if defined(HBN_HAS_OPENAL)
        if (target->buffer != 0) {
            alDeleteBuffers(1, &target->buffer);
            target->buffer = 0;
        }
#endif
        target->alive = false;
    }

    AudioVoiceId play(const AudioPlayRequest& request, std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        Clip* source = clip(request.clip);
        if (source == nullptr) {
            setError(error, "audio clip is not loaded");
            return 0;
        }

        Voice voice;
        voice.clip = request.clip;
        voice.bus = request.bus;
        voice.name = source->name;
        voice.position = request.position;
        voice.volume = request.volume;
        voice.pitch = request.pitch;
        voice.minDistance = request.minDistance;
        voice.maxDistance = request.maxDistance;
        voice.loop = request.loop;
        voice.spatial = request.spatial;

#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            alGenSources(1, &voice.source);
            if (voice.source != 0 && source->buffer != 0) {
                alSourcei(voice.source, AL_BUFFER, static_cast<ALint>(source->buffer));
                applyVoice(voice);
                alSourcePlay(voice.source);
            } else {
                if (voice.source != 0) {
                    alDeleteSources(1, &voice.source);
                    voice.source = 0;
                }
            }
        }
#endif
        voices_.push_back(std::move(voice));
        return static_cast<AudioVoiceId>(voices_.size());
    }

    AudioVoiceId playStream(const AudioPlayRequest& request, const std::uint32_t chunkFrames,
                            std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        Clip* source = clip(request.clip);
        if (source == nullptr) {
            setError(error, "audio clip is not loaded");
            return 0;
        }
        if (source->samples.empty()) {
            setError(error, "audio clip has no samples");
            return 0;
        }

        Voice voice;
        voice.clip = request.clip;
        voice.bus = request.bus;
        voice.name = source->name;
        voice.position = request.position;
        voice.volume = request.volume;
        voice.pitch = request.pitch;
        voice.minDistance = request.minDistance;
        voice.maxDistance = request.maxDistance;
        voice.loop = request.loop;
        voice.spatial = request.spatial;
        voice.streaming = true;
        voice.chunkFrames = chunkFrames == 0 ? 4096 : chunkFrames;
        voice.streamKind = AudioStreamKind::Clip;
        voice.streamSource = source->name;
        voice.streamSampleRate = source->info.sampleRate;
        voice.streamChannels = source->info.channels;
        voice.streamDuration = source->info.duration;

#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            alGenSources(1, &voice.source);
            if (voice.source != 0) {
                refillStream(voice);
                ALint queued = 0;
                alGetSourcei(voice.source, AL_BUFFERS_QUEUED, &queued);
                if (queued == 0) {
                    alDeleteSources(1, &voice.source);
                    voice.source = 0;
                } else {
                    applyVoice(voice);
                    alSourcePlay(voice.source);
                }
            }
        }
#endif
        voices_.push_back(std::move(voice));
        return static_cast<AudioVoiceId>(voices_.size());
    }

    AudioVoiceId playDecodedStream(const AudioPlayRequest& request, const std::uint32_t chunkFrames,
                                   std::unique_ptr<AudioStream> stream, std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        if (stream == nullptr || stream->totalFrames() == 0) {
            setError(error, "audio stream has no samples");
            return 0;
        }

        Voice voice;
        voice.bus = request.bus;
        voice.name = stream->source;
        voice.position = request.position;
        voice.volume = request.volume;
        voice.pitch = request.pitch;
        voice.minDistance = request.minDistance;
        voice.maxDistance = request.maxDistance;
        voice.loop = request.loop;
        voice.spatial = request.spatial;
        voice.streaming = true;
        voice.chunkFrames = chunkFrames == 0 ? 4096 : chunkFrames;
        voice.streamKind = stream->kind;
        voice.streamSource = stream->source;
        voice.streamSampleRate = stream->sampleRate();
        voice.streamChannels = stream->channels();
        voice.streamDuration = stream->duration();
        stream->loop = request.loop;
        voice.streamDecoder = std::make_unique<StreamDecoder>(std::move(stream), voice.chunkFrames);

#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            alGenSources(1, &voice.source);
            if (voice.source != 0) {
                refillStream(voice);
                ALint queued = 0;
                alGetSourcei(voice.source, AL_BUFFERS_QUEUED, &queued);
                if (queued == 0) {
                    alDeleteSources(1, &voice.source);
                    voice.source = 0;
                } else {
                    applyVoice(voice);
                    alSourcePlay(voice.source);
                }
            }
        }
#endif
        voices_.push_back(std::move(voice));
        return static_cast<AudioVoiceId>(voices_.size());
    }

    AudioVoiceId playFileStream(const std::string_view path, const AudioPlayRequest& request,
                                const std::uint32_t chunkFrames, std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        if (isOggFile(path)) {
            auto stream = std::make_unique<OggStream>();
            if (!stream->openFile(path, error)) {
                return 0;
            }
            return playDecodedStream(request, chunkFrames, std::move(stream), error);
        }
        auto stream = std::make_unique<WavStream>();
        if (!stream->openFile(path, error)) {
            return 0;
        }
        return playDecodedStream(request, chunkFrames, std::move(stream), error);
    }

    AudioVoiceId playMemoryStream(const std::string_view name,
                                  const std::span<const std::byte> bytes,
                                  const AudioPlayRequest& request, const std::uint32_t chunkFrames,
                                  std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        std::vector<std::byte> owned(bytes.begin(), bytes.end());
        if (hasOggMagic(owned)) {
            auto stream = std::make_unique<OggStream>();
            if (!stream->openMemory(AudioStreamKind::Memory, name, std::move(owned), error)) {
                return 0;
            }
            return playDecodedStream(request, chunkFrames, std::move(stream), error);
        }
        auto stream = std::make_unique<WavStream>();
        if (!stream->openMemory(AudioStreamKind::Memory, name, std::move(owned), error)) {
            return 0;
        }
        return playDecodedStream(request, chunkFrames, std::move(stream), error);
    }

    AudioVoiceId playAssetStream(asset::AssetService& assets, const std::string_view location,
                                 const AudioPlayRequest& request, const std::uint32_t chunkFrames,
                                 std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        auto reader = assets.openRaw(location, error);
        if (!reader) {
            if (error == nullptr || error->empty()) {
                setError(error, "audio asset could not be opened: " + std::string(location));
            }
            return 0;
        }
        if (reader->size() < 4) {
            setError(error, "audio asset is too small: " + std::string(location));
            return 0;
        }
        std::array<std::byte, 4> magic{};
        if (!reader->read(0, std::span<std::byte>(magic.data(), magic.size()), error)) {
            return 0;
        }
        if (hasOggMagic(std::span<const std::byte>(magic.data(), magic.size()))) {
            if (reader->size() > std::numeric_limits<std::size_t>::max() ||
                reader->size() > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
                setError(error, "audio asset is too large: " + std::string(location));
                return 0;
            }
            std::vector<std::byte> bytes(static_cast<std::size_t>(reader->size()));
            if (!reader->read(0, std::span<std::byte>(bytes.data(), bytes.size()), error)) {
                return 0;
            }
            auto stream = std::make_unique<OggStream>();
            if (!stream->openMemory(AudioStreamKind::Asset, location, std::move(bytes), error)) {
                return 0;
            }
            return playDecodedStream(request, chunkFrames, std::move(stream), error);
        }
        auto stream = std::make_unique<WavStream>();
        if (!stream->openAsset(std::move(reader), location, error)) {
            return 0;
        }
        return playDecodedStream(request, chunkFrames, std::move(stream), error);
    }

    AudioVoiceId playPcmStream(const AudioPcmStreamDesc& desc, std::string* error) {
        if (!initialized_) {
            setError(error, "audio service is not initialized");
            return 0;
        }
        if (desc.sampleRate == 0) {
            setError(error, "audio PCM stream has an invalid sample rate");
            return 0;
        }
        if (desc.channels != 1 && desc.channels != 2) {
            setError(error, "audio PCM stream supports mono or stereo");
            return 0;
        }

        Voice voice;
        voice.bus = desc.bus;
        voice.name = "pcm";
        voice.position = desc.position;
        voice.volume = std::max(0.0f, desc.volume);
        voice.loop = desc.loop;
        voice.spatial = desc.spatial;
        voice.streaming = true;
        voice.chunkFrames = 1024;
        voice.streamKind = AudioStreamKind::Pcm;
        voice.streamSource = "pcm";
        voice.streamSampleRate = desc.sampleRate;
        voice.streamChannels = desc.channels;
        voice.pcm = std::make_shared<PcmStreamState>();
        voice.pcm->sampleRate = desc.sampleRate;
        voice.pcm->channels = desc.channels;
        voice.pcm->maxQueuedFrames = static_cast<std::uint64_t>(desc.sampleRate) * 2U;

#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            alGenSources(1, &voice.source);
            if (voice.source != 0) {
                applyVoice(voice);
            }
        }
#endif
        voices_.push_back(std::move(voice));
        return static_cast<AudioVoiceId>(voices_.size());
    }

    bool pushPcm(const AudioVoiceId id, const std::span<const float> interleaved,
                 std::string* error) {
        Voice* target = voice(id);
        if (target == nullptr || !target->pcm) {
            setError(error, "audio PCM stream is not active");
            return false;
        }
        if (interleaved.empty()) {
            return true;
        }
        if (target->streamChannels == 0 || interleaved.size() % target->streamChannels != 0) {
            setError(error, "audio PCM samples must be interleaved by channel");
            return false;
        }

        std::lock_guard lock(target->pcm->mutex);
        const std::uint64_t frames =
            static_cast<std::uint64_t>(interleaved.size() / target->streamChannels);
        const std::uint64_t queued = target->pcm->pushedFrames - target->pcm->playedFrames;
        if (frames > target->pcm->maxQueuedFrames ||
            queued > target->pcm->maxQueuedFrames - frames) {
            setError(error, "audio PCM queue is full");
            return false;
        }
        target->pcm->pushedFrames += frames;
#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_ && target->source != 0) {
            target->pcm->chunks.emplace_back(interleaved.begin(), interleaved.end());
        }
#endif
        return true;
    }

    bool setPcmStreamPaused(const AudioVoiceId id, const bool paused) {
        Voice* target = voice(id);
        if (target == nullptr || !target->pcm) {
            return false;
        }
        {
            std::lock_guard lock(target->pcm->mutex);
            target->pcm->paused = paused;
        }
        target->paused = paused;
#if defined(HBN_HAS_OPENAL)
        if (target->source != 0) {
            if (paused) {
                alSourcePause(target->source);
            } else {
                ALint queued = 0;
                alGetSourcei(target->source, AL_BUFFERS_QUEUED, &queued);
                if (queued > 0) {
                    alSourcePlay(target->source);
                }
            }
        }
#endif
        return true;
    }

    bool setPcmStreamTime(const AudioVoiceId id, const double seconds) {
        Voice* target = voice(id);
        if (target == nullptr || !target->pcm || !std::isfinite(seconds) || seconds < 0.0) {
            return false;
        }
        {
            std::lock_guard lock(target->pcm->mutex);
            target->pcm->chunks.clear();
            target->pcm->pushedFrames = 0;
            target->pcm->playedFrames = 0;
            target->pcm->baseTime = seconds;
            target->pcm->time = seconds;
        }
        target->time = seconds;
#if defined(HBN_HAS_OPENAL)
        if (target->source != 0) {
            alSourceStop(target->source);
            ALint queued = 0;
            alGetSourcei(target->source, AL_BUFFERS_QUEUED, &queued);
            for (ALint index = 0; index < queued; ++index) {
                ALuint buffer = 0;
                alSourceUnqueueBuffers(target->source, 1, &buffer);
                if (buffer != 0) {
                    alDeleteBuffers(1, &buffer);
                }
            }
            target->pcmBuffers.clear();
        }
#endif
        return true;
    }

    double pcmStreamTime(const AudioVoiceId id) const noexcept {
        const Voice* target = voice(id);
        if (target == nullptr || !target->pcm) {
            return 0.0;
        }
        std::lock_guard lock(target->pcm->mutex);
        return target->pcm->time;
    }

    Voice* voice(const AudioVoiceId id) {
        if (id == 0 || id > voices_.size() || !voices_[id - 1].active) {
            return nullptr;
        }
        return &voices_[id - 1];
    }

    const Voice* voice(const AudioVoiceId id) const {
        if (id == 0 || id > voices_.size() || !voices_[id - 1].active) {
            return nullptr;
        }
        return &voices_[id - 1];
    }

    void stop(const AudioVoiceId id) {
        Voice* target = voice(id);
        if (target == nullptr) {
            return;
        }
        releaseSource(*target);
        target->active = false;
        target->streamDecoder.reset();
    }

    void stopAll() {
        for (Voice& item : voices_) {
            releaseSource(item);
        }
        voices_.clear();
        timelineVoices_.clear();
    }

    void setVoiceTime(const AudioVoiceId id, const double seconds) {
        Voice* target = voice(id);
        if (target == nullptr) {
            return;
        }
        if (target->pcm) {
            setPcmStreamTime(id, seconds);
            return;
        }
        target->time = std::max(0.0, seconds);
#if defined(HBN_HAS_OPENAL)
        if (target->source != 0) {
            alSourcef(target->source, AL_SEC_OFFSET, static_cast<ALfloat>(target->time));
        }
#endif
    }

    void setVoiceVolume(const AudioVoiceId id, const float volume) {
        if (Voice* target = voice(id)) {
            target->volume = std::max(0.0f, volume);
#if defined(HBN_HAS_OPENAL)
            if (target->source != 0) {
                alSourcef(target->source, AL_GAIN, effectiveGain(*target));
            }
#endif
        }
    }

    void setVoicePitch(const AudioVoiceId id, const float pitch) {
        if (Voice* target = voice(id)) {
            target->pitch = pitch;
            if (target->pcm) {
                std::lock_guard lock(target->pcm->mutex);
                target->pcm->speed = std::isfinite(pitch) && pitch > 0.0f ? pitch : 1.0f;
            }
#if defined(HBN_HAS_OPENAL)
            if (target->source != 0) {
                alSourcef(target->source, AL_PITCH, pitch);
            }
#endif
        }
    }

    void setVoicePan(const AudioVoiceId id, const float pan) {
        if (Voice* target = voice(id)) {
            target->pan = std::clamp(pan, -1.0f, 1.0f);
#if defined(HBN_HAS_OPENAL)
            if (target->source != 0 && !target->spatial) {
                alSourcei(target->source, AL_SOURCE_RELATIVE, AL_TRUE);
                alSource3f(target->source, AL_POSITION, target->pan, 0.0f, -1.0f);
            }
#endif
        }
    }

    void setVoicePosition(const AudioVoiceId id, const Vec3 position) {
        if (Voice* target = voice(id)) {
            target->position = position;
#if defined(HBN_HAS_OPENAL)
            if (target->source != 0 && target->spatial) {
                alSource3f(target->source, AL_POSITION, position.x, position.y, position.z);
            }
#endif
        }
    }

    void setVoiceSpatial(const AudioVoiceId id, const bool spatial) {
        if (Voice* target = voice(id)) {
            target->spatial = spatial;
#if defined(HBN_HAS_OPENAL)
            if (target->source != 0) {
                applyVoice(*target);
            }
#endif
        }
    }

    void setVoiceOcclusion(const AudioVoiceId id, const AudioOcclusionSettings& settings) {
        Voice* target = voice(id);
        if (target == nullptr) {
            return;
        }
        const AudioOcclusionSettings normalized = normalizeOcclusion(settings);
        if (target->occlusion.amount == normalized.amount &&
            target->occlusion.gain == normalized.gain &&
            target->occlusion.lowPassGain == normalized.lowPassGain &&
            target->occlusion.lowPassGainHighFrequency == normalized.lowPassGainHighFrequency) {
            return;
        }
        target->occlusion = normalized;
#if defined(HBN_HAS_OPENAL)
        if (target->source != 0) {
            alSourcef(target->source, AL_GAIN, effectiveGain(*target));
            applyDirectFilter(*target);
        }
#endif
    }

    AudioOcclusionSettings voiceOcclusion(const AudioVoiceId id) const {
        const Voice* target = voice(id);
        return target != nullptr ? target->occlusion : AudioOcclusionSettings{};
    }

    AudioVoiceInfo voiceInfo(const AudioVoiceId id) const {
        AudioVoiceInfo result;
        const Voice* target = voice(id);
        if (target == nullptr) {
            return result;
        }
        result.clip = target->clip;
        result.bus = target->bus;
        result.position = target->position;
        result.gain = effectiveGain(*target);
        result.occlusion = target->occlusion.amount;
        result.active = target->active;
        result.paused = target->paused;
        result.streaming = target->streaming;
        return result;
    }

    AudioStreamInfo streamInfo(const AudioVoiceId id) const {
        AudioStreamInfo result;
        if (id == 0 || id > voices_.size()) {
            return result;
        }
        const Voice* target = &voices_[id - 1];
        if (!target->streaming) {
            return result;
        }
        result.kind = target->streamKind;
        result.clip = target->clip;
        result.source = target->streamSource;
        result.chunkFrames = target->chunkFrames;
        result.sampleRate = target->streamSampleRate;
        result.channels = target->streamChannels;
        result.duration = target->streamDuration;
        if (target->pcm) {
            std::lock_guard lock(target->pcm->mutex);
            result.decodedFrames = target->pcm->pushedFrames;
            result.finished = false;
        } else {
            result.decodedFrames = target->streamDecoder
                                       ? target->streamDecoder->decodedFrames()
                                       : (target->streamChannels == 0
                                              ? 0
                                              : static_cast<std::uint64_t>(target->streamCursor /
                                                                           target->streamChannels));
            result.finished =
                target->finished || (target->streamDecoder && target->streamDecoder->finished());
        }
        result.active = target->active;
        result.loop = target->loop;
#if defined(HBN_HAS_OPENAL)
        if (target->source != 0) {
            ALint queued = 0;
            alGetSourcei(target->source, AL_BUFFERS_QUEUED, &queued);
            result.queuedBuffers = static_cast<std::uint32_t>(std::max(0, queued));
        }
#endif
        return result;
    }

    void setBusGain(const AudioBus bus, const float gain) {
        busGains_[busIndex(bus)] = std::max(0.0f, gain);
#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            for (Voice& target : voices_) {
                if (target.source != 0 && (bus == AudioBus::Master || target.bus == bus)) {
                    applyVoice(target);
                }
            }
        }
#endif
    }

    float busGain(const AudioBus bus) const noexcept { return busGains_[busIndex(bus)]; }

    void setListener(const Vec3 position, const Quat rotation) {
        listenerPosition_ = position;
        listenerRotation_ = rotation;
        evaluateEnvironmentZone(false);
#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            alListener3f(AL_POSITION, position.x, position.y, position.z);
            const Vec3 forward = rotate(rotation, Vec3{0.0f, 0.0f, -1.0f});
            const Vec3 up = rotate(rotation, Vec3{0.0f, 1.0f, 0.0f});
            const ALfloat orientation[6] = {forward.x, forward.y, forward.z, up.x, up.y, up.z};
            alListenerfv(AL_ORIENTATION, orientation);
        }
#endif
    }

    void update(const double deltaSeconds) {
        advanceReverbTransitions(deltaSeconds);
        for (Voice& item : voices_) {
            if (item.pcm) {
                updatePcmVoice(item, deltaSeconds);
            }
        }
#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_) {
            for (std::size_t index = 0; index < voices_.size();) {
                Voice& item = voices_[index];
                if (item.pcm) {
                    ++index;
                    continue;
                }
                if (item.source == 0) {
                    ++index;
                    continue;
                }
                if (item.streaming) {
                    ALint processed = 0;
                    alGetSourcei(item.source, AL_BUFFERS_PROCESSED, &processed);
                    for (ALint bufferIndex = 0; bufferIndex < processed; ++bufferIndex) {
                        ALuint buffer = 0;
                        alSourceUnqueueBuffers(item.source, 1, &buffer);
                        if (buffer != 0) {
                            alDeleteBuffers(1, &buffer);
                        }
                    }
                    refillStream(item);
                    ALint queued = 0;
                    alGetSourcei(item.source, AL_BUFFERS_QUEUED, &queued);
                    if (queued == 0 && item.streamEnded && !item.loop) {
                        releaseSource(item);
                        item.active = false;
                        item.finished = true;
                        item.streamDecoder.reset();
                    } else {
                        ALint state = AL_STOPPED;
                        alGetSourcei(item.source, AL_SOURCE_STATE, &state);
                        if (state == AL_STOPPED && queued > 0) {
                            alSourcePlay(item.source);
                        }
                        if (item.source != 0) {
                            ALfloat offset = 0.0f;
                            alGetSourcef(item.source, AL_SEC_OFFSET, &offset);
                            item.time = offset;
                        }
                    }
                    ++index;
                    continue;
                }
                ALint state = AL_STOPPED;
                alGetSourcei(item.source, AL_SOURCE_STATE, &state);
                if (state == AL_STOPPED && !item.loop) {
                    releaseSource(item);
                    item.active = false;
                }
                if (item.source != 0) {
                    ALfloat offset = 0.0f;
                    alGetSourcef(item.source, AL_SEC_OFFSET, &offset);
                    item.time = offset;
                }
                ++index;
            }
        }
#endif
        for (auto iterator = timelineVoices_.begin(); iterator != timelineVoices_.end();) {
            if (voice(iterator->second) == nullptr) {
                iterator = timelineVoices_.erase(iterator);
            } else {
                ++iterator;
            }
        }
    }

    void consumeTimelineEvent(const timeline::TimelineAudioEvent& event, World& world) {
        const TimelineKey key{event.player, event.target, event.clip};
        const auto found = timelineVoices_.find(key);
        if (event.action == timeline::TimelineAudioEvent::Action::Schedule) {
            if (event.missing) {
                return;
            }
            const AudioClipId clipId = findClip(event.clip);
            if (clipId == 0) {
                return;
            }
            AudioPlayRequest request;
            request.clip = clipId;
            request.loop = event.loop;
            request.volume = 1.0f;
            if (event.target.valid()) {
                const entt::entity entity = world.lookup(event.target);
                if (entity != entt::null) {
                    if (const LocalTransform* transform =
                            world.registry().try_get<LocalTransform>(entity)) {
                        request.position = transform->position;
                    }
                    request.spatial = true;
                }
            }
            if (found != timelineVoices_.end()) {
                stop(found->second);
            }
            const AudioVoiceId id = play(request, nullptr);
            if (id != 0) {
                timelineVoices_[key] = id;
            }
            return;
        }
        if (found == timelineVoices_.end()) {
            return;
        }
        switch (event.action) {
        case timeline::TimelineAudioEvent::Action::SetTime:
            setVoiceTime(found->second, event.time);
            break;
        case timeline::TimelineAudioEvent::Action::Pause:
            if (Voice* target = voice(found->second); target != nullptr) {
                target->paused = true;
#if defined(HBN_HAS_OPENAL)
                if (target->source != 0) {
                    alSourcePause(target->source);
                }
#endif
            }
            break;
        case timeline::TimelineAudioEvent::Action::Resume:
            if (Voice* target = voice(found->second); target != nullptr) {
                target->paused = false;
#if defined(HBN_HAS_OPENAL)
                if (target->source != 0) {
                    alSourcePlay(target->source);
                }
#endif
            }
            break;
        case timeline::TimelineAudioEvent::Action::Stop:
            stop(found->second);
            timelineVoices_.erase(found);
            break;
        case timeline::TimelineAudioEvent::Action::Speed:
            setVoicePitch(found->second, event.value);
            break;
        case timeline::TimelineAudioEvent::Action::Volume:
            setVoiceVolume(found->second, event.value);
            break;
        case timeline::TimelineAudioEvent::Action::Pan:
            setVoicePan(found->second, event.value);
            break;
        case timeline::TimelineAudioEvent::Action::SpatialBlend:
            if (Voice* target = voice(found->second); target != nullptr) {
                target->spatial = event.value >= 0.5f;
#if defined(HBN_HAS_OPENAL)
                if (target->source != 0) {
                    alSourcei(target->source, AL_SOURCE_RELATIVE,
                              target->spatial ? AL_FALSE : AL_TRUE);
                }
#endif
            }
            break;
        case timeline::TimelineAudioEvent::Action::Schedule:
            break;
        }
    }

    AudioStats stats() const {
        AudioStats result;
        result.deviceAvailable = deviceAvailable_;
        result.clips = clipNames_.size();
        for (const Voice& item : voices_) {
            if (!item.active) {
                continue;
            }
            ++result.voices;
            if (!item.paused) {
                ++result.playing;
            }
            if (item.streaming) {
                ++result.streams;
            }
        }
        return result;
    }

    bool isInitialized() const noexcept { return initialized_; }
    bool hasDevice() const noexcept { return deviceAvailable_; }

  private:
    static void setError(std::string* error, std::string message) {
        if (error != nullptr) {
            *error = std::move(message);
        }
    }

    void releaseSource(Voice& target) noexcept {
#if defined(HBN_HAS_OPENAL)
        if (target.source != 0) {
            alSourceStop(target.source);
            ALint queued = 0;
            alGetSourcei(target.source, AL_BUFFERS_QUEUED, &queued);
            for (ALint index = 0; index < queued; ++index) {
                ALuint buffer = 0;
                alSourceUnqueueBuffers(target.source, 1, &buffer);
                if (buffer != 0) {
                    alDeleteBuffers(1, &buffer);
                }
            }
            alDeleteSources(1, &target.source);
            target.source = 0;
        }
        target.pcmBuffers.clear();
        if (target.occlusionFilter != 0 && efxApi_.deleteFilters != nullptr) {
            efxApi_.deleteFilters(1, &target.occlusionFilter);
            target.occlusionFilter = 0;
        }
#else
        (void)target;
#endif
    }

    void updatePcmVoice(Voice& target, const double deltaSeconds) {
        if (!target.pcm) {
            return;
        }
        PcmStreamState& state = *target.pcm;
        std::lock_guard lock(state.mutex);
        if (state.paused) {
#if defined(HBN_HAS_OPENAL)
            if (target.source != 0) {
                alSourcePause(target.source);
            }
#endif
            return;
        }

#if defined(HBN_HAS_OPENAL)
        if (deviceAvailable_ && target.source != 0) {
            ALint processed = 0;
            alGetSourcei(target.source, AL_BUFFERS_PROCESSED, &processed);
            for (ALint index = 0; index < processed; ++index) {
                ALuint buffer = 0;
                alSourceUnqueueBuffers(target.source, 1, &buffer);
                if (buffer == 0) {
                    continue;
                }
                for (auto iterator = target.pcmBuffers.begin(); iterator != target.pcmBuffers.end();
                     ++iterator) {
                    if (iterator->first == buffer) {
                        state.playedFrames += iterator->second;
                        target.pcmBuffers.erase(iterator);
                        break;
                    }
                }
                alDeleteBuffers(1, &buffer);
            }

            ALint queued = 0;
            alGetSourcei(target.source, AL_BUFFERS_QUEUED, &queued);
            while (queued < 3 && !state.chunks.empty()) {
                std::vector<float> samples = std::move(state.chunks.front());
                state.chunks.pop_front();
                const std::uint32_t frames =
                    static_cast<std::uint32_t>(samples.size() / state.channels);
                ALuint buffer = 0;
                alGenBuffers(1, &buffer);
                if (buffer == 0) {
                    break;
                }
                alBufferData(buffer, openalFormat(state.channels), samples.data(),
                             static_cast<ALsizei>(samples.size() * sizeof(float)),
                             static_cast<ALsizei>(state.sampleRate));
                alSourceQueueBuffers(target.source, 1, &buffer);
                target.pcmBuffers.emplace_back(buffer, frames);
                ++queued;
            }
            if (queued > 0) {
                ALint sourceState = AL_STOPPED;
                alGetSourcei(target.source, AL_SOURCE_STATE, &sourceState);
                if (sourceState == AL_STOPPED || sourceState == AL_INITIAL) {
                    alSourcePlay(target.source);
                }
            }
            state.time =
                state.baseTime + static_cast<double>(state.playedFrames) / state.sampleRate;
            target.time = state.time;
            return;
        }
#endif

        const double advance =
            std::max(0.0, deltaSeconds) * static_cast<double>(state.sampleRate) * state.speed;
        const std::uint64_t available = state.pushedFrames - state.playedFrames;
        const std::uint64_t consumed =
            std::min<std::uint64_t>(available, static_cast<std::uint64_t>(std::ceil(advance)));
        state.playedFrames += consumed;
        state.chunks.clear();
        state.time = state.baseTime + static_cast<double>(state.playedFrames) / state.sampleRate;
        target.time = state.time;
    }

#if defined(HBN_HAS_OPENAL)
    bool queueStreamSamples(Voice& target, const std::span<const float> samples,
                            const std::uint16_t channels, const std::uint32_t sampleRate) {
        if (target.source == 0 || channels == 0 || samples.empty()) {
            return false;
        }
        ALuint buffer = 0;
        alGenBuffers(1, &buffer);
        if (buffer == 0) {
            return false;
        }
        alBufferData(buffer, openalFormat(channels), samples.data(),
                     static_cast<ALsizei>(samples.size() * sizeof(float)),
                     static_cast<ALsizei>(sampleRate));
        alSourceQueueBuffers(target.source, 1, &buffer);
        return true;
    }

    bool readStreamChunk(Voice& target) {
        if (target.streamDecoder) {
            if (target.streamEnded) {
                return false;
            }
            bool finished = false;
            if (!target.streamDecoder->pop(target.streamSamples, finished)) {
                target.streamEnded = finished;
                return false;
            }
            if (target.streamSamples.empty() || target.streamChannels == 0) {
                target.streamEnded = true;
                return false;
            }
            target.decodedFrames = target.streamDecoder->decodedFrames();
            return queueStreamSamples(target, target.streamSamples, target.streamChannels,
                                      target.streamSampleRate);
        }

        const Clip* source = clip(target.clip);
        if (source == nullptr || source->info.channels == 0) {
            target.streamEnded = true;
            return false;
        }
        const std::size_t total = source->samples.size();
        const std::size_t chunk =
            static_cast<std::size_t>(std::max<std::uint32_t>(1, target.chunkFrames)) *
            source->info.channels;
        if (target.streamCursor >= total) {
            if (!target.loop) {
                target.streamEnded = true;
                return false;
            }
            target.streamCursor = 0;
        }
        const std::size_t count = std::min(chunk, total - target.streamCursor);
        if (count == 0) {
            target.streamEnded = true;
            return false;
        }
        const bool queued = queueStreamSamples(
            target, std::span<const float>(source->samples.data() + target.streamCursor, count),
            source->info.channels, source->info.sampleRate);
        if (queued) {
            target.streamCursor += count;
        }
        return queued;
    }

    void refillStream(Voice& target) {
        if (target.source == 0) {
            return;
        }
        ALint queued = 0;
        alGetSourcei(target.source, AL_BUFFERS_QUEUED, &queued);
        for (ALint index = queued; index < 3; ++index) {
            if (!readStreamChunk(target)) {
                break;
            }
        }
    }

    void applyAuxiliarySend(Voice& target) {
        if (!efxAvailable_ || target.source == 0) {
            return;
        }
        const std::size_t index = busIndex(target.bus);
        const bool busEnabled = busReverbs_[index].enabled;
        const bool environmentEnabled =
            environmentAvailable_ && auxiliarySends_ >= 2 && environmentReverb_.enabled;
        if (!busEnabled && !environmentEnabled && !target.auxiliarySend &&
            !target.environmentSend) {
            return;
        }
        const ALuint busSlot = busEnabled ? effectSlots_[index] : AL_EFFECTSLOT_NULL;
        alSource3i(target.source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(busSlot), 0,
                   AL_FILTER_NULL);
        if (auxiliarySends_ >= 2) {
            const ALuint environmentSlot =
                environmentEnabled ? environmentEffectSlot_ : AL_EFFECTSLOT_NULL;
            alSource3i(target.source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(environmentSlot),
                       1, AL_FILTER_NULL);
        }
        target.auxiliarySend = busEnabled;
        target.environmentSend = environmentEnabled;
    }

    bool ensureOcclusionFilter(Voice& target) {
        if (!efxAvailable_ || target.source == 0) {
            return false;
        }
        if (target.occlusionFilter == 0) {
            efxApi_.genFilters(1, &target.occlusionFilter);
            if (target.occlusionFilter == 0) {
                return false;
            }
            efxApi_.filteri(target.occlusionFilter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
        }
        return true;
    }

    void applyDirectFilter(Voice& target) {
        if (!efxAvailable_ || target.source == 0) {
            return;
        }
        const std::size_t index = busIndex(target.bus);
        const bool busEnabled = busLowPass_[index].enabled;
        const bool occlusion = target.occlusion.amount > 0.0f;
        const bool enabled = busEnabled || occlusion;
        if (!enabled && !target.directFilter) {
            return;
        }
        ALuint filter = AL_FILTER_NULL;
        if (occlusion && ensureOcclusionFilter(target)) {
            const float gain =
                (busEnabled ? busLowPass_[index].gain : 1.0f) * target.occlusion.lowPassGain;
            const float gainHighFrequency =
                (busEnabled ? busLowPass_[index].gainHighFrequency : 1.0f) *
                target.occlusion.lowPassGainHighFrequency;
            efxApi_.filterf(target.occlusionFilter, AL_LOWPASS_GAIN, gain);
            efxApi_.filterf(target.occlusionFilter, AL_LOWPASS_GAINHF, gainHighFrequency);
            filter = target.occlusionFilter;
        } else if (busEnabled) {
            filter = filters_[index];
        }
        alSourcei(target.source, AL_DIRECT_FILTER, static_cast<ALint>(filter));
        target.directFilter = filter != AL_FILTER_NULL;
    }
#else
    void applyAuxiliarySend(Voice& target) { (void)target; }
#endif

    float effectiveGain(const Voice& target) const noexcept {
        float gain = target.volume * busGains_[busIndex(AudioBus::Master)];
        if (target.bus != AudioBus::Master) {
            gain *= busGains_[busIndex(target.bus)];
        }
        gain *= target.occlusion.gain;
        return std::max(0.0f, gain);
    }

#if defined(HBN_HAS_OPENAL)
    void applyVoice(Voice& target) {
        if (target.source == 0) {
            return;
        }
        alSourcef(target.source, AL_GAIN, effectiveGain(target));
        alSourcef(target.source, AL_PITCH, target.pitch);
        alSourcei(target.source, AL_LOOPING, target.loop && !target.streaming ? AL_TRUE : AL_FALSE);
        alSourcef(target.source, AL_REFERENCE_DISTANCE, target.minDistance);
        alSourcef(target.source, AL_MAX_DISTANCE, target.maxDistance);
        if (target.spatial) {
            alSourcef(target.source, AL_ROLLOFF_FACTOR, 1.0f);
            alSourcei(target.source, AL_SOURCE_RELATIVE, AL_FALSE);
            alSource3f(target.source, AL_POSITION, target.position.x, target.position.y,
                       target.position.z);
        } else {
            alSourcef(target.source, AL_ROLLOFF_FACTOR, 0.0f);
            alSourcei(target.source, AL_SOURCE_RELATIVE, AL_TRUE);
            alSource3f(target.source, AL_POSITION, target.pan, 0.0f, -1.0f);
        }
        applyDirectFilter(target);
        applyAuxiliarySend(target);
    }
#endif

    bool initialized_ = false;
    bool deviceAvailable_ = false;
    bool efxRequested_ = false;
    bool efxAvailable_ = false;
    bool environmentAvailable_ = false;
    std::uint32_t auxiliarySends_ = 0;
    bool hrtfRequested_ = false;
    bool hrtfAvailable_ = false;
    bool hrtfEnabled_ = false;
    std::string hrtfSpecifier_;
    Vec3 listenerPosition_{};
    Quat listenerRotation_{};
    std::array<float, kAudioBusCount> busGains_{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<AudioReverbSettings, kAudioBusCount> busReverbs_{};
    std::array<AudioLowPassSettings, kAudioBusCount> busLowPass_{};
    std::array<ReverbTransition, kAudioBusCount> reverbTransitions_{};
    std::vector<AudioEnvironmentZone> environmentZones_;
    std::int32_t activeEnvironmentZone_ = -1;
    AudioReverbPreset activeEnvironmentPreset_ = AudioReverbPreset::Off;
    float activeEnvironmentTransitionSeconds_ = 0.5f;
    AudioReverbSettings environmentReverb_{};
    ReverbTransition environmentTransition_{};
    std::vector<Clip> clips_;
    std::unordered_map<std::string, AudioClipId> clipNames_;
    std::vector<Voice> voices_;
    std::unordered_map<TimelineKey, AudioVoiceId, TimelineKeyHash> timelineVoices_;
#if defined(HBN_HAS_OPENAL)
    EfxApi efxApi_{};
    std::array<ALuint, kAudioBusCount> effectSlots_{};
    std::array<ALuint, kAudioBusCount> effects_{};
    std::array<ALuint, kAudioBusCount> filters_{};
    ALuint environmentEffectSlot_ = 0;
    ALuint environmentEffect_ = 0;
    ALCdevice* device_ = nullptr;
    ALCcontext* context_ = nullptr;
#endif
};

AudioService::AudioService() : impl_(std::make_unique<Impl>()) {}
AudioService::~AudioService() { impl_->shutdown(); }

bool AudioService::initialize(std::string* error) {
    return impl_->initialize(AudioDeviceConfig{}, error);
}
bool AudioService::initialize(const AudioDeviceConfig& config, std::string* error) {
    return impl_->initialize(config, error);
}
void AudioService::shutdown() { impl_->shutdown(); }
bool AudioService::initialized() const noexcept { return impl_->isInitialized(); }
bool AudioService::deviceAvailable() const noexcept { return impl_->hasDevice(); }
AudioDeviceInfo AudioService::deviceInfo() const { return impl_->deviceInfo(); }

AudioClipId AudioService::loadWav(const std::string_view name,
                                  const std::span<const std::byte> bytes, std::string* error) {
    if (!initialized()) {
        if (error != nullptr) {
            *error = "audio service is not initialized";
        }
        return 0;
    }
    return impl_->loadWav(name, bytes, error);
}

AudioClipId AudioService::loadWav(asset::AssetService& assets, const std::string_view location,
                                  std::string* error) {
    if (!initialized()) {
        if (error != nullptr) {
            *error = "audio service is not initialized";
        }
        return 0;
    }
    std::vector<std::byte> bytes;
    if (!impl_->readAssetBytes(assets, location, bytes, error)) {
        return 0;
    }
    return impl_->loadWav(location, std::span<const std::byte>(bytes.data(), bytes.size()), error);
}

void AudioService::unloadClip(const AudioClipId clip) { impl_->unloadClip(clip); }
AudioClipId AudioService::findClip(const std::string_view name) const noexcept {
    return impl_->findClip(name);
}
AudioClipInfo AudioService::clipInfo(const AudioClipId clip) const noexcept {
    const Impl::Clip* source = impl_->clip(clip);
    return source != nullptr ? source->info : AudioClipInfo{};
}

AudioVoiceId AudioService::play(const AudioPlayRequest& request, std::string* error) {
    return impl_->play(request, error);
}
AudioVoiceId AudioService::playStream(const AudioPlayRequest& request,
                                      const std::uint32_t chunkFrames, std::string* error) {
    return impl_->playStream(request, chunkFrames, error);
}
AudioVoiceId AudioService::playFileStream(const std::string_view path,
                                          const AudioPlayRequest& request,
                                          const std::uint32_t chunkFrames, std::string* error) {
    return impl_->playFileStream(path, request, chunkFrames, error);
}
AudioVoiceId AudioService::playMemoryStream(const std::string_view name,
                                            const std::span<const std::byte> bytes,
                                            const AudioPlayRequest& request,
                                            const std::uint32_t chunkFrames, std::string* error) {
    return impl_->playMemoryStream(name, bytes, request, chunkFrames, error);
}
AudioVoiceId AudioService::playAssetStream(asset::AssetService& assets,
                                           const std::string_view location,
                                           const AudioPlayRequest& request,
                                           const std::uint32_t chunkFrames, std::string* error) {
    return impl_->playAssetStream(assets, location, request, chunkFrames, error);
}
AudioVoiceId AudioService::playPcmStream(const AudioPcmStreamDesc& desc, std::string* error) {
    return impl_->playPcmStream(desc, error);
}
bool AudioService::pushPcm(const AudioVoiceId voice, const std::span<const float> interleaved,
                           std::string* error) {
    return impl_->pushPcm(voice, interleaved, error);
}
bool AudioService::setPcmStreamPaused(const AudioVoiceId voice, const bool paused) {
    return impl_->setPcmStreamPaused(voice, paused);
}
bool AudioService::setPcmStreamTime(const AudioVoiceId voice, const double seconds) {
    return impl_->setPcmStreamTime(voice, seconds);
}
double AudioService::pcmStreamTime(const AudioVoiceId voice) const noexcept {
    return impl_->pcmStreamTime(voice);
}
void AudioService::stop(const AudioVoiceId voice, const float fadeSeconds) {
    (void)fadeSeconds;
    impl_->stop(voice);
}
void AudioService::stopAll() { impl_->stopAll(); }
void AudioService::setVoiceTime(const AudioVoiceId voice, const double seconds) {
    impl_->setVoiceTime(voice, seconds);
}
void AudioService::setVoiceVolume(const AudioVoiceId voice, const float volume) {
    impl_->setVoiceVolume(voice, volume);
}
void AudioService::setVoicePitch(const AudioVoiceId voice, const float pitch) {
    impl_->setVoicePitch(voice, pitch);
}
void AudioService::setVoicePan(const AudioVoiceId voice, const float pan) {
    impl_->setVoicePan(voice, pan);
}
void AudioService::setVoicePosition(const AudioVoiceId voice, const Vec3 position) {
    impl_->setVoicePosition(voice, position);
}
void AudioService::setVoiceSpatial(const AudioVoiceId voice, const bool spatial) {
    impl_->setVoiceSpatial(voice, spatial);
}
void AudioService::setVoiceOcclusion(const AudioVoiceId voice,
                                     const AudioOcclusionSettings& settings) {
    impl_->setVoiceOcclusion(voice, settings);
}
AudioOcclusionSettings AudioService::voiceOcclusion(const AudioVoiceId voice) const {
    return impl_->voiceOcclusion(voice);
}
AudioVoiceInfo AudioService::voiceInfo(const AudioVoiceId voice) const noexcept {
    return impl_->voiceInfo(voice);
}
AudioStreamInfo AudioService::streamInfo(const AudioVoiceId voice) const {
    return impl_->streamInfo(voice);
}
void AudioService::setBusGain(const AudioBus bus, const float gain) {
    impl_->setBusGain(bus, gain);
}
float AudioService::busGain(const AudioBus bus) const noexcept { return impl_->busGain(bus); }
void AudioService::setBusReverb(const AudioBus bus, const AudioReverbSettings& settings) {
    impl_->setBusReverb(bus, settings);
}
void AudioService::setBusReverbPreset(const AudioBus bus, const AudioReverbPreset preset,
                                      const double transitionSeconds) {
    impl_->setBusReverbPreset(bus, preset, transitionSeconds);
}
AudioReverbSettings AudioService::busReverb(const AudioBus bus) const noexcept {
    return impl_->busReverb(bus);
}
bool AudioService::busReverbTransitioning(const AudioBus bus) const noexcept {
    return impl_->busReverbTransitioning(bus);
}
void AudioService::setBusLowPass(const AudioBus bus, const AudioLowPassSettings& settings) {
    impl_->setBusLowPass(bus, settings);
}
AudioLowPassSettings AudioService::busLowPass(const AudioBus bus) const noexcept {
    return impl_->busLowPass(bus);
}
void AudioService::setEnvironmentZones(const std::span<const AudioEnvironmentZone> zones) {
    impl_->setEnvironmentZones(zones);
}
void AudioService::clearEnvironmentZones() { impl_->clearEnvironmentZones(); }
std::size_t AudioService::environmentZoneCount() const noexcept {
    return impl_->environmentZoneCount();
}
std::int32_t AudioService::activeEnvironmentZone() const noexcept {
    return impl_->activeEnvironmentZone();
}
AudioReverbSettings AudioService::environmentReverb() const noexcept {
    return impl_->environmentReverb();
}
bool AudioService::environmentReverbTransitioning() const noexcept {
    return impl_->environmentReverbTransitioning();
}
void AudioService::setListener(const Vec3 position, const Quat rotation) noexcept {
    impl_->setListener(position, rotation);
}
void AudioService::update(const double deltaSeconds) { impl_->update(deltaSeconds); }
void AudioService::consumeTimelineEvent(const timeline::TimelineAudioEvent& event, World& world) {
    impl_->consumeTimelineEvent(event, world);
}
AudioStats AudioService::stats() const noexcept { return impl_->stats(); }

class AudioSystem::Impl {
  public:
    struct Slot {
        entt::entity entity = entt::null;
        asset::AssetGuid clip{};
        AudioClipId clipId = 0;
        AudioVoiceId voice = 0;
        bool started = false;
        bool seen = false;
    };

    explicit Impl(AudioService& service) : service_(service) {}

    void setClipResolver(ClipResolver resolver) { resolver_ = std::move(resolver); }
    void setOcclusionResolver(OcclusionResolver resolver) {
        occlusionResolver_ = std::move(resolver);
    }
    void setAssetService(asset::AssetService* assets) noexcept {
        if (assets_ == assets) {
            return;
        }
        assets_ = assets;
        clipCache_.clear();
    }

    bool update(World& world, const float deltaSeconds, std::string* error) {
        if (!service_.initialized()) {
            setError(error, "audio service is not initialized");
            return false;
        }
        if (error != nullptr) {
            error->clear();
        }
        stats_ = {};

        entt::registry& registry = world.registry();
        Vec3 listenerPosition{};
        bool hasListener = false;
        const auto listeners = registry.view<const AudioListener>();
        for (const auto [entity, listener] : listeners.each()) {
            if (!listener.enabled) {
                continue;
            }
            Vec3 position{};
            Quat rotation{};
            if (resolveWorldTransform(world, entity, position, rotation)) {
                service_.setListener(position, rotation);
                listenerPosition = position;
                hasListener = true;
                ++stats_.listenerUpdates;
            }
            break;
        }

        updateEnvironmentZones(world);

        struct Candidate {
            PersistentId id{};
            entt::entity entity = entt::null;
            Vec3 position{};
            std::int32_t priority = 0;
            float distanceSquared = 0.0f;
            bool hasTransform = false;
        };
        std::vector<Candidate> candidates;
        const auto sources = registry.view<const AudioSource>();
        candidates.reserve(sources.size());
        std::size_t activeVoices = service_.stats().voices;
        for (const auto [entity, source] : sources.each()) {
            ++stats_.sources;
            const PersistentId id = world.persistentId(entity);
            if (!id.valid()) {
                continue;
            }
            auto found = slots_.find(id);
            if (found == slots_.end()) {
                found = slots_.emplace(id, Slot{}).first;
            }
            Slot& slot = found->second;
            slot.entity = entity;
            slot.seen = true;

            if (!source.clip.valid()) {
                stopSlot(slot);
                slots_.erase(found);
                continue;
            }
            if (slot.clip != source.clip) {
                stopSlot(slot);
                slot.clip = source.clip;
                slot.clipId = 0;
                slot.started = false;
            }
            if (slot.clipId == 0) {
                slot.clipId = resolveClip(source.clip);
            }
            if (slot.clipId == 0) {
                ++stats_.missingClips;
                continue;
            }

            Vec3 position{};
            Quat rotation{};
            const bool hasTransform = resolveWorldTransform(world, entity, position, rotation);
            (void)rotation;

            if (slot.started) {
                if (const AudioVoiceInfo info = service_.voiceInfo(slot.voice); info.active) {
                    if (hasTransform) {
                        service_.setVoicePosition(slot.voice, position);
                    }
                    service_.setVoiceVolume(slot.voice, source.volume);
                    service_.setVoicePitch(slot.voice, source.pitch);
                    service_.setVoiceSpatial(slot.voice, source.spatial);
                    applyOcclusion(world, id, source, position, listenerPosition,
                                   hasListener && hasTransform, slot.voice);
                }
                continue;
            }
            if (!source.playOnAwake) {
                continue;
            }

            Candidate candidate;
            candidate.id = id;
            candidate.entity = entity;
            candidate.position = position;
            candidate.priority = source.priority;
            candidate.hasTransform = hasTransform;
            if (hasListener) {
                const float dx = position.x - listenerPosition.x;
                const float dy = position.y - listenerPosition.y;
                const float dz = position.z - listenerPosition.z;
                candidate.distanceSquared = dx * dx + dy * dy + dz * dz;
            }
            candidates.push_back(candidate);
        }

        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const Candidate& lhs, const Candidate& rhs) {
                             if (lhs.priority != rhs.priority) {
                                 return lhs.priority > rhs.priority;
                             }
                             if (lhs.distanceSquared != rhs.distanceSquared) {
                                 return lhs.distanceSquared < rhs.distanceSquared;
                             }
                             return lhs.id < rhs.id;
                         });
        for (const Candidate& candidate : candidates) {
            if (maxVoices_ != 0 && activeVoices >= maxVoices_) {
                Slot* victim = nullptr;
                std::int32_t victimPriority = std::numeric_limits<std::int32_t>::max();
                for (auto& [slotId, active] : slots_) {
                    (void)slotId;
                    if (!active.started || active.voice == 0) {
                        continue;
                    }
                    if (!service_.voiceInfo(active.voice).active) {
                        continue;
                    }
                    if (!registry.valid(active.entity)) {
                        continue;
                    }
                    const AudioSource* victimSource = registry.try_get<AudioSource>(active.entity);
                    if (victimSource != nullptr && victimSource->priority < candidate.priority &&
                        victimSource->priority < victimPriority) {
                        victim = &active;
                        victimPriority = victimSource->priority;
                    }
                }
                if (victim != nullptr) {
                    stopSlot(*victim);
                    victim->started = false;
                    --activeVoices;
                    ++stats_.preempted;
                } else {
                    ++stats_.capped;
                    ++stats_.virtualized;
                    continue;
                }
            }
            const auto found = slots_.find(candidate.id);
            if (found == slots_.end()) {
                continue;
            }
            Slot& slot = found->second;
            const auto& source = registry.get<AudioSource>(candidate.entity);
            AudioPlayRequest request;
            request.clip = slot.clipId;
            request.bus = source.bus;
            request.position = candidate.position;
            request.volume = source.volume;
            request.pitch = source.pitch;
            request.loop = source.loop;
            request.spatial = source.spatial;
            request.minDistance = source.minDistance;
            request.maxDistance = source.maxDistance;
            std::string playError;
            const AudioVoiceId voice = service_.play(request, &playError);
            if (voice == 0) {
                setError(error, playError);
                return false;
            }
            slot.voice = voice;
            slot.started = true;
            ++activeVoices;
            ++stats_.started;
            applyOcclusion(world, candidate.id, source, candidate.position, listenerPosition,
                           hasListener && candidate.hasTransform, voice);
        }

        for (auto iterator = slots_.begin(); iterator != slots_.end();) {
            Slot& slot = iterator->second;
            if (!slot.seen || !registry.valid(slot.entity) ||
                !registry.all_of<AudioSource>(slot.entity)) {
                stopSlot(slot);
                iterator = slots_.erase(iterator);
            } else {
                ++iterator;
            }
        }

        service_.update(deltaSeconds);
        stats_.voices = service_.stats().voices;
        for (auto& [id, slot] : slots_) {
            (void)id;
            slot.seen = false;
        }
        return true;
    }

    void reset() {
        for (auto& [id, slot] : slots_) {
            (void)id;
            stopSlot(slot);
        }
        slots_.clear();
        if (!environmentZones_.empty()) {
            service_.clearEnvironmentZones();
            environmentZones_.clear();
        }
        stats_ = {};
    }

    void setMaxVoices(const std::size_t maxVoices) noexcept { maxVoices_ = maxVoices; }
    void clearClipCache() noexcept {
        for (const auto& [key, clip] : clipCache_) {
            (void)key;
            service_.unloadClip(clip);
        }
        clipCache_.clear();
        for (auto& [id, slot] : slots_) {
            (void)id;
            slot.clipId = 0;
        }
    }
    void handleLocaleChanged() noexcept {
        service_.stopAll();
        clearClipCache();
        for (auto& [id, slot] : slots_) {
            (void)id;
            slot.voice = 0;
        }
    }
    const AudioSystemStats& stats() const noexcept { return stats_; }

  private:
    static void setError(std::string* error, std::string message) {
        if (error != nullptr) {
            *error = std::move(message);
        }
    }

    void stopSlot(Slot& slot) {
        if (slot.voice != 0) {
            service_.stop(slot.voice);
            slot.voice = 0;
        }
    }

    static float blendOcclusion(const float clear, const float occluded,
                                const float amount) noexcept {
        return clear + (occluded - clear) * amount;
    }

    void applyOcclusion(World& world, const PersistentId id, const AudioSource& source,
                        const Vec3 position, const Vec3 listenerPosition, const bool hasListener,
                        const AudioVoiceId voice) {
        float amount = 0.0f;
        if (source.occlusionEnabled && source.spatial && hasListener && occlusionResolver_) {
            amount = occlusionResolver_(world, id, position, listenerPosition);
            if (!std::isfinite(amount)) {
                amount = 0.0f;
            }
            amount = std::clamp(amount, 0.0f, 1.0f);
        }
        AudioOcclusionSettings settings;
        settings.amount = amount;
        settings.gain = blendOcclusion(1.0f, source.occlusionGain, amount);
        settings.lowPassGain = blendOcclusion(1.0f, source.occlusionLowPassGain, amount);
        settings.lowPassGainHighFrequency =
            blendOcclusion(1.0f, source.occlusionLowPassGainHighFrequency, amount);
        service_.setVoiceOcclusion(voice, settings);
        if (amount > 0.0f) {
            ++stats_.occludedSources;
        }
    }

    static bool sameZone(const AudioEnvironmentZone& lhs,
                         const AudioEnvironmentZone& rhs) noexcept {
        return lhs.center.x == rhs.center.x && lhs.center.y == rhs.center.y &&
               lhs.center.z == rhs.center.z && lhs.halfExtents.x == rhs.halfExtents.x &&
               lhs.halfExtents.y == rhs.halfExtents.y && lhs.halfExtents.z == rhs.halfExtents.z &&
               lhs.preset == rhs.preset && lhs.priority == rhs.priority &&
               lhs.transitionSeconds == rhs.transitionSeconds && lhs.enabled == rhs.enabled;
    }

    static bool sameZones(const std::vector<AudioEnvironmentZone>& lhs,
                          const std::vector<AudioEnvironmentZone>& rhs) noexcept {
        if (lhs.size() != rhs.size()) {
            return false;
        }
        for (std::size_t index = 0; index < lhs.size(); ++index) {
            if (!sameZone(lhs[index], rhs[index])) {
                return false;
            }
        }
        return true;
    }

    void updateEnvironmentZones(World& world) {
        entt::registry& registry = world.registry();
        const auto zones = registry.view<const AudioReverbZone>();
        std::vector<AudioEnvironmentZone> resolved;
        resolved.reserve(zones.size());
        for (const auto [entity, zone] : zones.each()) {
            if (!zone.enabled) {
                continue;
            }
            Vec3 position{};
            Quat rotation{};
            if (!resolveWorldTransform(world, entity, position, rotation)) {
                continue;
            }
            AudioEnvironmentZone item;
            item.center = position;
            item.halfExtents = zone.halfExtents;
            item.preset = zone.preset;
            item.priority = zone.priority;
            item.transitionSeconds = zone.transitionSeconds;
            resolved.push_back(item);
        }
        stats_.environmentZones = resolved.size();
        if (sameZones(resolved, environmentZones_)) {
            return;
        }
        if (resolved.empty()) {
            service_.clearEnvironmentZones();
        } else {
            service_.setEnvironmentZones(resolved);
        }
        environmentZones_ = std::move(resolved);
    }

    AudioClipId resolveClip(const asset::AssetGuid& guid) {
        if (resolver_) {
            return resolver_(guid);
        }
        if (assets_ == nullptr) {
            return 0;
        }
        const std::string key = guid.toHex();
        if (const auto found = clipCache_.find(key); found != clipCache_.end()) {
            return found->second;
        }
        const std::optional<asset::AssetInfo> info = assets_->findByGuid(guid);
        if (!info) {
            return 0;
        }
        const AudioClipId clip = service_.loadWav(*assets_, info->address);
        if (clip != 0) {
            clipCache_.emplace(key, clip);
        }
        return clip;
    }

    AudioService& service_;
    ClipResolver resolver_;
    OcclusionResolver occlusionResolver_;
    asset::AssetService* assets_ = nullptr;
    std::size_t maxVoices_ = 64;
    AudioSystemStats stats_{};
    std::unordered_map<PersistentId, Slot> slots_;
    std::unordered_map<std::string, AudioClipId> clipCache_;
    std::vector<AudioEnvironmentZone> environmentZones_;
};

AudioSystem::AudioSystem(AudioService& service) : impl_(std::make_unique<Impl>(service)) {}
AudioSystem::~AudioSystem() = default;

void AudioSystem::setClipResolver(ClipResolver resolver) {
    impl_->setClipResolver(std::move(resolver));
}
void AudioSystem::setOcclusionResolver(OcclusionResolver resolver) {
    impl_->setOcclusionResolver(std::move(resolver));
}
void AudioSystem::setAssetService(asset::AssetService* assets) noexcept {
    impl_->setAssetService(assets);
}
void AudioSystem::setMaxVoices(const std::size_t maxVoices) noexcept {
    impl_->setMaxVoices(maxVoices);
}
void AudioSystem::clearClipCache() noexcept { impl_->clearClipCache(); }
void AudioSystem::handleLocaleChanged() noexcept { impl_->handleLocaleChanged(); }
bool AudioSystem::update(World& world, std::string* error) {
    return impl_->update(world, 0.0f, error);
}
bool AudioSystem::update(World& world, const float deltaSeconds, std::string* error) {
    return impl_->update(world, deltaSeconds, error);
}
void AudioSystem::reset() noexcept { impl_->reset(); }
const AudioSystemStats& AudioSystem::stats() const noexcept { return impl_->stats(); }

} // namespace hbn::audio
