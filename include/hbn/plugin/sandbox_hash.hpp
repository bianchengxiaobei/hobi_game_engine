#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::size_t kSandboxSha256Bytes = 32;
inline constexpr std::size_t kSandboxSha256HexBytes = 64;

namespace detail {

class Sha256 {
  public:
    void update(std::span<const std::byte> bytes) noexcept {
        totalBytes_ += bytes.size();
        while (!bytes.empty()) {
            const std::size_t available = block_.size() - blockBytes_;
            const std::size_t count = bytes.size() < available ? bytes.size() : available;
            for (std::size_t index = 0; index < count; ++index) {
                block_[blockBytes_ + index] = bytes[index];
            }
            blockBytes_ += count;
            bytes = bytes.subspan(count);
            if (blockBytes_ == block_.size()) {
                transform();
            }
        }
    }

    std::string finish() noexcept {
        const std::uint64_t bitLength = totalBytes_ * 8;
        block_[blockBytes_++] = std::byte{0x80};
        if (blockBytes_ > 56) {
            while (blockBytes_ < block_.size()) {
                block_[blockBytes_++] = std::byte{0};
            }
            transform();
        }
        while (blockBytes_ < 56) {
            block_[blockBytes_++] = std::byte{0};
        }
        for (int shift = 56; shift >= 0; shift -= 8) {
            block_[blockBytes_++] = static_cast<std::byte>((bitLength >> shift) & 0xffu);
        }
        transform();

        std::string output;
        output.reserve(kSandboxSha256HexBytes);
        constexpr char kHex[] = "0123456789abcdef";
        for (const std::uint32_t value : state_) {
            for (int shift = 28; shift >= 0; shift -= 4) {
                output.push_back(kHex[(value >> shift) & 0x0fu]);
            }
        }
        return output;
    }

  private:
    void transform() noexcept {
        constexpr std::array<std::uint32_t, 64> kRound = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
            0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
            0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
            0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
            0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
            0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
        };

        std::array<std::uint32_t, 64> words{};
        for (std::size_t index = 0; index < 16; ++index) {
            words[index] =
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(block_[index * 4]))
                 << 24) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(block_[index * 4 + 1]))
                 << 16) |
                (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(block_[index * 4 + 2]))
                 << 8) |
                static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(block_[index * 4 + 3]));
        }
        for (std::size_t index = 16; index < 64; ++index) {
            const std::uint32_t s0 = std::rotr(words[index - 15], 7) ^
                                     std::rotr(words[index - 15], 18) ^ (words[index - 15] >> 3);
            const std::uint32_t s1 = std::rotr(words[index - 2], 17) ^
                                     std::rotr(words[index - 2], 19) ^ (words[index - 2] >> 10);
            words[index] = words[index - 16] + s0 + words[index - 7] + s1;
        }

        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        std::uint32_t e = state_[4];
        std::uint32_t f = state_[5];
        std::uint32_t g = state_[6];
        std::uint32_t h = state_[7];
        for (std::size_t index = 0; index < 64; ++index) {
            const std::uint32_t sum1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const std::uint32_t choose = (e & f) ^ (~e & g);
            const std::uint32_t temp1 = h + sum1 + choose + kRound[index] + words[index];
            const std::uint32_t sum0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = sum0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
        blockBytes_ = 0;
    }

    std::array<std::uint32_t, 8> state_ = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };
    std::array<std::byte, 64> block_{};
    std::size_t blockBytes_ = 0;
    std::uint64_t totalBytes_ = 0;
};

inline std::string sha256Hex(std::span<const std::byte> bytes) {
    Sha256 hash;
    hash.update(bytes);
    return hash.finish();
}

inline bool isSha256Hex(std::string_view value) noexcept {
    if (value.size() != kSandboxSha256HexBytes) {
        return false;
    }
    for (const char character : value) {
        const bool decimal = character >= '0' && character <= '9';
        const bool lower = character >= 'a' && character <= 'f';
        const bool upper = character >= 'A' && character <= 'F';
        if (!decimal && !lower && !upper) {
            return false;
        }
    }
    return true;
}

inline bool sha256HexEquals(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) {
        return false;
    }
    std::uint8_t difference = 0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const auto lower = [](const char value) {
            return value >= 'A' && value <= 'F' ? static_cast<char>(value - 'A' + 'a') : value;
        };
        difference |= static_cast<std::uint8_t>(lower(left[index]) ^ lower(right[index]));
    }
    return difference == 0;
}

} // namespace detail

inline std::string sha256Hex(std::span<const std::byte> bytes) { return detail::sha256Hex(bytes); }

inline Result<std::string> sha256FileHex(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return Result<std::string>::failure("could not open file for hashing");
    }
    detail::Sha256 hash;
    std::array<std::byte, 64 * 1024> buffer{};
    while (input) {
        input.read(reinterpret_cast<char*>(buffer.data()),
                   static_cast<std::streamsize>(buffer.size()));
        const std::streamsize bytes = input.gcount();
        if (bytes > 0) {
            hash.update(std::span<const std::byte>(buffer.data(), static_cast<std::size_t>(bytes)));
        }
    }
    if (!input.eof()) {
        return Result<std::string>::failure("could not read file for hashing");
    }
    return Result<std::string>::success(hash.finish());
}

inline bool isSha256Hex(std::string_view value) noexcept { return detail::isSha256Hex(value); }

inline bool sha256HexEquals(std::string_view left, std::string_view right) noexcept {
    return detail::sha256HexEquals(left, right);
}

} // namespace hbn::plugin::sandbox
