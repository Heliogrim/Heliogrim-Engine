#include "SceneInputs.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Common;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	template <class Uploads_>
	void declareUpload(
		ref<BlockBuilder> builder_,
		const StringView name_,
		const ResourceHandle target_,
		const nmpt<const SceneInputs> inputs_,
		Uploads_ SceneInputs::* const member_
	);
}

SceneTargets hg::engine::render::graph::declareSceneTargets(ref<BlockBuilder> builder_, const vk::Format colorFormat_) {
	const auto relative = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F };

	const auto color = builder_.resource(
		"sceneColor",
		ImageDesc {
			.format = colorFormat_,
			.extent = relative,
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			// persistent: without a clear the first writer loads last frame's colour, which smears wherever no sky draws
			.clear = vk::ClearValue { vk::ClearColorValue { 0.F, 0.F, 0.F, 1.F } }
		},
		Lifetime::ePersistent,
		Unwritten::eClear,
		RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
	);
	const auto depth = builder_.resource(
		"sceneDepth",
		ImageDesc {
			.format = vk::Format::eD32Sfloat,
			.extent = relative,
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = vk::ClearValue { vk::ClearDepthStencilValue { 1.F, 0u } }
		},
		Lifetime::eTransient,
		Unwritten::eClear
	);
	return SceneTargets { color, depth };
}

ResourceHandle hg::engine::render::graph::importSceneInstances(ref<BlockBuilder> builder_, const nmpt<const SceneInputs> inputs_) {
	// a floor, not the count: declare runs before the first fill and the count must not key the compile; the import binds its whole buffer
	const auto bytes = static_cast<u64>(sizeof(math::mat4));
	const auto instances = builder_.import(
		"sceneInstances",
		BufferDesc { .size = fixedSize(bytes) },
		RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
	);
	declareUpload(builder_, "sceneInstancesUpload", instances, inputs_, &SceneInputs::instanceUploads);
	return instances;
}

ResourceHandle hg::engine::render::graph::importSceneLights(ref<BlockBuilder> builder_, const nmpt<const SceneInputs> inputs_) {
	const auto lights = builder_.import(
		"sceneLights",
		BufferDesc { .size = fixedSize(sizeof(graphics::GlslLight)) },
		RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
	);
	declareSceneLightUpload(builder_, lights, inputs_);
	return lights;
}

void hg::engine::render::graph::declareSceneLightUpload(
	ref<BlockBuilder> builder_,
	const ResourceHandle lights_,
	const nmpt<const SceneInputs> inputs_
) {
	declareUpload(builder_, "sceneLightsUpload", lights_, inputs_, &SceneInputs::lightUploads);
}

/**/
namespace {
	/** Records the batch `fill` took; an empty batch records nothing. */
	template <class Uploads_>
	class UploadBody final :
		public PassBody {
	public:
		UploadBody(const ResourceHandle target_, const nmpt<const SceneInputs> inputs_, Uploads_ SceneInputs::* const member_) :
			target(target_),
			inputs(inputs_),
			member(member_) {}

	public:
		ResourceHandle target;
		nmpt<const SceneInputs> inputs;
		Uploads_ SceneInputs::* member;

	public:
		void record(ref<PassContext> context_) override {
			const auto& uploads = (*inputs).*member;
			context_.commands().uploadBuffer(
				target,
				std::span { uploads.regions },
				std::span<const std::byte> { reinterpret_cast<ptr<const std::byte>>(uploads.bytes.data()), uploads.bytes.size() }
			);
		}
	};

	template <class Uploads_>
	void declareUpload(
		ref<BlockBuilder> builder_,
		const StringView name_,
		const ResourceHandle target_,
		const nmpt<const SceneInputs> inputs_,
		Uploads_ SceneInputs::* const member_
	) {
		// blocks share the import helper: the first declares, so the pass precedes every reader of the target
		if (builder_.hasPass(name_)) {
			return;
		}

		builder_.pass(name_, [target_, inputs_, member_] { return makeBody<UploadBody<Uploads_>>(target_, inputs_, member_); })
			.kind(PassKind::eTransfer)
			.writes(target_, Access::eTransferDst);
	}
}
