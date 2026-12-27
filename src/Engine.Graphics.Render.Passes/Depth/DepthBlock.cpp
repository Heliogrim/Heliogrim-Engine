#include "DepthBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "../Shape/SceneInputs.hpp"

import Engine.Common;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	/** An empty rendering scope: the depth attachment takes the load and clear the graph derived for it. */
	class DepthClearBody final :
		public PassBody {
	public:
		explicit DepthClearBody(const ResourceHandle depth_) :
			depth(depth_) {}

	public:
		ResourceHandle depth;

	public:
		void record(ref<PassContext> context_) override {
			auto info = engine::render::cmd::RenderingInfo {};
			info.depth = context_.attachment(whole(depth), vk::ImageLayout::eDepthAttachmentOptimal);
			const auto extent = context_.extent(depth);
			info.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } };

			context_.beginRendering(std::move(info));
			context_.commands().endRendering();
		}
	};
}

DepthBlock::DepthBlock(const vk::Format colorFormat_) :
	_colorFormat(colorFormat_) {}

DepthBlock::DepthBlock(
	const vk::Format colorFormat_,
	EffectRef scatter_,
	EffectRef blockBounds_,
	const nmpt<SceneTableInputs> tables_
) :
	_colorFormat(colorFormat_),
	_scatter(std::move(scatter_)),
	_blockBounds(std::move(blockBounds_)),
	_tables(tables_) {}

StringView DepthBlock::name() const noexcept {
	return "depth";
}

void DepthBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("sceneDepth"));
	if (_tables != nullptr) {
		declareSceneTableUpload(builder_, _scatter, _blockBounds, _tables);
	}

	const auto targets = declareSceneTargets(builder_, _colorFormat);

	// shortcut: no depth pre-draw yet, add one when the visibility buffer lands (Q15.4)
	builder_.pass("depth", [depth = targets.depth] { return makeBody<DepthClearBody>(depth); })
		.kind(PassKind::eGraphics)
		.writes(targets.depth, Access::eDepthWrite)
		.pass()
		.in(slot("depth"));
}
