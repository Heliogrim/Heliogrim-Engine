#include <spirv/unified1/spirv.hpp11>

/**/

#include "SubgroupCheck.hpp"

import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] bool supportsOperation(StringView name_, ref<const engine::graphics::SubgroupSupport> support_) noexcept;
}

Opt<String> hg::engine::accel::missingSubgroupSupport(
	ref<const lang::ir::InterfaceDesc> interface_,
	ref<const engine::graphics::SubgroupSupport> support_
) {
	for (const auto& name : interface_.subgroupOperations) {
		if (not supportsOperation(name, support_)) {
			return SomeVal<String>("the GPU lacks the subgroup operation '" + name + "'");
		}
	}

	if (interface_.maximalReconvergence && not support_.maximalReconvergence) {
		return SomeVal<String>(
			"the GPU lacks VK_KHR_shader_maximal_reconvergence, which subgroup operations under a condition that differs "
			"between invocations need"
		);
	}

	return None;
}

/**/

namespace {
	bool supportsOperation(StringView name_, ref<const engine::graphics::SubgroupSupport> support_) noexcept {
		const auto* const form = lang::ir::findBuiltinSpirvForm(name_);
		if (form == nullptr) {
			return false;
		}

		switch (form->capability) {
			/* basic operations in compute are guaranteed by Vulkan */
			case spv::Capability::GroupNonUniform:
				return true;
			case spv::Capability::GroupNonUniformVote:
				return support_.compute && support_.vote;
			case spv::Capability::GroupNonUniformBallot:
				return support_.compute && support_.ballot;
			case spv::Capability::GroupNonUniformArithmetic:
				return support_.compute && support_.arithmetic;
			default:
				return false;
		}
	}
}
