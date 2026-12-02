#include <hbn/editor/editor_pie.hpp>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#include <utility>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

struct EditorPieSession::Impl {
    std::unique_ptr<hbn::World> playWorld;
};

EditorPieSession::EditorPieSession() : impl_(std::make_unique<Impl>()) {}

EditorPieSession::~EditorPieSession() = default;

bool EditorPieSession::start(const hbn::World& editWorld, std::string* error) {
    stop();
    if (error != nullptr) {
        error->clear();
    }

    hbn::scene::SceneData scene;
    std::string message;
    if (!hbn::scene::SceneWriter::write(editWorld, {}, scene, &message)) {
        setError(error, std::move(message));
        return false;
    }

    auto world = std::make_unique<hbn::World>();
    hbn::scene::SceneLoader loader;
    if (!loader.instantiate(scene, *world, &message)) {
        setError(error, std::move(message));
        return false;
    }
    impl_->playWorld = std::move(world);
    return true;
}

void EditorPieSession::stop() { impl_->playWorld.reset(); }

bool EditorPieSession::active() const noexcept { return impl_->playWorld != nullptr; }

hbn::World* EditorPieSession::playWorld() noexcept { return impl_->playWorld.get(); }

const hbn::World* EditorPieSession::playWorld() const noexcept { return impl_->playWorld.get(); }

} // namespace hbn::editor
