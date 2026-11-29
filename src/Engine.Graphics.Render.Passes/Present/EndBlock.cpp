#include "EndBlock.hpp"

#include <Engine.Graphics/vkinc.hpp>

#include "../Shape/SceneInputs.hpp"

import Engine.Common;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	class PresentBlitBody final :
		public PassBody {
	public:
		PresentBlitBody(const ResourceHandle source_, const ResourceHandle target_) :
			_source(source_),
			_target(target_) {}

	private:
		ResourceHandle _source;
		ResourceHandle _target;

	public:
		void record(ref<PassContext> context_) override {
			context_.commands().blit(whole(_source), whole(_target));
		}
	};
}

EndBlock::EndBlock(const vk::Format sceneColorFormat_, const Opt<PresentTarget> target_) :
	_sceneColorFormat(sceneColorFormat_),
	_target(target_) {}

StringView EndBlock::name() const noexcept {
	return "end";
}

void EndBlock::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("present"));

	const auto targets = declareSceneTargets(builder_, _sceneColorFormat);
	if (not _target.has_value()) {
		builder_.slot(slot("present")).contributes(targets.color);
		return;
	}

	const auto resting = _target->layout == vk::ImageLayout::ePresentSrcKHR ? Access::ePresent : Access::eSampled;
	const auto target = builder_.import(
		"target",
		ImageDesc {
			.format = _target->format,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
			.layers = 1uL,
			.mips = 1uL,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None,
			.cube = false
		},
		RestingState { _target->layout, resting }
	);
	const auto color = targets.color;
	// shortcut: blit format support not checked (no device at declare), check at bind when a present format other than the current two appears
	builder_.pass("present", [color, target] { return makeBody<PresentBlitBody>(color, target); })
		.kind(PassKind::eTransfer)
		.reads(color, Access::eTransferSrc)
		.writes(target, Access::eTransferDst);
	builder_.slot(slot("present")).contributes(target);
}
