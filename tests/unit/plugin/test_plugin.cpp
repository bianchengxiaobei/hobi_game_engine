#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/platform/platform.hpp>
#include <hbn/plugin/foreign_component_store.hpp>
#include <hbn/plugin/plugin_host.hpp>
#include <hbn/plugin/plugin_library_cache.hpp>
#include <hbn/plugin/sandbox_asset_bridge.hpp>
#include <hbn/plugin/sandbox_command_queue.hpp>
#include <hbn/plugin/sandbox_component_snapshot.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_host_process.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>
#include <hbn/plugin/sandbox_path.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>
#include <hbn/plugin/sandbox_world_applier.hpp>
#include <hbn/world/world.hpp>

#include "hello_component.h"

namespace {

struct TestPod {
    int value = 0;
    float scale = 0.0f;
};

bool isNull(entt::entity entity) { return entity == entt::null; }

} // namespace

TEST_CASE("foreign component store registers, overwrites, and releases POD values") {
    hbn::plugin::ForeignComponentStore store;
    const hbn::plugin::ForeignComponentType type{42, "TestPod", sizeof(TestPod), alignof(TestPod),
                                                 1,  0};
    REQUIRE(store.registerType(type));
    CHECK_FALSE(store.registerType(type));
    CHECK(store.hasType(42));
    CHECK(store.typeCount() == 1);

    TestPod first{7, 1.5f};
    REQUIRE(store.add(10, 42, &first));
    auto* value = static_cast<TestPod*>(store.get(10, 42));
    REQUIRE(value != nullptr);
    CHECK(value->value == 7);
    CHECK(store.allocatedBytes() == sizeof(TestPod));
    const std::vector<hbn::plugin::ForeignComponentAllocation> allocations = store.allocations();
    REQUIRE(allocations.size() == 1);
    CHECK(allocations[0].count == 1);
    CHECK(allocations[0].bytes == sizeof(TestPod));
    value->value = 9;

    const TestPod second{11, 2.5f};
    REQUIRE(store.add(10, 42, &second));
    value = static_cast<TestPod*>(store.get(10, 42));
    REQUIRE(value != nullptr);
    CHECK(value->value == 11);
    CHECK(store.entityCount() == 1);

    CHECK(store.remove(10, 42));
    CHECK_FALSE(store.remove(10, 42));
    CHECK(store.get(10, 42) == nullptr);
    CHECK(store.entityCount() == 0);
    CHECK(store.allocatedBytes() == 0);
    CHECK(store.allocations()[0].count == 0);

    REQUIRE(store.add(11, 42, &first));
    CHECK(store.unregisterType(42));
    CHECK_FALSE(store.unregisterType(42));
    CHECK(store.typeCount() == 0);
    CHECK(store.entityCount() == 0);
    CHECK(store.allocatedBytes() == 0);
}

TEST_CASE("foreign component store rejects invalid type descriptions") {
    hbn::plugin::ForeignComponentStore store;

    hbn::plugin::ForeignComponentType noId{0, "NoId", 4, 4, 1, 0};
    hbn::plugin::ForeignComponentType noSize{1, "NoSize", 0, 4, 1, 0};
    hbn::plugin::ForeignComponentType badAlignment{2, "BadAlignment", 4, 3, 1, 0};

    CHECK_FALSE(store.registerType(noId));
    CHECK_FALSE(store.registerType(noSize));
    CHECK_FALSE(store.registerType(badAlignment));
    CHECK(store.typeCount() == 0);
}

#if defined(_WIN32)
TEST_CASE("plugin loads, runs its system, and unloads cleanly") {
    hbn::World world;
    hbn::plugin::PluginHost host(world);

    const auto loadResult = host.load(HBN_HELLO_PLUGIN);
    REQUIRE(loadResult.hasValue());
    CHECK(host.loaded());
    CHECK(host.components().typeCount() == 1);
    CHECK(host.assetTypeCount() == 1);
    REQUIRE(host.createdEntities().size() == 1);

    const HbnEntity entity = host.createdEntities()[0];
    CHECK(isNull(world.lookup(hbn::PersistentId{entity})));
    world.endFrame();
    CHECK_FALSE(isNull(world.lookup(hbn::PersistentId{entity})));

    auto* spin = static_cast<HelloSpin*>(host.components().get(entity, hello_spin_type_id()));
    REQUIRE(spin != nullptr);
    CHECK(spin->angle == 0.0f);

    world.runFrame(0.5f);
    spin = static_cast<HelloSpin*>(host.components().get(entity, hello_spin_type_id()));
    REQUIRE(spin != nullptr);
    CHECK(spin->angle > 0.0f);

    host.unload();
    CHECK_FALSE(host.loaded());
    CHECK(host.createdEntities().empty());
    CHECK(host.components().typeCount() == 0);
    CHECK(host.assetTypeCount() == 0);
    CHECK(world.scheduler().size() == 0);

    world.endFrame();
    CHECK(isNull(world.lookup(hbn::PersistentId{entity})));

    REQUIRE(host.load(HBN_HELLO_PLUGIN).hasValue());
    CHECK(host.loaded());
    host.unload();
}

TEST_CASE("plugin with an incompatible API version is rejected") {
    hbn::World world;
    hbn::plugin::PluginHost host(world);

    const auto result = host.load(HBN_BAD_API_PLUGIN);
    CHECK_FALSE(result.hasValue());
    CHECK(result.error().find("API version") != std::string::npos);
    CHECK_FALSE(host.loaded());
    CHECK(world.scheduler().size() == 0);
}

TEST_CASE("plugin load/unload cycles release all registrations") {
    hbn::World world;
    hbn::plugin::PluginHost host(world);

    for (int cycle = 0; cycle < 10; ++cycle) {
        REQUIRE(host.load(HBN_HELLO_PLUGIN).hasValue());
        world.endFrame();
        REQUIRE(host.createdEntities().size() == 1);
        const HbnEntity entityId = host.createdEntities()[0];
        const entt::entity entity = world.lookup(hbn::PersistentId{entityId});
        REQUIRE_FALSE(isNull(entity));
        CHECK(world.registry().valid(entity));

        host.unload();
        world.endFrame();

        CHECK_FALSE(host.loaded());
        CHECK(host.createdEntities().empty());
        CHECK(host.components().typeCount() == 0);
        CHECK(host.components().entityCount() == 0);
        CHECK(host.assetTypeCount() == 0);
        CHECK(world.scheduler().size() == 0);
        CHECK(isNull(world.lookup(hbn::PersistentId{entityId})));
        CHECK_FALSE(world.registry().valid(entity));
    }
}
#endif

namespace {

std::vector<std::byte> frameBytes(hbn::plugin::sandbox::IpcMessageType type, std::uint64_t sequence,
                                  std::uint32_t flags, std::span<const std::byte> payload) {
    auto encoded = hbn::plugin::sandbox::encodeFrame(type, sequence, flags, payload);
    REQUIRE(encoded.hasValue());
    return std::move(encoded.value());
}

} // namespace

TEST_CASE("sandbox ipc frame round trips fixed header and payload") {
    const std::vector<std::byte> payload{std::byte{0x10}, std::byte{0x20}, std::byte{0x30}};
    auto encoded = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::BeginFrame, 42, 7, payload);
    REQUIRE(encoded.hasValue());
    CHECK(encoded.value().size() == hbn::plugin::sandbox::kIpcHeaderBytes + payload.size());

    auto decoded = hbn::plugin::sandbox::decodeFrame(encoded.value());
    REQUIRE(decoded.hasValue());
    CHECK(decoded.value().consumedBytes == encoded.value().size());
    CHECK(decoded.value().frame.header.magic == hbn::plugin::sandbox::kIpcMagic);
    CHECK(decoded.value().frame.header.version == hbn::plugin::sandbox::kIpcVersion);
    CHECK(decoded.value().frame.header.type == hbn::plugin::sandbox::IpcMessageType::BeginFrame);
    CHECK(decoded.value().frame.header.flags == 7);
    CHECK(decoded.value().frame.header.sequence == 42);
    CHECK(decoded.value().frame.header.payloadBytes == payload.size());
    CHECK(decoded.value().frame.payload == payload);
}

TEST_CASE("sandbox ipc rejects malformed frames") {
    const std::vector<std::byte> payload{std::byte{0x01}, std::byte{0x02}};
    auto encoded =
        hbn::plugin::sandbox::encodeFrame(hbn::plugin::sandbox::IpcMessageType::Log, 1, 0, payload);
    REQUIRE(encoded.hasValue());

    auto truncatedHeader =
        hbn::plugin::sandbox::decodeFrame(std::span<const std::byte>(encoded.value().data(), 8));
    REQUIRE_FALSE(truncatedHeader.hasValue());
    CHECK(truncatedHeader.error().find("header") != std::string::npos);

    auto badMagicBytes = encoded.value();
    badMagicBytes[0] = std::byte{0};
    auto badMagic = hbn::plugin::sandbox::decodeFrame(badMagicBytes);
    REQUIRE_FALSE(badMagic.hasValue());
    CHECK(badMagic.error().find("magic") != std::string::npos);

    auto badVersionBytes = encoded.value();
    badVersionBytes[4] = std::byte{2};
    auto badVersion = hbn::plugin::sandbox::decodeFrame(badVersionBytes);
    REQUIRE_FALSE(badVersion.hasValue());
    CHECK(badVersion.error().find("version") != std::string::npos);

    auto oversizedBytes = encoded.value();
    const std::uint32_t oversized = hbn::plugin::sandbox::kIpcMaxPayloadBytes + 1u;
    oversizedBytes[20] = static_cast<std::byte>(oversized & 0xffu);
    oversizedBytes[21] = static_cast<std::byte>((oversized >> 8u) & 0xffu);
    oversizedBytes[22] = static_cast<std::byte>((oversized >> 16u) & 0xffu);
    oversizedBytes[23] = static_cast<std::byte>((oversized >> 24u) & 0xffu);
    auto oversizedResult = hbn::plugin::sandbox::decodeFrame(oversizedBytes);
    REQUIRE_FALSE(oversizedResult.hasValue());
    CHECK(oversizedResult.error().find("large") != std::string::npos);

    auto truncatedPayload = hbn::plugin::sandbox::decodeFrame(
        std::span<const std::byte>(encoded.value().data(), encoded.value().size() - 1));
    REQUIRE_FALSE(truncatedPayload.hasValue());
    CHECK(truncatedPayload.error().find("payload") != std::string::npos);

    auto badChecksumBytes = encoded.value();
    badChecksumBytes.back() = std::byte{0x7f};
    auto badChecksum = hbn::plugin::sandbox::decodeFrame(badChecksumBytes);
    REQUIRE_FALSE(badChecksum.hasValue());
    CHECK(badChecksum.error().find("checksum") != std::string::npos);
}

TEST_CASE("sandbox ipc decodes frames from a stream") {
    const std::vector<std::byte> firstPayload{std::byte{0xaa}};
    const std::vector<std::byte> secondPayload{std::byte{0xbb}, std::byte{0xcc}};
    const std::vector<std::byte> first =
        frameBytes(hbn::plugin::sandbox::IpcMessageType::Hello, 1, 0, firstPayload);
    const std::vector<std::byte> second =
        frameBytes(hbn::plugin::sandbox::IpcMessageType::Ack, 2, 1, secondPayload);

    std::vector<std::byte> stream = first;
    stream.insert(stream.end(), second.begin(), second.end());

    auto firstDecoded = hbn::plugin::sandbox::decodeFrame(stream);
    REQUIRE(firstDecoded.hasValue());
    CHECK(firstDecoded.value().frame.header.type == hbn::plugin::sandbox::IpcMessageType::Hello);
    CHECK(firstDecoded.value().consumedBytes == first.size());

    auto secondDecoded = hbn::plugin::sandbox::decodeFrame(
        std::span<const std::byte>(stream.data() + firstDecoded.value().consumedBytes,
                                   stream.size() - firstDecoded.value().consumedBytes));
    REQUIRE(secondDecoded.hasValue());
    CHECK(secondDecoded.value().frame.header.type == hbn::plugin::sandbox::IpcMessageType::Ack);
    CHECK(secondDecoded.value().frame.header.sequence == 2);
    CHECK(secondDecoded.value().frame.payload == secondPayload);
}

TEST_CASE("sandbox protocol fuzz corpus preserves decoder invariants") {
    struct Rng {
        std::uint64_t state = 0x9e3779b97f4a7c15ull;

        std::uint32_t next() {
            state ^= state << 13u;
            state ^= state >> 7u;
            state ^= state << 17u;
            return static_cast<std::uint32_t>(state);
        }
    } rng;

    auto randomBytes = [&rng](const std::size_t maximum) {
        std::vector<std::byte> bytes(rng.next() % (maximum + 1));
        for (std::byte& value : bytes) {
            value = static_cast<std::byte>(rng.next() & 0xffu);
        }
        return bytes;
    };

    for (int iteration = 0; iteration < 512; ++iteration) {
        std::vector<std::byte> bytes = randomBytes(512);
        const auto decoded = hbn::plugin::sandbox::decodeFrame(bytes);
        if (decoded.hasValue()) {
            CHECK(decoded.value().consumedBytes <= bytes.size());
            CHECK(decoded.value().frame.header.payloadBytes ==
                  decoded.value().frame.payload.size());
            CHECK(decoded.value().consumedBytes ==
                  hbn::plugin::sandbox::kIpcHeaderBytes + decoded.value().frame.payload.size());
        }

        const auto command = hbn::plugin::sandbox::decodeSandboxCommand(bytes);
        if (command.hasValue()) {
            CHECK(command.value().payload.size() <= bytes.size());
        }
        const auto snapshot = hbn::plugin::sandbox::decodeSandboxComponentSnapshot(bytes);
        if (snapshot.hasValue()) {
            CHECK(snapshot.value().size() <=
                  hbn::plugin::sandbox::kSandboxComponentSnapshotMaxEntries);
        }

        hbn::plugin::sandbox::IpcFrameStreamDecoder stream;
        std::size_t offset = 0;
        bool streamFailed = false;
        while (offset < bytes.size()) {
            std::size_t chunk = 1 + rng.next() % 17;
            if (chunk > bytes.size() - offset) {
                chunk = bytes.size() - offset;
            }
            const auto appended =
                stream.append(std::span<const std::byte>(bytes.data() + offset, chunk));
            if (!appended.hasValue()) {
                streamFailed = true;
                break;
            }
            offset += chunk;
            for (;;) {
                const auto frame = stream.next();
                if (!frame.hasValue()) {
                    streamFailed = true;
                    break;
                }
                if (!frame.value().has_value()) {
                    break;
                }
                CHECK(frame.value()->consumedBytes <= bytes.size());
                CHECK(frame.value()->frame.header.payloadBytes ==
                      frame.value()->frame.payload.size());
            }
            if (streamFailed) {
                break;
            }
        }
    }

    for (int iteration = 0; iteration < 512; ++iteration) {
        const std::vector<std::byte> payload = randomBytes(64);
        const auto encoded = hbn::plugin::sandbox::encodeFrame(
            static_cast<hbn::plugin::sandbox::IpcMessageType>(1 + rng.next() % 11), rng.next(), 0,
            payload);
        REQUIRE(encoded.hasValue());
        std::vector<std::byte> mutated = encoded.value();
        const std::size_t flips = 1 + rng.next() % 4;
        for (std::size_t index = 0; index < flips; ++index) {
            const std::size_t position = rng.next() % mutated.size();
            const unsigned bit = 1u << (rng.next() % 8u);
            mutated[position] =
                static_cast<std::byte>(std::to_integer<unsigned>(mutated[position]) ^ bit);
        }
        const auto decoded = hbn::plugin::sandbox::decodeFrame(mutated);
        if (decoded.hasValue()) {
            CHECK(decoded.value().consumedBytes <= mutated.size());
            CHECK(decoded.value().frame.header.payloadBytes ==
                  decoded.value().frame.payload.size());
        }
    }
}

TEST_CASE("sandbox hello round trips and validates the handshake") {
    hbn::plugin::sandbox::SandboxHello hello;
    hello.protocolVersion = hbn::plugin::sandbox::kSandboxProtocolVersion;
    hello.abiVersion = 1;
    hello.sessionId = 0x1122334455667788ull;
    hello.pluginHash = 0xaabbccddeeff0011ull;
    hello.processId = 1234;
    hello.status = hbn::plugin::sandbox::SandboxHelloStatus::Ok;

    const auto encoded = hbn::plugin::sandbox::encodeSandboxHello(hello);
    REQUIRE(encoded.hasValue());
    CHECK(encoded.value().size() == hbn::plugin::sandbox::kSandboxHelloBytes);

    const auto decoded = hbn::plugin::sandbox::decodeSandboxHello(encoded.value());
    REQUIRE(decoded.hasValue());
    CHECK(decoded.value().protocolVersion == hello.protocolVersion);
    CHECK(decoded.value().abiVersion == hello.abiVersion);
    CHECK(decoded.value().sessionId == hello.sessionId);
    CHECK(decoded.value().pluginHash == hello.pluginHash);
    CHECK(decoded.value().processId == hello.processId);
    CHECK(decoded.value().status == hello.status);

    hbn::plugin::sandbox::SandboxHandshakeExpectation expected;
    expected.abiVersion = 1;
    expected.sessionId = hello.sessionId;
    expected.pluginHash = hello.pluginHash;
    expected.processId = hello.processId;
    CHECK(hbn::plugin::sandbox::validateSandboxHello(decoded.value(), expected).hasValue());
}

TEST_CASE("sandbox hello rejects handshake mismatches") {
    hbn::plugin::sandbox::SandboxHello hello;
    hello.abiVersion = 1;
    hello.sessionId = 7;
    hello.pluginHash = 9;
    hello.processId = 11;
    hello.status = hbn::plugin::sandbox::SandboxHelloStatus::Ok;

    hbn::plugin::sandbox::SandboxHandshakeExpectation expected;
    expected.abiVersion = 1;
    expected.sessionId = 7;
    expected.pluginHash = 9;
    expected.processId = 11;

    auto wrongSize = hbn::plugin::sandbox::encodeSandboxHello(hello).value();
    wrongSize.pop_back();
    const auto sizeResult = hbn::plugin::sandbox::decodeSandboxHello(wrongSize);
    REQUIRE_FALSE(sizeResult.hasValue());
    CHECK(sizeResult.error().find("size") != std::string::npos);

    auto wrongProtocol = hello;
    wrongProtocol.protocolVersion = 2;
    CHECK_FALSE(hbn::plugin::sandbox::validateSandboxHello(wrongProtocol, expected).hasValue());

    auto wrongAbi = hello;
    wrongAbi.abiVersion = 2;
    CHECK_FALSE(hbn::plugin::sandbox::validateSandboxHello(wrongAbi, expected).hasValue());

    auto wrongSession = hello;
    wrongSession.sessionId = 8;
    CHECK_FALSE(hbn::plugin::sandbox::validateSandboxHello(wrongSession, expected).hasValue());

    auto wrongHash = hello;
    wrongHash.pluginHash = 10;
    CHECK_FALSE(hbn::plugin::sandbox::validateSandboxHello(wrongHash, expected).hasValue());

    auto wrongProcess = hello;
    wrongProcess.processId = 12;
    CHECK_FALSE(hbn::plugin::sandbox::validateSandboxHello(wrongProcess, expected).hasValue());

    auto badStatus = hello;
    badStatus.status = hbn::plugin::sandbox::SandboxHelloStatus::InternalError;
    const auto statusResult = hbn::plugin::sandbox::validateSandboxHello(badStatus, expected);
    REQUIRE_FALSE(statusResult.hasValue());
    CHECK(statusResult.error().find("status") != std::string::npos);
}

TEST_CASE("sandbox event wire round trips typed events") {
    const hbn::plugin::sandbox::SandboxLogEvent log{hbn::plugin::sandbox::SandboxLogLevel::Warn,
                                                    "sandbox", "quota nearly exhausted"};
    const auto logPayload = hbn::plugin::sandbox::encodeSandboxEvent(log);
    REQUIRE(logPayload.hasValue());
    const auto decodedLog = hbn::plugin::sandbox::decodeSandboxEvent(logPayload.value());
    REQUIRE(decodedLog.hasValue());
    REQUIRE(std::holds_alternative<hbn::plugin::sandbox::SandboxLogEvent>(decodedLog.value()));
    const auto& parsedLog = std::get<hbn::plugin::sandbox::SandboxLogEvent>(decodedLog.value());
    CHECK(parsedLog.level == hbn::plugin::sandbox::SandboxLogLevel::Warn);
    CHECK(parsedLog.category == "sandbox");
    CHECK(parsedLog.message == "quota nearly exhausted");

    const auto logFrame = hbn::plugin::sandbox::encodeSandboxEventFrame(log, 4, 2);
    REQUIRE(logFrame.hasValue());
    const auto decodedFrame = hbn::plugin::sandbox::decodeFrame(logFrame.value());
    REQUIRE(decodedFrame.hasValue());
    CHECK(decodedFrame.value().frame.header.type == hbn::plugin::sandbox::IpcMessageType::Log);
    const auto frameEvent =
        hbn::plugin::sandbox::decodeSandboxEventFrame(decodedFrame.value().frame);
    REQUIRE(frameEvent.hasValue());
    CHECK(std::get<hbn::plugin::sandbox::SandboxLogEvent>(frameEvent.value()).message ==
          log.message);

    const hbn::plugin::sandbox::SandboxHeartbeatEvent heartbeat{123, 9};
    const auto heartbeatPayload = hbn::plugin::sandbox::encodeSandboxEvent(heartbeat);
    REQUIRE(heartbeatPayload.hasValue());
    const auto decodedHeartbeat =
        hbn::plugin::sandbox::decodeSandboxEvent(heartbeatPayload.value());
    REQUIRE(decodedHeartbeat.hasValue());
    const auto& parsedHeartbeat =
        std::get<hbn::plugin::sandbox::SandboxHeartbeatEvent>(decodedHeartbeat.value());
    CHECK(parsedHeartbeat.tick == 123);
    CHECK(parsedHeartbeat.frame == 9);

    const hbn::plugin::sandbox::SandboxStopEvent stop{7, "host requested stop"};
    const auto stopPayload = hbn::plugin::sandbox::encodeSandboxEvent(stop);
    REQUIRE(stopPayload.hasValue());
    const auto decodedStop = hbn::plugin::sandbox::decodeSandboxEvent(stopPayload.value());
    REQUIRE(decodedStop.hasValue());
    const auto& parsedStop = std::get<hbn::plugin::sandbox::SandboxStopEvent>(decodedStop.value());
    CHECK(parsedStop.code == 7);
    CHECK(parsedStop.reason == "host requested stop");

    const hbn::plugin::sandbox::SandboxErrorEvent error{9, "bad command"};
    const auto errorPayload = hbn::plugin::sandbox::encodeSandboxEvent(error);
    REQUIRE(errorPayload.hasValue());
    const auto decodedError = hbn::plugin::sandbox::decodeSandboxEvent(errorPayload.value());
    REQUIRE(decodedError.hasValue());
    const auto& parsedError =
        std::get<hbn::plugin::sandbox::SandboxErrorEvent>(decodedError.value());
    CHECK(parsedError.code == 9);
    CHECK(parsedError.message == "bad command");
}

TEST_CASE("sandbox event wire rejects malformed and oversized events") {
    const hbn::plugin::sandbox::SandboxLogEvent log{hbn::plugin::sandbox::SandboxLogLevel::Info,
                                                    "cat", "message"};
    const auto payload = hbn::plugin::sandbox::encodeSandboxEvent(log);
    REQUIRE(payload.hasValue());

    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxEvent(
                    std::span<const std::byte>(payload.value().data(), 8))
                    .hasValue());

    std::vector<std::byte> badMagic = payload.value();
    badMagic[0] = std::byte{0};
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxEvent(badMagic).hasValue());

    std::vector<std::byte> badVersion = payload.value();
    badVersion[4] = std::byte{2};
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxEvent(badVersion).hasValue());

    std::vector<std::byte> badKind = payload.value();
    hbn::plugin::sandbox::detail::writeU16(badKind.data() + 6, 99);
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxEvent(badKind).hasValue());

    std::vector<std::byte> badSize = payload.value();
    hbn::plugin::sandbox::detail::writeU32(badSize.data() + 8,
                                           static_cast<std::uint32_t>(badSize.size()));
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxEvent(badSize).hasValue());

    std::vector<std::byte> trailing = payload.value();
    trailing.push_back(std::byte{0});
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxEvent(trailing).hasValue());

    auto oversized = log;
    oversized.message.assign(hbn::plugin::sandbox::kSandboxLogMaxMessageBytes + 1, 'x');
    CHECK_FALSE(hbn::plugin::sandbox::encodeSandboxEvent(oversized).hasValue());
}

TEST_CASE("sandbox event stream decodes ordered typed events") {
    const auto logFrame = hbn::plugin::sandbox::encodeSandboxEventFrame(
        hbn::plugin::sandbox::SandboxLogEvent{hbn::plugin::sandbox::SandboxLogLevel::Info,
                                              "sandbox", "ready"},
        10, 0);
    const auto heartbeatFrame = hbn::plugin::sandbox::encodeSandboxEventFrame(
        hbn::plugin::sandbox::SandboxHeartbeatEvent{11, 3}, 12, 0);
    REQUIRE(logFrame.hasValue());
    REQUIRE(heartbeatFrame.hasValue());

    hbn::plugin::sandbox::SandboxEventStreamDecoder stream;
    const std::size_t split = logFrame.value().size() / 2;
    REQUIRE(stream.append(std::span<const std::byte>(logFrame.value().data(), split)).hasValue());
    CHECK_FALSE(stream.next().value().has_value());
    REQUIRE(stream
                .append(std::span<const std::byte>(logFrame.value().data() + split,
                                                   logFrame.value().size() - split))
                .hasValue());
    REQUIRE(stream
                .append(std::span<const std::byte>(heartbeatFrame.value().data(),
                                                   heartbeatFrame.value().size()))
                .hasValue());

    const auto first = stream.next();
    REQUIRE(first.hasValue());
    REQUIRE(first.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxLogEvent>(first.value().value()));
    const auto second = stream.next();
    REQUIRE(second.hasValue());
    REQUIRE(second.value().has_value());
    CHECK(std::holds_alternative<hbn::plugin::sandbox::SandboxHeartbeatEvent>(
        second.value().value()));
    const auto end = stream.next();
    REQUIRE(end.hasValue());
    CHECK_FALSE(end.value().has_value());

    const auto ackFrame =
        hbn::plugin::sandbox::encodeFrame(hbn::plugin::sandbox::IpcMessageType::Ack, 13, 0, {});
    REQUIRE(ackFrame.hasValue());
    REQUIRE(
        stream.append(std::span<const std::byte>(ackFrame.value().data(), ackFrame.value().size()))
            .hasValue());
    CHECK_FALSE(stream.next().hasValue());
}

TEST_CASE("sandbox event stream rejects non-increasing sequences") {
    const auto first = hbn::plugin::sandbox::encodeSandboxEventFrame(
        hbn::plugin::sandbox::SandboxHeartbeatEvent{1, 1}, 20, 0);
    const auto duplicate = hbn::plugin::sandbox::encodeSandboxEventFrame(
        hbn::plugin::sandbox::SandboxHeartbeatEvent{2, 2}, 20, 0);
    REQUIRE(first.hasValue());
    REQUIRE(duplicate.hasValue());

    hbn::plugin::sandbox::SandboxEventStreamDecoder stream;
    REQUIRE(stream.append(std::span<const std::byte>(first.value().data(), first.value().size()))
                .hasValue());
    CHECK(stream.next().hasValue());
    REQUIRE(
        stream
            .append(std::span<const std::byte>(duplicate.value().data(), duplicate.value().size()))
            .hasValue());
    CHECK_FALSE(stream.next().hasValue());
}

TEST_CASE("sandbox command queue preserves valid command order") {
    hbn::plugin::sandbox::SandboxCommandQueue queue(
        {}, [](std::uint64_t entity) { return entity == 5; },
        [](std::uint64_t typeId, std::uint32_t bytes) { return typeId == 7 && bytes <= 4; });

    hbn::plugin::sandbox::SandboxCommand create;
    create.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(queue.push(create).hasValue());

    hbn::plugin::sandbox::SandboxCommand add;
    add.kind = hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
    add.entity = 5;
    add.typeId = 7;
    add.payload = {std::byte{1}, std::byte{2}};
    REQUIRE(queue.push(add).hasValue());

    hbn::plugin::sandbox::SandboxCommand set;
    set.kind = hbn::plugin::sandbox::SandboxCommandKind::SetComponent;
    set.entity = 5;
    set.typeId = 7;
    set.payload = {std::byte{3}};
    REQUIRE(queue.push(set).hasValue());

    hbn::plugin::sandbox::SandboxCommand remove;
    remove.kind = hbn::plugin::sandbox::SandboxCommandKind::RemoveComponent;
    remove.entity = 5;
    remove.typeId = 7;
    REQUIRE(queue.push(remove).hasValue());

    hbn::plugin::sandbox::SandboxCommand destroy;
    destroy.kind = hbn::plugin::sandbox::SandboxCommandKind::DestroyEntity;
    destroy.entity = 5;
    REQUIRE(queue.push(destroy).hasValue());

    CHECK(queue.size() == 5);
    CHECK(queue.bytes() == 3);
    const std::vector<hbn::plugin::sandbox::SandboxCommand> commands = queue.drain();
    REQUIRE(commands.size() == 5);
    CHECK(commands[0].kind == hbn::plugin::sandbox::SandboxCommandKind::CreateEntity);
    CHECK(commands[1].kind == hbn::plugin::sandbox::SandboxCommandKind::AddComponent);
    CHECK(commands[4].kind == hbn::plugin::sandbox::SandboxCommandKind::DestroyEntity);
    CHECK(commands[1].payload == add.payload);
    CHECK(queue.size() == 0);
    CHECK(queue.bytes() == 0);
}

TEST_CASE("sandbox command queue rejects malformed and unauthorized commands") {
    hbn::plugin::sandbox::SandboxCommandQueue queue(
        {}, [](std::uint64_t entity) { return entity == 5; },
        [](std::uint64_t typeId, std::uint32_t bytes) { return typeId == 7 && bytes <= 4; });

    hbn::plugin::sandbox::SandboxCommand unknown;
    unknown.kind = static_cast<hbn::plugin::sandbox::SandboxCommandKind>(99);
    CHECK_FALSE(queue.push(unknown).hasValue());

    hbn::plugin::sandbox::SandboxCommand destroy;
    destroy.kind = hbn::plugin::sandbox::SandboxCommandKind::DestroyEntity;
    CHECK_FALSE(queue.push(destroy).hasValue());

    hbn::plugin::sandbox::SandboxCommand add;
    add.kind = hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
    add.entity = 6;
    add.typeId = 7;
    add.payload = {std::byte{1}};
    CHECK_FALSE(queue.push(add).hasValue());

    add.entity = 5;
    add.typeId = 8;
    CHECK_FALSE(queue.push(add).hasValue());

    add.typeId = 7;
    add.payload.clear();
    CHECK_FALSE(queue.push(add).hasValue());

    hbn::plugin::sandbox::SandboxCommand remove;
    remove.kind = hbn::plugin::sandbox::SandboxCommandKind::RemoveComponent;
    remove.entity = 5;
    remove.typeId = 7;
    remove.payload = {std::byte{1}};
    CHECK_FALSE(queue.push(remove).hasValue());

    hbn::plugin::sandbox::SandboxCommand create;
    create.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    create.entity = 5;
    CHECK_FALSE(queue.push(create).hasValue());

    hbn::plugin::sandbox::SandboxCommand oversized;
    oversized.kind = hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
    oversized.entity = 5;
    oversized.typeId = 7;
    oversized.payload.assign(5, std::byte{1});
    CHECK_FALSE(queue.push(oversized).hasValue());
    CHECK(queue.size() == 0);
}

TEST_CASE("sandbox command queue enforces command and byte quotas") {
    hbn::plugin::sandbox::SandboxCommandLimits limits;
    limits.maxCommands = 1;
    limits.maxTotalBytes = 4;
    limits.maxCommandBytes = 4;
    hbn::plugin::sandbox::SandboxCommandQueue queue(
        limits, [](std::uint64_t) { return true; },
        [](std::uint64_t, std::uint32_t) { return true; });

    hbn::plugin::sandbox::SandboxCommand add;
    add.kind = hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
    add.entity = 1;
    add.typeId = 2;
    add.payload = {std::byte{1}, std::byte{2}};
    REQUIRE(queue.push(add).hasValue());
    CHECK_FALSE(queue.push(add).hasValue());
    queue.drain();

    add.payload.assign(5, std::byte{1});
    CHECK_FALSE(queue.push(add).hasValue());

    add.payload.assign(4, std::byte{1});
    REQUIRE(queue.push(add).hasValue());
    add.payload = {std::byte{1}};
    CHECK_FALSE(queue.push(add).hasValue());
    CHECK(queue.bytes() == 4);
}

TEST_CASE("sandbox world applier creates entities and applies component commands") {
    struct Value {
        int number = 0;
    };
    hbn::World world;
    hbn::plugin::sandbox::SandboxWorldApplier applier(world);

    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = 0x7001;
    binding.size = sizeof(Value);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        Value value{};
        std::memcpy(&value, bytes.data(), sizeof(value));
        registry.emplace_or_replace<Value>(entity, value);
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<Value>(entity);
    };
    REQUIRE(applier.addComponentBinding(std::move(binding)));

    hbn::plugin::sandbox::SandboxCommand create;
    create.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(applier.enqueue(create).hasValue());
    const hbn::plugin::sandbox::SandboxApplyResult created = applier.applyPending();
    REQUIRE(created.created.size() == 1);
    const std::uint64_t handle = created.created[0].handle;
    const hbn::PersistentId id = created.created[0].id;
    world.endFrame();
    CHECK_FALSE(isNull(world.lookup(id)));

    auto componentCommand = [handle](hbn::plugin::sandbox::SandboxCommandKind kind, int number) {
        hbn::plugin::sandbox::SandboxCommand command;
        command.kind = kind;
        command.entity = handle;
        command.typeId = 0x7001;
        command.payload.resize(sizeof(number));
        std::memcpy(command.payload.data(), &number, sizeof(number));
        return command;
    };

    REQUIRE(
        applier
            .enqueue(componentCommand(hbn::plugin::sandbox::SandboxCommandKind::AddComponent, 42))
            .hasValue());
    applier.applyPending();
    world.endFrame();
    auto* value = world.registry().try_get<Value>(world.lookup(id));
    REQUIRE(value != nullptr);
    CHECK(value->number == 42);

    REQUIRE(
        applier.enqueue(componentCommand(hbn::plugin::sandbox::SandboxCommandKind::SetComponent, 7))
            .hasValue());
    applier.applyPending();
    world.endFrame();
    value = world.registry().try_get<Value>(world.lookup(id));
    REQUIRE(value != nullptr);
    CHECK(value->number == 7);

    hbn::plugin::sandbox::SandboxCommand remove;
    remove.kind = hbn::plugin::sandbox::SandboxCommandKind::RemoveComponent;
    remove.entity = handle;
    remove.typeId = 0x7001;
    REQUIRE(applier.enqueue(remove).hasValue());
    applier.applyPending();
    world.endFrame();
    CHECK(world.registry().try_get<Value>(world.lookup(id)) == nullptr);
}

TEST_CASE("sandbox world applier rejects unauthorized and stale commands") {
    struct Value {
        int number = 0;
    };
    hbn::World world;
    hbn::plugin::sandbox::SandboxWorldApplier applier(world);

    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = 0x7001;
    binding.size = sizeof(Value);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        Value value{};
        std::memcpy(&value, bytes.data(), sizeof(value));
        registry.emplace_or_replace<Value>(entity, value);
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<Value>(entity);
    };
    REQUIRE(applier.addComponentBinding(std::move(binding)));

    hbn::plugin::sandbox::SandboxCommand add;
    add.kind = hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
    add.entity = 77;
    add.typeId = 0x7001;
    add.payload = {std::byte{1}};
    CHECK_FALSE(applier.enqueue(add).hasValue());

    hbn::plugin::sandbox::SandboxCommand create;
    create.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(applier.enqueue(create).hasValue());
    const auto created = applier.applyPending();
    REQUIRE(created.created.size() == 1);
    const std::uint64_t handle = created.created[0].handle;

    add.entity = handle;
    add.typeId = 0x7002;
    add.payload.resize(sizeof(Value));
    CHECK_FALSE(applier.enqueue(add).hasValue());
    add.typeId = 0x7001;
    add.payload.resize(sizeof(Value) + 1);
    CHECK_FALSE(applier.enqueue(add).hasValue());

    hbn::plugin::sandbox::SandboxCommand destroy;
    destroy.kind = hbn::plugin::sandbox::SandboxCommandKind::DestroyEntity;
    destroy.entity = handle;
    REQUIRE(applier.enqueue(destroy).hasValue());
    applier.applyPending();
    CHECK_FALSE(applier.owns(handle));
    add.payload.resize(sizeof(Value));
    CHECK_FALSE(applier.enqueue(add).hasValue());
}

TEST_CASE("sandbox world applier batches creates and destroys through the command buffer") {
    hbn::World world;
    hbn::plugin::sandbox::SandboxWorldApplier applier(world);

    hbn::plugin::sandbox::SandboxCommand create;
    create.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(applier.enqueue(create).hasValue());
    REQUIRE(applier.enqueue(create).hasValue());
    const auto created = applier.applyPending();
    REQUIRE(created.created.size() == 2);
    CHECK(created.created[0].handle != created.created[1].handle);
    world.endFrame();
    CHECK_FALSE(isNull(world.lookup(created.created[0].id)));
    CHECK_FALSE(isNull(world.lookup(created.created[1].id)));

    hbn::plugin::sandbox::SandboxCommand destroy;
    destroy.kind = hbn::plugin::sandbox::SandboxCommandKind::DestroyEntity;
    destroy.entity = created.created[0].handle;
    REQUIRE(applier.enqueue(destroy).hasValue());
    applier.applyPending();
    world.endFrame();
    CHECK(isNull(world.lookup(created.created[0].id)));
    CHECK_FALSE(isNull(world.lookup(created.created[1].id)));
}

TEST_CASE("sandbox world applier captures and applies component snapshots") {
    struct Value {
        int number = 0;
    };
    hbn::World world;
    hbn::plugin::sandbox::SandboxWorldApplier applier(world);

    hbn::plugin::sandbox::SandboxComponentBinding binding;
    binding.typeId = 0x7001;
    binding.size = sizeof(Value);
    binding.write = [](entt::registry& registry, entt::entity entity,
                       std::span<const std::byte> bytes) {
        Value value{};
        std::memcpy(&value, bytes.data(), sizeof(value));
        registry.emplace_or_replace<Value>(entity, value);
    };
    binding.remove = [](entt::registry& registry, entt::entity entity) {
        registry.remove<Value>(entity);
    };
    binding.read = [](const entt::registry& registry, entt::entity entity,
                      std::span<std::byte> bytes) {
        const Value* value = registry.try_get<Value>(entity);
        if (value == nullptr || bytes.size() < sizeof(*value)) {
            return false;
        }
        std::memcpy(bytes.data(), value, sizeof(*value));
        return true;
    };
    REQUIRE(applier.addComponentBinding(std::move(binding)));

    hbn::plugin::sandbox::SandboxCommand create;
    create.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    REQUIRE(applier.enqueue(create).hasValue());
    const auto created = applier.applyPending();
    REQUIRE(created.created.size() == 1);
    const std::uint64_t handle = created.created[0].handle;
    world.endFrame();

    hbn::plugin::sandbox::SandboxCommand add;
    add.kind = hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
    add.entity = handle;
    add.typeId = 0x7001;
    add.payload.resize(sizeof(Value));
    const Value initial{5};
    std::memcpy(add.payload.data(), &initial, sizeof(initial));
    REQUIRE(applier.enqueue(add).hasValue());
    applier.applyPending();
    world.endFrame();

    const auto capture = applier.captureSnapshot();
    REQUIRE(capture.size() == 1);
    CHECK(capture[0].entity == handle);
    CHECK(capture[0].typeId == 0x7001);
    const auto encoded = hbn::plugin::sandbox::encodeSandboxComponentSnapshot(capture);
    REQUIRE(encoded.hasValue());
    const auto decoded = hbn::plugin::sandbox::decodeSandboxComponentSnapshot(encoded.value());
    REQUIRE(decoded.hasValue());
    REQUIRE(decoded.value().size() == 1);

    std::vector<hbn::plugin::sandbox::SandboxComponentState> changed = decoded.value();
    const Value updated{9};
    std::memcpy(changed[0].data.data(), &updated, sizeof(updated));

    const Value* value = nullptr;
    auto mixed = changed;
    auto unauthorized = changed[0];
    unauthorized.entity = 99;
    mixed.push_back(unauthorized);
    CHECK_FALSE(applier.applySnapshot(mixed).hasValue());
    world.endFrame();
    value = world.registry().try_get<Value>(world.lookup(created.created[0].id));
    REQUIRE(value != nullptr);
    CHECK(value->number == 5);

    REQUIRE(applier.applySnapshot(changed).hasValue());
    world.endFrame();
    value = world.registry().try_get<Value>(world.lookup(created.created[0].id));
    REQUIRE(value != nullptr);
    CHECK(value->number == 9);
}

TEST_CASE("sandbox component snapshot rejects malformed entries") {
    using hbn::plugin::sandbox::SandboxComponentState;
    std::vector<SandboxComponentState> states{
        {1, 0x7001, {std::byte{1}, std::byte{2}}},
        {2, 0x7002, {std::byte{3}}},
    };
    const auto encoded = hbn::plugin::sandbox::encodeSandboxComponentSnapshot(states);
    REQUIRE(encoded.hasValue());
    const auto decoded = hbn::plugin::sandbox::decodeSandboxComponentSnapshot(encoded.value());
    REQUIRE(decoded.hasValue());
    REQUIRE(decoded.value().size() == 2);
    CHECK(decoded.value()[0].entity == 1);
    CHECK(decoded.value()[1].typeId == 0x7002);

    auto duplicate = states;
    duplicate.push_back(duplicate.front());
    const auto duplicateEncoded = hbn::plugin::sandbox::encodeSandboxComponentSnapshot(duplicate);
    REQUIRE(duplicateEncoded.hasValue());
    CHECK_FALSE(
        hbn::plugin::sandbox::decodeSandboxComponentSnapshot(duplicateEncoded.value()).hasValue());

    auto corrupted = encoded.value();
    corrupted[0] = std::byte{0};
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxComponentSnapshot(corrupted).hasValue());
    CHECK_FALSE(hbn::plugin::sandbox::decodeSandboxComponentSnapshot(
                    std::span<const std::byte>(encoded.value()).first(encoded.value().size() - 1))
                    .hasValue());
}

TEST_CASE("sandbox plugin path rejects unsafe paths") {
#if defined(_WIN32)
    using hbn::plugin::sandbox::canonicalizeSandboxPluginPath;
    CHECK_FALSE(canonicalizeSandboxPluginPath("").hasValue());
    CHECK_FALSE(canonicalizeSandboxPluginPath("hello.dll").hasValue());
    CHECK_FALSE(canonicalizeSandboxPluginPath("\\\\server\\share\\hello.dll").hasValue());
    const auto missing = std::filesystem::temp_directory_path() / "hbn_missing_plugin_path.dll";
    CHECK_FALSE(canonicalizeSandboxPluginPath(missing.string()).hasValue());
    const auto traversal =
        std::filesystem::temp_directory_path() / "hbn" / ".." / "hbn_missing_plugin_path.dll";
    CHECK_FALSE(canonicalizeSandboxPluginPath(traversal.string()).hasValue());

    const auto valid = canonicalizeSandboxPluginPath(HBN_HELLO_PLUGIN);
    REQUIRE(valid.hasValue());
    CHECK(std::filesystem::is_regular_file(valid.value()));

    const std::wstring unicodeName =
        L"hbn_plugin_" + std::to_wstring(GetCurrentProcessId()) + L"_路径.dll";
    const std::filesystem::path unicodePath = std::filesystem::temp_directory_path() / unicodeName;
    {
        std::ofstream file(unicodePath, std::ios::binary);
        REQUIRE(file.good());
        file.put('x');
    }
    const std::u8string unicodeUtf8 = unicodePath.u8string();
    const std::string unicodeInput(reinterpret_cast<const char*>(unicodeUtf8.data()),
                                   unicodeUtf8.size());
    const auto unicodeValid = canonicalizeSandboxPluginPath(unicodeInput);
    REQUIRE(unicodeValid.hasValue());
    const std::u8string encoded = std::filesystem::canonical(unicodePath).u8string();
    CHECK(unicodeValid.value() ==
          std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size()));
    std::filesystem::remove(unicodePath);
#endif
}

TEST_CASE("plugin library cache loads a UTF-8 DLL path") {
#if defined(_WIN32)
    const std::wstring fileName =
        L"hbn_cache_" + std::to_wstring(GetCurrentProcessId()) + L"_路径.dll";
    const std::filesystem::path file = std::filesystem::temp_directory_path() / fileName;
    std::error_code error;
    std::filesystem::copy_file(HBN_HELLO_PLUGIN, file,
                               std::filesystem::copy_options::overwrite_existing, error);
    REQUIRE_FALSE(error);

    const std::u8string encoded = file.u8string();
    const std::string path(reinterpret_cast<const char*>(encoded.data()), encoded.size());
    auto library = hbn::plugin::PluginLibraryCache::instance().acquire(path);
    REQUIRE(library.hasValue());
    CHECK(hbn::plugin::PluginLibraryCache::instance().purge(path));
    library.value().reset();
    std::filesystem::remove(file, error);
    CHECK_FALSE(error);
#endif
}

TEST_CASE("sandbox host process accepts exactly one plugin path") {
    using hbn::plugin::sandbox::parseSandboxHostProcessArgs;
    const std::vector<std::string_view> valid{"--plugin", "C:\\plugins\\hello.dll"};
    const auto parsed = parseSandboxHostProcessArgs(valid);
    REQUIRE(parsed.hasValue());
    CHECK(parsed.value().pluginPath == "C:\\plugins\\hello.dll");
    CHECK(parsed.value().allowedPluginRoots.empty());

    const std::vector<std::string_view> rooted{"--plugin-root", "C:\\plugins",
                                               "--plugin",      "C:\\plugins\\hello.dll",
                                               "--plugin-root", "D:\\shared"};
    const auto rootedParsed = parseSandboxHostProcessArgs(rooted);
    REQUIRE(rootedParsed.hasValue());
    REQUIRE(rootedParsed.value().allowedPluginRoots.size() == 2);
    CHECK(rootedParsed.value().allowedPluginRoots[0] == "C:\\plugins");
    CHECK(rootedParsed.value().allowedPluginRoots[1] == "D:\\shared");

    CHECK_FALSE(parseSandboxHostProcessArgs({}).hasValue());
    const std::vector<std::string_view> missing{"--plugin"};
    CHECK_FALSE(parseSandboxHostProcessArgs(missing).hasValue());
    const std::vector<std::string_view> missingRoot{"--plugin", "a.dll", "--plugin-root"};
    CHECK_FALSE(parseSandboxHostProcessArgs(missingRoot).hasValue());
    const std::vector<std::string_view> emptyRoot{"--plugin", "a.dll", "--plugin-root", ""};
    CHECK_FALSE(parseSandboxHostProcessArgs(emptyRoot).hasValue());
    const std::vector<std::string_view> duplicate{"--plugin", "a.dll", "--plugin", "b.dll"};
    CHECK_FALSE(parseSandboxHostProcessArgs(duplicate).hasValue());
    const std::vector<std::string_view> unknown{"--unknown"};
    CHECK_FALSE(parseSandboxHostProcessArgs(unknown).hasValue());
}

TEST_CASE("sandbox host process rejects a plugin outside allowed roots") {
#if defined(_WIN32)
    std::error_code error;
    const std::filesystem::path root = std::filesystem::temp_directory_path(error) /
                                       ("hbn_plugin_root_" + std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(root, error);
    REQUIRE_FALSE(error);

    hbn::plugin::sandbox::SandboxHostProcessOptions options;
    options.pluginPath = std::filesystem::absolute(HBN_HELLO_PLUGIN).string();
    options.allowedPluginRoots = {root.string()};
    CHECK(hbn::plugin::sandbox::runSandboxHostProcess(options) == 17);

    std::filesystem::remove_all(root, error);
#endif
}

TEST_CASE("sandbox snapshot round trips through shared memory") {
    static std::atomic<unsigned> sequence{0};
    const std::string name =
        "Local\\hbn_snapshot_test_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());

    const auto owner = hbn::platform::createSharedMemory();
    const auto readerMemory = hbn::platform::createSharedMemory();
    REQUIRE(owner != nullptr);
    REQUIRE(readerMemory != nullptr);

    constexpr std::size_t kSlotBytes = 4096;
    hbn::platform::SharedMemoryDesc desc;
    desc.name = name;
    desc.bytes = sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader) + 2 * kSlotBytes;
    REQUIRE(owner->create(desc).hasValue());
    REQUIRE(readerMemory->open(name, desc.bytes).hasValue());

    hbn::plugin::sandbox::SandboxSnapshotWriter writer(*owner, kSlotBytes);
    hbn::plugin::sandbox::SandboxSnapshotReader reader(*readerMemory, kSlotBytes);
    REQUIRE(writer.initialize().hasValue());
    REQUIRE(reader.validate().hasValue());

    const std::vector<std::byte> payload{std::byte{1}, std::byte{2}, std::byte{3}};
    REQUIRE(writer.write(payload).hasValue());
    const auto read = reader.read();
    REQUIRE(read.hasValue());
    CHECK(read.value() == payload);

    const std::vector<std::byte> oversized(kSlotBytes + 1, std::byte{4});
    CHECK_FALSE(writer.write(oversized).hasValue());

    auto* header =
        reinterpret_cast<hbn::plugin::sandbox::SandboxSnapshotHeader*>(owner->bytes().data());
    header->checksum.store(0);
    CHECK_FALSE(reader.read().hasValue());
}

TEST_CASE("sandbox snapshot rejects undersized shared memory") {
    static std::atomic<unsigned> sequence{0};
    const std::string name =
        "Local\\hbn_snapshot_small_" + std::to_string(sequence.fetch_add(1)) + "_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto owner = hbn::platform::createSharedMemory();
    REQUIRE(owner != nullptr);

    hbn::platform::SharedMemoryDesc desc;
    desc.name = name;
    desc.bytes = 32;
    REQUIRE(owner->create(desc).hasValue());

    hbn::plugin::sandbox::SandboxSnapshotWriter writer(*owner, 4096);
    hbn::plugin::sandbox::SandboxSnapshotReader reader(*owner, 4096);
    CHECK_FALSE(writer.initialize().hasValue());
    CHECK_FALSE(reader.validate().hasValue());
}

TEST_CASE("sandbox asset bridge enforces roots, quotas, and release ownership") {
    static std::atomic<unsigned> sequence{0};
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(error) /
        ("hbn_asset_bridge_" + std::to_string(sequence.fetch_add(1)));
    REQUIRE_FALSE(error);
    std::filesystem::create_directories(root, error);
    REQUIRE_FALSE(error);
    const std::filesystem::path allowed = root / "allowed.bin";
    {
        std::ofstream file(allowed, std::ios::binary);
        file << "asset";
    }
    REQUIRE(std::filesystem::is_regular_file(allowed, error));
    const std::filesystem::path outside = root.parent_path() / "outside_asset_bin";
    {
        std::ofstream file(outside, std::ios::binary);
        file << "outside";
    }

    std::uint64_t nextHandle = 1;
    unsigned released = 0;
    hbn::plugin::sandbox::SandboxAssetBridgeConfig config;
    config.allowedRoots = {root.string()};
    config.backend.load = [&](std::string_view) {
        const std::filesystem::path path = nextHandle == 1 ? allowed : outside;
        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
            hbn::plugin::sandbox::SandboxAssetRecord{nextHandle++, path.string()});
    };
    config.backend.release = [&](std::uint64_t) { ++released; };
    config.backend.validateType = [](std::string_view name, std::string_view) {
        return name == "SandboxAsset";
    };
    hbn::plugin::sandbox::SandboxAssetBridge bridge(config);
    REQUIRE(bridge.initialize().hasValue());

    auto command = [](hbn::plugin::sandbox::SandboxCommandKind kind, std::string_view payload) {
        hbn::plugin::sandbox::SandboxCommand value;
        value.kind = kind;
        value.payload.resize(payload.size());
        std::memcpy(value.payload.data(), payload.data(), payload.size());
        return hbn::plugin::sandbox::SandboxReceivedCommand{std::move(value), 1};
    };

    const auto loaded = bridge.handle(
        command(hbn::plugin::sandbox::SandboxCommandKind::LoadAsset, allowed.filename().string()));
    REQUIRE(loaded.hasValue());
    CHECK(loaded.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Ok);
    CHECK(loaded.value().entity == 1);
    CHECK(bridge.assetCount() == 1);

    auto release = command(hbn::plugin::sandbox::SandboxCommandKind::ReleaseAsset, {});
    release.command.entity = 1;
    const auto releasedResult = bridge.handle(release);
    REQUIRE(releasedResult.hasValue());
    CHECK(releasedResult.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Ok);
    CHECK(released == 1);
    CHECK(bridge.assetCount() == 0);

    const auto outsideResult =
        bridge.handle(command(hbn::plugin::sandbox::SandboxCommandKind::LoadAsset, "outside"));
    REQUIRE(outsideResult.hasValue());
    CHECK(outsideResult.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Rejected);
    CHECK(released == 2);

    const auto unknownRelease = bridge.handle(release);
    REQUIRE(unknownRelease.hasValue());
    CHECK(unknownRelease.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Rejected);

    const auto typePayload =
        hbn::plugin::sandbox::encodeSandboxAssetTypeRequest("SandboxAsset", ".sba");
    REQUIRE(typePayload.hasValue());
    const auto registered = bridge.handle(
        command(hbn::plugin::sandbox::SandboxCommandKind::RegisterAssetType,
                std::string_view(reinterpret_cast<const char*>(typePayload.value().data()),
                                 typePayload.value().size())));
    REQUIRE(registered.hasValue());
    CHECK(registered.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Ok);
    CHECK(registered.value().entity == 1);
    CHECK(bridge.assetTypeCount() == 1);

    const auto duplicateType = bridge.handle(
        command(hbn::plugin::sandbox::SandboxCommandKind::RegisterAssetType,
                std::string_view(reinterpret_cast<const char*>(typePayload.value().data()),
                                 typePayload.value().size())));
    REQUIRE(duplicateType.hasValue());
    CHECK(duplicateType.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Rejected);

    bridge.releaseAll();
    CHECK(bridge.assetCount() == 0);
    std::filesystem::remove_all(root, error);
    std::filesystem::remove(outside, error);
}

TEST_CASE("sandbox asset bridge rejects malformed asset commands") {
    std::error_code error;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path(error) / "hbn_asset_bridge_malformed";
    std::filesystem::create_directories(root, error);
    REQUIRE_FALSE(error);
    const std::filesystem::path allowed = root / "allowed.bin";
    {
        std::ofstream file(allowed, std::ios::binary);
        file << "asset";
    }

    hbn::plugin::sandbox::SandboxAssetBridgeConfig config;
    config.allowedRoots = {root.string()};
    config.backend.load = [&](std::string_view) {
        return hbn::Result<hbn::plugin::sandbox::SandboxAssetRecord>::success(
            hbn::plugin::sandbox::SandboxAssetRecord{1, allowed.string()});
    };
    config.backend.release = [](std::uint64_t) {};
    hbn::plugin::sandbox::SandboxAssetBridge bridge(config);
    REQUIRE(bridge.initialize().hasValue());

    auto badType = hbn::plugin::sandbox::SandboxCommand{};
    badType.kind = hbn::plugin::sandbox::SandboxCommandKind::RegisterAssetType;
    badType.payload = {std::byte{1}};
    const auto badTypeResult =
        bridge.handle(hbn::plugin::sandbox::SandboxReceivedCommand{badType, 1});
    REQUIRE(badTypeResult.hasValue());
    CHECK(badTypeResult.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Rejected);

    auto nullLocation = hbn::plugin::sandbox::SandboxCommand{};
    nullLocation.kind = hbn::plugin::sandbox::SandboxCommandKind::LoadAsset;
    nullLocation.payload = {std::byte{'a'}, std::byte{0}, std::byte{'b'}};
    const auto nullResult =
        bridge.handle(hbn::plugin::sandbox::SandboxReceivedCommand{nullLocation, 2});
    REQUIRE(nullResult.hasValue());
    CHECK(nullResult.value().status == hbn::plugin::sandbox::SandboxCommandStatus::Rejected);

    std::filesystem::remove_all(root, error);
}
