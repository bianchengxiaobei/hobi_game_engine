#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include <hbn/world/module.hpp>
#include <hbn/world/module_registry.hpp>
#include <hbn/world/world.hpp>

namespace {

class TestModule final : public hbn::IModule {
  public:
    TestModule(std::string name, std::vector<std::string> dependencies, bool optional,
               std::vector<std::string>& attachLog, std::vector<std::string>& detachLog,
               bool attachResult = true, std::uint32_t apiVersion = hbn::kModuleApiVersion)
        : name_(std::move(name)), dependencies_(std::move(dependencies)), attachLog_(attachLog),
          detachLog_(detachLog), attachResult_(attachResult), apiVersion_(apiVersion) {
        dependencyPointers_.reserve(dependencies_.size() + 1);
        for (const std::string& dependency : dependencies_) {
            dependencyPointers_.push_back(dependency.c_str());
        }
        dependencyPointers_.push_back(nullptr);

        desc_.name = name_.c_str();
        desc_.apiVersion = apiVersion_;
        desc_.dependencies = dependencyPointers_.data();
        desc_.optional = optional;
    }

    const hbn::ModuleDesc& desc() const override { return desc_; }

    bool attach(hbn::ModuleContext&) override {
        attachLog_.push_back(name_);
        attached_ = attachResult_;
        return attachResult_;
    }

    void detach(hbn::ModuleContext&) override {
        detachLog_.push_back(name_);
        attached_ = false;
    }

  private:
    std::string name_;
    std::vector<std::string> dependencies_;
    std::vector<const char*> dependencyPointers_;
    hbn::ModuleDesc desc_;
    std::vector<std::string>& attachLog_;
    std::vector<std::string>& detachLog_;
    bool attachResult_ = true;
    std::uint32_t apiVersion_ = hbn::kModuleApiVersion;
    bool attached_ = false;
};

std::unique_ptr<TestModule> makeModule(std::string name, std::vector<std::string> dependencies,
                                       bool optional, std::vector<std::string>& attachLog,
                                       std::vector<std::string>& detachLog,
                                       bool attachResult = true,
                                       std::uint32_t apiVersion = hbn::kModuleApiVersion) {
    return std::make_unique<TestModule>(std::move(name), std::move(dependencies), optional,
                                        attachLog, detachLog, attachResult, apiVersion);
}

} // namespace

TEST_CASE("module registry attaches dependencies first and detaches in reverse") {
    hbn::World world;
    hbn::ModuleContext context{world};
    std::vector<std::string> attachLog;
    std::vector<std::string> detachLog;

    auto& registry = world.modules();
    REQUIRE(registry.add(makeModule("app", {"world"}, false, attachLog, detachLog)).hasValue());
    REQUIRE(registry.add(makeModule("world", {"core"}, false, attachLog, detachLog)).hasValue());
    REQUIRE(registry.add(makeModule("core", {}, false, attachLog, detachLog)).hasValue());
    REQUIRE(registry.validate().hasValue());

    REQUIRE(registry.attachAll(context).hasValue());
    REQUIRE(registry.order().size() == 3);
    CHECK(registry.order()[0] == "core");
    CHECK(registry.order()[1] == "world");
    CHECK(registry.order()[2] == "app");
    CHECK(registry.isAttached("app"));
    CHECK(registry.size() == 3);

    registry.detachAll(context);
    REQUIRE(detachLog.size() == 3);
    CHECK(detachLog[0] == "app");
    CHECK(detachLog[1] == "world");
    CHECK(detachLog[2] == "core");
    CHECK_FALSE(registry.isAttached("app"));
}

TEST_CASE("module registry reports missing dependencies") {
    hbn::World world;
    hbn::ModuleContext context{world};
    std::vector<std::string> attachLog;
    std::vector<std::string> detachLog;

    REQUIRE(world.modules()
                .add(makeModule("app", {"missing"}, false, attachLog, detachLog))
                .hasValue());
    const auto result = world.modules().attachAll(context);
    CHECK_FALSE(result.hasValue());
    CHECK(result.error().find("missing dependency 'missing'") != std::string::npos);
    CHECK(attachLog.empty());
}

TEST_CASE("optional modules with missing dependencies are skipped") {
    hbn::World world;
    hbn::ModuleContext context{world};
    std::vector<std::string> attachLog;
    std::vector<std::string> detachLog;

    REQUIRE(world.modules()
                .add(makeModule("optional", {"missing"}, true, attachLog, detachLog))
                .hasValue());
    REQUIRE(world.modules().attachAll(context).hasValue());
    CHECK(world.modules().order().empty());
    CHECK(attachLog.empty());
}

TEST_CASE("module registry rejects cycles, duplicates, and API mismatches") {
    hbn::World world;
    std::vector<std::string> attachLog;
    std::vector<std::string> detachLog;

    REQUIRE(world.modules().add(makeModule("a", {"b"}, false, attachLog, detachLog)).hasValue());
    REQUIRE(world.modules().add(makeModule("b", {"a"}, false, attachLog, detachLog)).hasValue());
    const auto cycle = world.modules().validate();
    CHECK_FALSE(cycle.hasValue());
    CHECK(cycle.error().find("cycle") != std::string::npos);

    hbn::World duplicateWorld;
    REQUIRE(duplicateWorld.modules()
                .add(makeModule("same", {}, false, attachLog, detachLog))
                .hasValue());
    const auto duplicate =
        duplicateWorld.modules().add(makeModule("same", {}, false, attachLog, detachLog));
    CHECK_FALSE(duplicate.hasValue());
    CHECK(duplicate.error().find("duplicate") != std::string::npos);

    hbn::World apiWorld;
    const auto mismatch =
        apiWorld.modules().add(makeModule("bad-api", {}, false, attachLog, detachLog, true, 99));
    CHECK_FALSE(mismatch.hasValue());
    CHECK(mismatch.error().find("API version") != std::string::npos);
}

TEST_CASE("optional module disable matrix cascades through dependencies") {
    hbn::World world;
    hbn::ModuleContext context{world};
    std::vector<std::string> attachLog;
    std::vector<std::string> detachLog;

    REQUIRE(world.modules().add(makeModule("base", {}, false, attachLog, detachLog)).hasValue());
    REQUIRE(world.modules()
                .add(makeModule("feature", {"missing"}, true, attachLog, detachLog))
                .hasValue());
    REQUIRE(
        world.modules().add(makeModule("app", {"feature"}, true, attachLog, detachLog)).hasValue());
    REQUIRE(
        world.modules().add(makeModule("tool", {"base"}, true, attachLog, detachLog)).hasValue());
    REQUIRE(world.modules().validate().hasValue());
    REQUIRE(world.modules().attachAll(context).hasValue());

    REQUIRE(world.modules().order().size() == 2);
    CHECK(world.modules().order()[0] == "base");
    CHECK(world.modules().order()[1] == "tool");
    CHECK_FALSE(world.modules().isAttached("feature"));
    CHECK_FALSE(world.modules().isAttached("app"));
    CHECK(attachLog.size() == 2);

    world.modules().detachAll(context);
    CHECK(detachLog.size() == 2);
    CHECK(detachLog[0] == "tool");
    CHECK(detachLog[1] == "base");
}

TEST_CASE("failed module attach rolls back previously attached modules") {
    hbn::World world;
    hbn::ModuleContext context{world};
    std::vector<std::string> attachLog;
    std::vector<std::string> detachLog;

    REQUIRE(
        world.modules().add(makeModule("app", {"broken"}, false, attachLog, detachLog)).hasValue());
    REQUIRE(world.modules()
                .add(makeModule("broken", {"base"}, false, attachLog, detachLog, false))
                .hasValue());
    REQUIRE(world.modules().add(makeModule("base", {}, false, attachLog, detachLog)).hasValue());

    const auto result = world.modules().attachAll(context);
    CHECK_FALSE(result.hasValue());
    CHECK(result.error().find("failed to attach") != std::string::npos);
    CHECK_FALSE(world.modules().isAttached("app"));
    CHECK(world.modules().attached().empty());
    REQUIRE(attachLog.size() == 2);
    CHECK(attachLog[0] == "base");
    CHECK(attachLog[1] == "broken");
    REQUIRE(detachLog.size() == 1);
    CHECK(detachLog[0] == "base");
}
