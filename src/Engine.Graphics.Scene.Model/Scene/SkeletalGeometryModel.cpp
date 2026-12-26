#include "SkeletalGeometryModel.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.Common;
import Engine.Graphics.Components;

using namespace hg::engine::render;
using namespace hg::engine::graphics;
using namespace hg;

SkeletalGeometryModel::SkeletalGeometryModel(const ptr<SceneComponent> owner_) :
	InheritMeta(owner_),
	_skeletalGeometry(),
	_skeletalGeometryResource(),
	_streamable() {}

SkeletalGeometryModel::~SkeletalGeometryModel() = default;

void SkeletalGeometryModel::create(const ptr<render::RenderSceneSystem> system_) {}

void SkeletalGeometryModel::update(const ptr<render::RenderSceneSystem> system_) {}

void SkeletalGeometryModel::destroy(const ptr<render::RenderSceneSystem> system_) {}

void SkeletalGeometryModel::capture(nmpt<render::MeshCaptureInterface> mci_) const noexcept {}
