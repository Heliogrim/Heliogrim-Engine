#include "VkPipelineBackend.hpp"

#include "VkPassBuilder.hpp"
#include "../Profile/EffectProfile.hpp"
#include "../Spec/FixedStateVk.hpp"
#include "../Spec/GraphicsPassSpecification.hpp"
#include "../Spec/SimpleEffectSpecification.hpp"
#include "../VkEffectCompiler.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Logging;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] smr<const EffectProfile> makeProfile() {
		return make_smr<EffectProfile>(EffectProfile { ._name = "pipeline-cache" });
	}

	[[nodiscard]] smr<SimpleEffectSpecification> makeSpec(ref<const BackendRequest> request_) {
		auto spec = make_smr<SimpleEffectSpecification>(Vector<smr<const lang::Symbol>> {});
		spec->setPassSpec(make_uptr<GraphicsPassSpecification>(toVkSpecification(request_.state)));
		return spec;
	}
}

VkPipelineBackend::VkPipelineBackend() :
	_compiler(makeVkAccCompiler()) {}

VkPipelineBackend::~VkPipelineBackend() = default;

smr<const AccelerationPipeline> VkPipelineBackend::create(ref<const BackendRequest> request_) {
	auto result = _compiler->compile(
		{
			.effect = request_.effect,
			.profile = makeProfile(),
			.spec = makeSpec(request_),
			.tier = request_.tier
		},
		request_.hit,
		request_.capture
	);
	return std::move(result.pipeline);
}

Opt<lang::ir::PipelineKey> VkPipelineBackend::shaderKeyOf(ref<const BackendRequest> request_) {
	const auto profile = makeProfile();
	const smr<const EffectSpecification> spec = makeSpec(request_);
	auto pass = VkPassBuilder {}.build(smr<const AccelerationEffect> { request_.effect }, spec, profile);
	if (pass == nullptr) {
		return None;
	}

	auto key = _composer.keyOf(profile, spec, pass, request_.tier);
	if (not key.has_value()) {
		return None;
	}
	return SomeVal<lang::ir::PipelineKey>(std::move(key).value());
}
