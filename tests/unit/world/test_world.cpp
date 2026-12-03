#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <cstdint>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/core/frame_profiler.hpp>
#include <hbn/world/command_buffer.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/events.hpp>
#include <hbn/world/persistent_id_index.hpp>
#include <hbn/world/world.hpp>

namespace {

struct Position {
    int x = 0;
    int y = 0;
};

struct Velocity {
    int x = 0;
};

struct Counter {
    int value = 0;
};

struct EventRecorder {
    int created = 0;
    int destroyed = 0;
    hbn::PersistentId lastCreated;
    hbn::PersistentId lastDestroyed;

    void onCreated(hbn::EntityCreated& event) {
        ++created;
        lastCreated = event.id;
    }

    void onDestroyed(hbn::EntityDestroyed& event) {
        ++destroyed;
        lastDestroyed = event.id;
    }
};

bool isNull(entt::entity entity) { return entity == entt::null; }

bool sameEntity(entt::entity lhs, entt::entity rhs) { return lhs == rhs; }

bool sameId(hbn::PersistentId lhs, hbn::PersistentId rhs) { return lhs == rhs; }

class ActiveProfilerGuard {
  public:
    explicit ActiveProfilerGuard(hbn::profile::FrameProfiler& profiler)
        : previous_(hbn::profile::activeFrameProfiler()) {
        hbn::profile::setActiveFrameProfiler(&profiler);
    }

    ~ActiveProfilerGuard() { hbn::profile::setActiveFrameProfiler(previous_); }

    ActiveProfilerGuard(const ActiveProfilerGuard&) = delete;
    ActiveProfilerGuard& operator=(const ActiveProfilerGuard&) = delete;

  private:
    hbn::profile::FrameProfiler* previous_;
};

const hbn::profile::ProfileScopeSample*
findScope(const hbn::profile::FrameProfiler::FrameRange& frames, const std::string_view name,
          const hbn::profile::ProfileCategory category) {
    for (const hbn::profile::ProfileFrame& frame : frames) {
        for (std::size_t index = 0; index < frame.scopeCount; ++index) {
            const hbn::profile::ProfileScopeSample& scope = frame.scopes[index];
            if (std::string_view(scope.name) == name && scope.category == category) {
                return &scope;
            }
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("command buffer preserves enqueue order and flushes once") {
    hbn::World world;
    std::vector<int> order;

    const hbn::PersistentId first = world.commands().create(
        hbn::PersistentId::invalid(), [&](entt::entity) { order.push_back(1); });
    const hbn::PersistentId second = world.commands().create(
        hbn::PersistentId::invalid(), [&](entt::entity) { order.push_back(2); });

    CHECK(world.commands().pending() == 2);
    CHECK(world.commands().flushCount() == 0);
    CHECK(isNull(world.lookup(first)));

    world.endFrame();

    REQUIRE(order.size() == 2);
    CHECK(order[0] == 1);
    CHECK(order[1] == 2);
    CHECK(world.commands().pending() == 0);
    CHECK(world.commands().flushCount() == 1);
    CHECK_FALSE(isNull(world.lookup(first)));
    CHECK_FALSE(isNull(world.lookup(second)));

    const entt::entity entity = world.lookup(first);
    world.commands().addComponent<Counter>(entity, Counter{42});
    world.commands().withComponent(entity, [&](entt::entity current) {
        order.push_back(3);
        CHECK(world.registry().get<Counter>(current).value == 42);
    });
    world.commands().create(hbn::PersistentId::invalid(),
                            [&](entt::entity) { order.push_back(4); });
    world.endFrame();

    REQUIRE(order.size() == 4);
    CHECK(order[2] == 3);
    CHECK(order[3] == 4);

    world.commands().removeComponent<Counter>(entity);
    world.endFrame();
    CHECK_FALSE(world.registry().all_of<Counter>(entity));
}

TEST_CASE("command buffer creates entities with caller-provided ids") {
    hbn::World world;
    const hbn::PersistentId parentId(9000);
    const hbn::PersistentId childId(9001);

    CHECK(world.commands().createWithId(hbn::PersistentId::invalid()) ==
          hbn::PersistentId::invalid());
    CHECK(world.commands().pending() == 0);

    CHECK(world.commands().createWithId(parentId) == parentId);
    bool initialized = false;
    CHECK(world.commands().createWithId(childId, parentId, [&](entt::entity entity) {
        initialized = true;
        world.registry().emplace<Counter>(entity, Counter{5});
    }) == childId);
    world.endFrame();

    const entt::entity parent = world.lookup(parentId);
    const entt::entity child = world.lookup(childId);
    REQUIRE_FALSE(isNull(parent));
    REQUIRE_FALSE(isNull(child));
    CHECK(initialized);
    CHECK(world.persistentId(child) == childId);
    CHECK(world.registry().get<hbn::Parent>(child).value == parent);
    CHECK(world.registry().get<Counter>(child).value == 5);

    world.commands().createWithId(childId);
    world.endFrame();
    CHECK(world.registry().view<hbn::PersistentId>().size() == 2);
}

TEST_CASE("command buffer creates parent links and destroys entities") {
    hbn::World world;

    const hbn::PersistentId parentId = world.commands().create();
    world.endFrame();

    const entt::entity parent = world.lookup(parentId);
    REQUIRE_FALSE(isNull(parent));

    const hbn::PersistentId childId = world.commands().create(parentId);
    world.endFrame();

    const entt::entity child = world.lookup(childId);
    REQUIRE_FALSE(isNull(child));
    REQUIRE(world.registry().all_of<hbn::Parent>(child));
    CHECK(world.registry().get<hbn::Parent>(child).value == parent);

    world.commands().destroy(childId);
    world.endFrame();

    CHECK(isNull(world.lookup(childId)));
    CHECK_FALSE(world.registry().valid(child));
    CHECK(sameEntity(world.lookup(parentId), parent));
}

TEST_CASE("world maintains persistent id lookup") {
    hbn::World world;

    const hbn::PersistentId first = world.allocateId();
    const hbn::PersistentId second = world.allocateId();
    CHECK(first.valid());
    CHECK(second.valid());
    CHECK_FALSE(sameId(first, second));

    const hbn::PersistentId entityId = world.commands().create();
    CHECK(isNull(world.lookup(entityId)));
    world.endFrame();

    const entt::entity entity = world.lookup(entityId);
    REQUIRE_FALSE(isNull(entity));
    CHECK(world.registry().valid(entity));
    CHECK(sameId(world.persistentId(entity), entityId));
    CHECK(sameId(world.registry().get<hbn::PersistentId>(entity), entityId));

    world.commands().destroy(entityId);
    world.endFrame();
    CHECK(isNull(world.lookup(entityId)));
}

TEST_CASE("persistent id index rejects duplicate bindings") {
    hbn::PersistentIdIndex index;
    const hbn::PersistentId id{7};
    const entt::entity first = static_cast<entt::entity>(3);
    const entt::entity second = static_cast<entt::entity>(4);

    CHECK(index.bind(id, first));
    CHECK(index.bind(id, first));
    CHECK_FALSE(index.bind(id, second));
    CHECK(sameEntity(index.lookup(id), first));
    CHECK(index.size() == 1);
    CHECK_FALSE(index.bind(hbn::PersistentId::invalid(), first));

    CHECK(index.unbind(id));
    CHECK_FALSE(index.unbind(id));
    CHECK(isNull(index.lookup(id)));
}

TEST_CASE("system scheduler runs phases in order and priority order within a phase") {
    hbn::World world;
    std::vector<hbn::FramePhase> visited;

    const auto add = [&](hbn::FramePhase phase, int priority) {
        return world.scheduler().add(
            phase, hbn::framePhaseName(phase), {}, priority,
            [&visited, phase](hbn::World&, float) { visited.push_back(phase); });
    };

    const std::uint64_t begin = add(hbn::FramePhase::BeginFrame, 0);
    const std::uint64_t updateLate = add(hbn::FramePhase::Update, 10);
    const std::uint64_t updateEarly = add(hbn::FramePhase::Update, -10);
    const std::uint64_t render = add(hbn::FramePhase::Render, 0);
    const std::uint64_t end = add(hbn::FramePhase::EndFrame, 0);

    CHECK(world.scheduler().contains(begin));
    CHECK(world.scheduler().size() == 5);
    CHECK(world.scheduler().size(hbn::FramePhase::Update) == 2);

    world.runFrame(0.016f);

    REQUIRE(visited.size() == 5);
    CHECK(visited[0] == hbn::FramePhase::BeginFrame);
    CHECK(visited[1] == hbn::FramePhase::Update);
    CHECK(visited[2] == hbn::FramePhase::Update);
    CHECK(visited[3] == hbn::FramePhase::Render);
    CHECK(visited[4] == hbn::FramePhase::EndFrame);

    const auto update = world.scheduler().systems(hbn::FramePhase::Update);
    REQUIRE(update.size() == 2);
    CHECK(update[0].id == updateEarly);
    CHECK(update[1].id == updateLate);

    CHECK(world.scheduler().remove(updateEarly));
    CHECK_FALSE(world.scheduler().remove(updateEarly));
    CHECK(world.scheduler().size(hbn::FramePhase::Update) == 1);

    CHECK(world.scheduler().remove(render));
    CHECK(world.scheduler().remove(end));
    CHECK(world.scheduler().contains(begin));
}

TEST_CASE("world records phase and named system profiler scopes") {
    using namespace hbn::profile;

    hbn::World world;
    world.scheduler().add(hbn::FramePhase::BeginFrame, "begin.system", {}, 0,
                          [](hbn::World&, float) {});
    world.scheduler().add(hbn::FramePhase::Update, "update.system", {}, 0,
                          [](hbn::World&, float) {});
    world.scheduler().add(hbn::FramePhase::EndFrame, "end.system", {}, 0,
                          [](hbn::World&, float) {});

    FrameProfiler profiler;
    ActiveProfilerGuard active(profiler);
    profiler.beginFrame(42);
    world.runFrame(0.016f);
    profiler.endFrame();

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    const ProfileFrame& frame = frames[0];
    CHECK(frame.frameIndex == 42);
    REQUIRE(frame.scopeCount >= 12);

    const ProfileScopeSample* beginPhase = findScope(frames, "BeginFrame", ProfileCategory::World);
    const ProfileScopeSample* updatePhase = findScope(frames, "Update", ProfileCategory::World);
    const ProfileScopeSample* endPhase = findScope(frames, "EndFrame", ProfileCategory::World);
    const ProfileScopeSample* updateSystem =
        findScope(frames, "update.system", ProfileCategory::World);
    const ProfileScopeSample* endSystem = findScope(frames, "end.system", ProfileCategory::World);
    REQUIRE(beginPhase != nullptr);
    REQUIRE(updatePhase != nullptr);
    REQUIRE(endPhase != nullptr);
    REQUIRE(updateSystem != nullptr);
    REQUIRE(endSystem != nullptr);
    CHECK(beginPhase->depth == 0);
    CHECK(updatePhase->depth == 0);
    CHECK(endPhase->depth == 0);
    CHECK(updateSystem->depth == 1);
    CHECK(endSystem->depth == 1);
    CHECK_FALSE(beginPhase->incomplete);
    CHECK_FALSE(updatePhase->incomplete);
    CHECK_FALSE(endPhase->incomplete);
    CHECK_FALSE(updateSystem->incomplete);
    CHECK_FALSE(endSystem->incomplete);

    for (std::size_t index = 0; index < frame.scopeCount; ++index) {
        CHECK_FALSE(frame.scopes[index].incomplete);
    }
}

TEST_CASE("system access reports read-write and write-write conflicts") {
    hbn::World world;

    hbn::SystemAccess first;
    first.write<Position>();
    first.read<Velocity>();

    hbn::SystemAccess second;
    second.write<Position>();

    const auto firstId = world.scheduler().add(hbn::FramePhase::Update, "first", first, 0,
                                               [](hbn::World&, float) {});
    const auto secondId = world.scheduler().add(hbn::FramePhase::Update, "second", second, 0,
                                                [](hbn::World&, float) {});

    const auto conflicts = world.scheduler().conflicts(hbn::FramePhase::Update);
    REQUIRE(conflicts.size() == 1);
    CHECK(conflicts[0].first == firstId);
    CHECK(conflicts[0].second == secondId);
    CHECK(conflicts[0].component == entt::type_hash<Position>::value());
    CHECK(conflicts[0].kind == hbn::AccessConflictKind::WriteWrite);

    world.scheduler().remove(secondId);
    CHECK(world.scheduler().conflicts(hbn::FramePhase::Update).empty());

    world.scheduler().clear();
    hbn::SystemAccess writer;
    writer.write<Position>();
    hbn::SystemAccess reader;
    reader.read<Position>();
    const auto writerId = world.scheduler().add(hbn::FramePhase::Update, "writer", writer, 0,
                                                [](hbn::World&, float) {});
    const auto readerId = world.scheduler().add(hbn::FramePhase::Update, "reader", reader, 0,
                                                [](hbn::World&, float) {});
    const auto readWriteConflicts = world.scheduler().conflicts(hbn::FramePhase::Update);
    REQUIRE(readWriteConflicts.size() == 1);
    CHECK(readWriteConflicts[0].first == writerId);
    CHECK(readWriteConflicts[0].second == readerId);
    CHECK(readWriteConflicts[0].kind == hbn::AccessConflictKind::ReadWrite);

    world.scheduler().clear();
    hbn::SystemAccess readOnly;
    readOnly.read<Position>();
    world.scheduler().add(hbn::FramePhase::Update, "reader-a", readOnly, 0,
                          [](hbn::World&, float) {});
    world.scheduler().add(hbn::FramePhase::Update, "reader-b", readOnly, 0,
                          [](hbn::World&, float) {});
    CHECK(world.scheduler().conflicts(hbn::FramePhase::Update).empty());
}

TEST_CASE("world dispatches entity lifecycle events at end frame") {
    hbn::World world;
    EventRecorder recorder;

    world.events().sink<hbn::EntityCreated>().connect<&EventRecorder::onCreated>(recorder);
    world.events().sink<hbn::EntityDestroyed>().connect<&EventRecorder::onDestroyed>(recorder);

    const hbn::PersistentId id = world.commands().create();
    CHECK(recorder.created == 0);

    world.endFrame();
    CHECK(recorder.created == 1);
    CHECK(sameId(recorder.lastCreated, id));

    const entt::entity entity = world.lookup(id);
    world.commands().destroy(entity);
    world.endFrame();

    CHECK(recorder.destroyed == 1);
    CHECK(sameId(recorder.lastDestroyed, id));
}

TEST_CASE("command buffer can flush into a plain registry") {
    entt::registry registry;
    hbn::CommandBuffer commands;

    const hbn::PersistentId id = commands.create();
    commands.flush(registry);

    CHECK(registry.ctx().contains<hbn::PersistentIdIndex>());
    CHECK_FALSE(isNull(registry.ctx().get<hbn::PersistentIdIndex>().lookup(id)));
    CHECK(commands.pending() == 0);
}

TEST_CASE("command buffer can reserve persistent id ranges") {
    hbn::World world;
    world.commands().reserveIdsThrough(50);
    CHECK(world.allocateId() == hbn::PersistentId(51));
}