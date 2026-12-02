#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <hbn/ai/ai.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <string>
#include <vector>

namespace {

struct Fixture {
    hbn::World world;
    hbn::PersistentId entity{};
    hbn::ai::BehaviorTreeService service;
    std::string error;

    Fixture() {
        entity = world.commands().create();
        world.endFrame();
        const entt::entity native = world.lookup(entity);
        world.registry().emplace<hbn::LocalTransform>(native, hbn::LocalTransform{});
        hbn::BehaviorTreeAgent component;
        component.tickInterval = 0.0f;
        component.enabled = true;
        world.registry().emplace<hbn::BehaviorTreeAgent>(native, component);
        REQUIRE_MESSAGE(service.initialize(world, nullptr, &error), error);
    }

    bool load(const std::string_view text) {
        return service.loadTreeFromText(entity, text, &error);
    }
};

} // namespace

TEST_CASE("behavior tree loads XML and evaluates blackboard nodes") {
    Fixture fixture;
    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="Test">
    <Sequence>
      <SetBlackboardValue key="message" value="ok"/>
      <BlackboardCondition key="message" expected="ok"/>
    </Sequence>
  </BehaviorTree>
</root>)";
    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);
    fixture.service.update(fixture.world, 1.0f / 60.0f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Success);
    hbn::BlackboardValue value;
    REQUIRE(fixture.service.getBlackboard(fixture.entity, "message", value));
    CHECK(value.type == hbn::BlackboardValueType::String);
    CHECK(value.stringValue == "ok");
}

TEST_CASE("behavior tree wait node advances with fixed delta") {
    Fixture fixture;
    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="WaitTree">
    <Wait seconds="0.1"/>
  </BehaviorTree>
</root>)";
    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);
    fixture.service.update(fixture.world, 0.05f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Running);
    fixture.service.update(fixture.world, 0.05f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Success);
}

#if defined(HBN_AI_TEST_HAS_PARCEL_JSON)
TEST_CASE("behavior tree loads JSON and converts to XML") {
    Fixture fixture;
    const std::string json = R"({
  "format": 4,
  "tree": {
    "id": "JsonTree",
    "type": "Sequence",
    "children": [
      { "type": "SetBlackboardValue", "key": "json", "value": "ok" },
      { "type": "BlackboardCondition", "key": "json", "expected": "ok" }
    ]
  }
})";
    REQUIRE_MESSAGE(fixture.load(json), fixture.error);
    fixture.service.update(fixture.world, 1.0f / 60.0f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Success);
}
#endif

TEST_CASE("behavior tree emits nav requests and commands") {
    Fixture fixture;
    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="NavTree">
    <Sequence>
      <NavMoveTo target="target" speed="2.5"/>
      <PlayAnimation value="Run"/>
      <Signal value="alert"/>
    </Sequence>
  </BehaviorTree>
</root>)";
    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);

    hbn::BlackboardValue target;
    target.name = "target";
    target.type = hbn::BlackboardValueType::Vec3;
    target.vec3Value = {3.0f, 0.0f, 4.0f};
    REQUIRE(fixture.service.setBlackboard(fixture.entity, "target", target));

    fixture.service.update(fixture.world, 1.0f / 60.0f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Success);
    REQUIRE(fixture.service.navRequests().size() == 1);
    CHECK(fixture.service.navRequests()[0].entity == fixture.entity);
    CHECK(fixture.service.navRequests()[0].destination == target.vec3Value);
    CHECK(fixture.service.navRequests()[0].speed == 2.5f);
    REQUIRE(fixture.service.commands().size() == 2);
    CHECK(fixture.service.commands()[0].kind == hbn::ai::AiCommandKind::PlayAnimation);
    CHECK(fixture.service.commands()[1].kind == hbn::ai::AiCommandKind::Signal);
}

TEST_CASE("behavior tree rejects unknown nodes and malformed JSON") {
    Fixture fixture;
    const std::string unknown = R"(<root BTCPP_format="4">
  <BehaviorTree ID="Bad"><NotRegistered/></BehaviorTree>
</root>)";
    CHECK_FALSE(fixture.load(unknown));
    CHECK_FALSE(fixture.error.empty());

    const std::string malformed = R"({"tree": {"type": "Sequence", "children": [})";
    CHECK_FALSE(fixture.load(malformed));
    CHECK_FALSE(fixture.error.empty());
}

TEST_CASE("behavior tree debug snapshot reports node status") {
    Fixture fixture;
    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="DebugTree"><SetBlackboardValue key="a" value="b"/></BehaviorTree>
</root>)";
    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);
    fixture.service.update(fixture.world, 1.0f / 60.0f);
    std::vector<hbn::ai::BehaviorTreeDebugNode> nodes;
    REQUIRE(fixture.service.debugSnapshot(fixture.entity, nodes));
    CHECK_FALSE(nodes.empty());
}

TEST_CASE("behavior tree halt removes the instance and restart keeps the tree") {
    Fixture fixture;
    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="HaltTree"><Wait seconds="1.0"/></BehaviorTree>
</root>)";
    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);
    fixture.service.update(fixture.world, 0.1f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Running);

    REQUIRE(fixture.service.haltTree(fixture.entity));
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Idle);
    std::vector<hbn::ai::BehaviorTreeDebugNode> nodes;
    CHECK_FALSE(fixture.service.debugSnapshot(fixture.entity, nodes));

    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);
    fixture.service.update(fixture.world, 0.1f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Running);
    REQUIRE(fixture.service.restartTree(fixture.entity));
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Idle);
    fixture.service.update(fixture.world, 0.1f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Running);
}

TEST_CASE("behavior tree script action invokes the host callback") {
    Fixture fixture;
    hbn::PersistentId seen;
    std::string seenName;
    fixture.service.setScriptNodeCallback(
        [&](const hbn::PersistentId entity, const std::string_view name) {
            seen = entity;
            seenName = std::string(name);
            return name == "CustomNode" ? hbn::ai::BehaviorTreeStatus::Success
                                        : hbn::ai::BehaviorTreeStatus::Failure;
        });
    const std::string xml = R"(<root BTCPP_format="4">
  <BehaviorTree ID="ScriptTree"><ScriptAction script="CustomNode"/></BehaviorTree>
</root>)";
    REQUIRE_MESSAGE(fixture.load(xml), fixture.error);
    fixture.service.update(fixture.world, 1.0f / 60.0f);
    CHECK(fixture.service.status(fixture.entity) == hbn::ai::BehaviorTreeStatus::Success);
    CHECK(seen == fixture.entity);
    CHECK(seenName == "CustomNode");
}
