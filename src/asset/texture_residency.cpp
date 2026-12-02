#include <hbn/asset/texture_residency.hpp>
#include <hbn/core/log.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace hbn::asset {
namespace {

struct GuidHash {
    std::size_t operator()(const AssetGuid& guid) const noexcept {
        std::size_t hash = 1469598103934665603ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return hash;
    }
};

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::uint32_t clampMip(const std::uint32_t mip, const std::uint32_t mipCount) noexcept {
    return mipCount == 0 ? 0 : std::min(mip, mipCount - 1);
}

} // namespace

struct TextureResidencyService::Impl {
    struct Entry {
        TextureResidencyDesc desc{};
        std::uint32_t requestedMip = 0;
        std::uint32_t residentMip = 0;
        std::uint64_t lastUsedFrame = 0;
    };

    TextureResidencyConfig config{};
    std::vector<Entry> entries;
    std::unordered_map<AssetGuid, std::size_t, GuidHash> indices;
    std::vector<TextureMipUpload> uploads;
    TextureResidencyStats stats{};
    std::uint64_t frame = 0;
    std::uint32_t fullMipFallbacks = 0;
    bool fallbackLogged = false;

    std::uint32_t lastMip(const Entry& entry) const noexcept {
        return entry.desc.mipBytes.empty()
                   ? 0
                   : static_cast<std::uint32_t>(entry.desc.mipBytes.size() - 1);
    }

    bool streamingEnabled(const Entry& entry) const noexcept {
        return config.mipStreamingSupported && entry.desc.allowMipStreaming;
    }

    std::uint64_t mipBytes(const Entry& entry, const std::uint32_t mip) const noexcept {
        return entry.desc.mipBytes.empty() ? 0
                                           : entry.desc.mipBytes[clampMip(mip, lastMip(entry) + 1)];
    }

    void noteFullMipFallback() noexcept {
        ++fullMipFallbacks;
        if (!fallbackLogged) {
            fallbackLogged = true;
            HBN_LOG_WARN("asset")
                << "texture mip streaming is unavailable; uploading full mip chain";
        }
    }

    Entry* find(const AssetGuid guid) noexcept {
        const auto found = indices.find(guid);
        return found == indices.end() ? nullptr : &entries[found->second];
    }

    const Entry* find(const AssetGuid guid) const noexcept {
        const auto found = indices.find(guid);
        return found == indices.end() ? nullptr : &entries[found->second];
    }

    void touch(Entry& entry) noexcept { entry.lastUsedFrame = frame; }

    std::uint64_t bytesForPlan(const std::vector<std::uint32_t>& plan) const noexcept {
        std::uint64_t total = 0;
        for (std::size_t index = 0; index < entries.size(); ++index) {
            total += mipBytes(entries[index], plan[index]);
        }
        return total;
    }

    bool enforceTotalBudget(std::vector<std::uint32_t>& plan) noexcept {
        if (config.totalBudgetBytes == 0) {
            return false;
        }
        bool downgraded = false;
        while (bytesForPlan(plan) > config.totalBudgetBytes) {
            std::size_t victim = entries.size();
            for (std::size_t index = 0; index < entries.size(); ++index) {
                if (!streamingEnabled(entries[index]) || plan[index] >= lastMip(entries[index])) {
                    continue;
                }
                if (victim == entries.size() ||
                    entries[index].lastUsedFrame < entries[victim].lastUsedFrame) {
                    victim = index;
                }
            }
            if (victim == entries.size()) {
                break;
            }
            ++plan[victim];
            downgraded = true;
        }
        return downgraded;
    }

    bool enforceCellBudget(std::vector<std::uint32_t>& plan) noexcept {
        if (config.cellBudgetBytes == 0) {
            return false;
        }
        bool downgraded = false;
        std::unordered_map<std::uint64_t, std::uint64_t> cellBytes;
        for (std::size_t index = 0; index < entries.size(); ++index) {
            const auto& cell = entries[index].desc.cell;
            if (cell.has_value()) {
                cellBytes[*cell] += mipBytes(entries[index], plan[index]);
            }
        }

        bool changed = true;
        while (changed) {
            changed = false;
            for (const auto& [cell, bytes] : cellBytes) {
                if (bytes <= config.cellBudgetBytes) {
                    continue;
                }
                std::size_t victim = entries.size();
                for (std::size_t index = 0; index < entries.size(); ++index) {
                    if (entries[index].desc.cell != cell || !streamingEnabled(entries[index]) ||
                        plan[index] >= lastMip(entries[index])) {
                        continue;
                    }
                    if (victim == entries.size() ||
                        entries[index].lastUsedFrame < entries[victim].lastUsedFrame) {
                        victim = index;
                    }
                }
                if (victim == entries.size()) {
                    continue;
                }
                ++plan[victim];
                downgraded = true;
                changed = true;
                break;
            }
            if (changed) {
                cellBytes.clear();
                for (std::size_t index = 0; index < entries.size(); ++index) {
                    const auto& cell = entries[index].desc.cell;
                    if (cell.has_value()) {
                        cellBytes[*cell] += mipBytes(entries[index], plan[index]);
                    }
                }
            }
        }
        return downgraded;
    }
};

TextureResidencyService::TextureResidencyService() : impl_(std::make_unique<Impl>()) {}

TextureResidencyService::~TextureResidencyService() = default;

void TextureResidencyService::configure(TextureResidencyConfig config) {
    impl_->config = config;
    if (!config.mipStreamingSupported && !impl_->fallbackLogged) {
        impl_->fallbackLogged = true;
        HBN_LOG_WARN("asset") << "texture mip streaming is unavailable; uploading full mip chain";
    }
}

const TextureResidencyConfig& TextureResidencyService::config() const noexcept {
    return impl_->config;
}

bool TextureResidencyService::registerTexture(const TextureResidencyDesc& desc,
                                              std::string* error) {
    if (!desc.guid.valid()) {
        return fail(error, "texture residency requires a valid guid");
    }
    if (desc.width == 0 || desc.height == 0) {
        return fail(error, "texture residency requires non-zero dimensions");
    }
    if (desc.mipBytes.empty() || desc.mipBytes.size() > 32) {
        return fail(error, "texture residency requires 1..32 mip levels");
    }
    if (std::any_of(desc.mipBytes.begin(), desc.mipBytes.end(),
                    [](const std::uint64_t bytes) { return bytes == 0; })) {
        return fail(error, "texture residency mip size must be positive");
    }
    if (!std::isfinite(desc.importance) || desc.importance <= 0.0f) {
        return fail(error, "texture residency importance is invalid");
    }

    Impl::Entry* existing = impl_->find(desc.guid);
    if (existing == nullptr) {
        Impl::Entry entry;
        entry.desc = desc;
        entry.lastUsedFrame = impl_->frame;
        impl_->indices.emplace(desc.guid, impl_->entries.size());
        impl_->entries.push_back(std::move(entry));
        existing = &impl_->entries.back();
        if (!impl_->streamingEnabled(*existing) && desc.mipBytes.size() > 1) {
            impl_->noteFullMipFallback();
        }
    } else {
        const bool wasStreaming = impl_->streamingEnabled(*existing);
        existing->desc = desc;
        if (wasStreaming && !impl_->streamingEnabled(*existing) && desc.mipBytes.size() > 1) {
            impl_->noteFullMipFallback();
        }
        existing->requestedMip =
            clampMip(existing->requestedMip, static_cast<std::uint32_t>(desc.mipBytes.size()));
        existing->residentMip =
            clampMip(existing->residentMip, static_cast<std::uint32_t>(desc.mipBytes.size()));
        if (!impl_->streamingEnabled(*existing)) {
            existing->requestedMip = 0;
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TextureResidencyService::unregisterTexture(const AssetGuid guid) noexcept {
    const auto found = impl_->indices.find(guid);
    if (found == impl_->indices.end()) {
        return false;
    }
    const std::size_t index = found->second;
    const std::size_t last = impl_->entries.size() - 1;
    if (index != last) {
        impl_->entries[index] = std::move(impl_->entries[last]);
        impl_->indices[impl_->entries[index].desc.guid] = index;
    }
    impl_->entries.pop_back();
    impl_->indices.erase(found);
    return true;
}

bool TextureResidencyService::contains(const AssetGuid guid) const noexcept {
    return impl_->find(guid) != nullptr;
}

bool TextureResidencyService::setCell(const AssetGuid guid, const std::uint64_t cell) noexcept {
    Impl::Entry* entry = impl_->find(guid);
    if (entry == nullptr) {
        return false;
    }
    entry->desc.cell = cell;
    return true;
}

bool TextureResidencyService::clearCell(const AssetGuid guid) noexcept {
    Impl::Entry* entry = impl_->find(guid);
    if (entry == nullptr) {
        return false;
    }
    entry->desc.cell.reset();
    return true;
}

bool TextureResidencyService::setTargetMip(const AssetGuid guid, const std::uint32_t mip) noexcept {
    Impl::Entry* entry = impl_->find(guid);
    if (entry == nullptr) {
        return false;
    }
    std::uint32_t target = clampMip(mip, impl_->lastMip(*entry) + 1);
    if (!impl_->streamingEnabled(*entry)) {
        target = 0;
    }
    entry->requestedMip = target;
    impl_->touch(*entry);
    return true;
}

bool TextureResidencyService::setTargetMipByDistance(const AssetGuid guid, const float distance,
                                                     const float fullDetailDistance,
                                                     const float minimumDetailDistance) noexcept {
    Impl::Entry* entry = impl_->find(guid);
    if (entry == nullptr) {
        return false;
    }
    const std::uint32_t last = impl_->lastMip(*entry);
    std::uint32_t target = 0;
    if (last != 0 && std::isfinite(distance) && std::isfinite(fullDetailDistance) &&
        std::isfinite(minimumDetailDistance) && minimumDetailDistance > fullDetailDistance) {
        float normalized = 0.0f;
        if (distance >= minimumDetailDistance) {
            normalized = 1.0f;
        } else if (distance > fullDetailDistance) {
            normalized =
                (distance - fullDetailDistance) / (minimumDetailDistance - fullDetailDistance);
        }
        const float importance = std::clamp(entry->desc.importance, 0.25f, 4.0f);
        normalized = std::clamp(normalized / importance, 0.0f, 1.0f);
        target = static_cast<std::uint32_t>(std::lround(normalized * static_cast<float>(last)));
    }
    return setTargetMip(guid, target);
}

bool TextureResidencyService::setTargetMipByCoverage(const AssetGuid guid,
                                                     const float coverage) noexcept {
    Impl::Entry* entry = impl_->find(guid);
    if (entry == nullptr) {
        return false;
    }
    const std::uint32_t last = impl_->lastMip(*entry);
    const float importance = std::clamp(entry->desc.importance, 0.25f, 4.0f);
    const float normalized =
        std::clamp(1.0f - std::clamp(coverage, 0.0f, 1.0f), 0.0f, 1.0f) / importance;
    return setTargetMip(
        guid, static_cast<std::uint32_t>(std::lround(normalized * static_cast<float>(last))));
}

std::optional<TextureResidencyInfo>
TextureResidencyService::info(const AssetGuid guid) const noexcept {
    const Impl::Entry* entry = impl_->find(guid);
    if (entry == nullptr) {
        return std::nullopt;
    }
    TextureResidencyInfo result;
    result.guid = entry->desc.guid;
    result.usage = entry->desc.usage;
    result.cell = entry->desc.cell;
    result.width = entry->desc.width;
    result.height = entry->desc.height;
    result.mipCount = static_cast<std::uint32_t>(entry->desc.mipBytes.size());
    result.requestedMip = entry->requestedMip;
    result.residentMip = entry->residentMip;
    result.importance = entry->desc.importance;
    result.residentBytes = impl_->mipBytes(*entry, entry->residentMip);
    result.lastUsedFrame = entry->lastUsedFrame;
    return result;
}

const std::vector<TextureMipUpload>& TextureResidencyService::update() {
    ++impl_->frame;
    impl_->uploads.clear();
    impl_->stats = {};
    impl_->stats.registered = impl_->entries.size();
    impl_->stats.deferredUploads = 0;
    impl_->stats.forcedDowngrades = 0;
    impl_->stats.fullMipFallbacks = impl_->fullMipFallbacks;

    std::vector<std::uint32_t> plan(impl_->entries.size());
    for (std::size_t index = 0; index < impl_->entries.size(); ++index) {
        plan[index] = impl_->entries[index].requestedMip;
    }

    const bool totalDowngrade = impl_->enforceTotalBudget(plan);
    const bool cellDowngrade = impl_->enforceCellBudget(plan);
    if (totalDowngrade || cellDowngrade) {
        for (std::size_t index = 0; index < impl_->entries.size(); ++index) {
            if (plan[index] > impl_->entries[index].requestedMip) {
                ++impl_->stats.forcedDowngrades;
            }
        }
    }

    for (std::size_t index = 0; index < impl_->entries.size(); ++index) {
        Impl::Entry& entry = impl_->entries[index];
        if (plan[index] <= entry.residentMip) {
            continue;
        }
        const std::uint32_t previous = entry.residentMip;
        const std::uint64_t oldBytes = impl_->mipBytes(entry, previous);
        entry.residentMip = plan[index];
        const std::uint64_t newBytes = impl_->mipBytes(entry, entry.residentMip);
        impl_->stats.uploads++;
        impl_->stats.uploadBytes += newBytes;
        impl_->stats.uploadMs +=
            impl_->config.uploadBytesPerMs > 0.0
                ? static_cast<double>(newBytes) / impl_->config.uploadBytesPerMs
                : 0.0;
        impl_->stats.evictions++;
        impl_->stats.evictedBytes += oldBytes > newBytes ? oldBytes - newBytes : 0;
        impl_->uploads.push_back(
            TextureMipUpload{entry.desc.guid, entry.residentMip, previous, newBytes, true});
    }

    std::vector<std::size_t> refinements;
    for (std::size_t index = 0; index < impl_->entries.size(); ++index) {
        if (plan[index] < impl_->entries[index].residentMip) {
            refinements.push_back(index);
        }
    }
    std::stable_sort(refinements.begin(), refinements.end(),
                     [this](const std::size_t lhs, const std::size_t rhs) {
                         const auto& left = impl_->entries[lhs];
                         const auto& right = impl_->entries[rhs];
                         if (left.desc.importance != right.desc.importance) {
                             return left.desc.importance > right.desc.importance;
                         }
                         return left.lastUsedFrame < right.lastUsedFrame;
                     });

    for (const std::size_t index : refinements) {
        Impl::Entry& entry = impl_->entries[index];
        const std::uint64_t bytes = impl_->mipBytes(entry, plan[index]);
        if (impl_->config.uploadBudgetBytes != 0 &&
            impl_->stats.uploadBytes + bytes > impl_->config.uploadBudgetBytes) {
            ++impl_->stats.deferredUploads;
            continue;
        }
        const double costMs = impl_->config.uploadBytesPerMs > 0.0
                                  ? static_cast<double>(bytes) / impl_->config.uploadBytesPerMs
                                  : 0.0;
        if (impl_->config.uploadBudgetMs > 0.0 &&
            impl_->stats.uploadMs + costMs > impl_->config.uploadBudgetMs) {
            ++impl_->stats.deferredUploads;
            continue;
        }
        if (impl_->config.maxUploadsPerFrame != 0 &&
            impl_->stats.uploads >= impl_->config.maxUploadsPerFrame) {
            ++impl_->stats.deferredUploads;
            continue;
        }
        const std::uint32_t previous = entry.residentMip;
        entry.residentMip = plan[index];
        impl_->stats.uploads++;
        impl_->stats.uploadBytes += bytes;
        impl_->stats.uploadMs += costMs;
        impl_->uploads.push_back(
            TextureMipUpload{entry.desc.guid, entry.residentMip, previous, bytes, false});
    }

    std::uint64_t resident = 0;
    for (const Impl::Entry& entry : impl_->entries) {
        resident += impl_->mipBytes(entry, entry.residentMip);
    }
    impl_->stats.residentBytes = resident;
    impl_->stats.registered = impl_->entries.size();
    return impl_->uploads;
}

const TextureResidencyStats& TextureResidencyService::stats() const noexcept {
    return impl_->stats;
}

void TextureResidencyService::clear() noexcept {
    impl_->entries.clear();
    impl_->indices.clear();
    impl_->uploads.clear();
    impl_->stats = {};
    impl_->frame = 0;
    impl_->fullMipFallbacks = 0;
}

} // namespace hbn::asset
