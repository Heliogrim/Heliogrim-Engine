#include "PipelineArtifact.hpp"

import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] StageFlagBits stageBitOf(const lang::ir::EntryKind kind_) noexcept {
		switch (kind_) {
			case lang::ir::EntryKind::eVertex: return StageFlagBits::eVertex;
			case lang::ir::EntryKind::eTessCtrl: return StageFlagBits::eTessellationCtrl;
			case lang::ir::EntryKind::eTessEval: return StageFlagBits::eTessellationEval;
			case lang::ir::EntryKind::eGeometry: return StageFlagBits::eGeometry;
			case lang::ir::EntryKind::eFragment: return StageFlagBits::eFragment;
			default: return StageFlagBits::eCompute;
		}
	}
}

bool hg::engine::accel::isValidArtifact(ref<const PipelineArtifact> in_) {
	using namespace lang::ir;

	u8 flagUnion = u8 {};
	for (const auto flag : in_.flags) {
		if ((flagUnion & static_cast<u8>(flag)) != 0) {
			return false;
		}
		flagUnion |= static_cast<u8>(flag);
	}
	for (const auto& words : in_.stages) {
		if (words.size() < 5uz || words.front() != spirvMagic) {
			return false;
		}
	}

	if (in_.interfaces.size() != in_.stages.size() || in_.flags.size() != in_.stages.size()) {
		return false;
	}
	for (std::size_t i = 0uz; i < in_.interfaces.size(); ++i) {
		if (stageBitOf(in_.interfaces[i].stage) != in_.flags[i]) {
			return false;
		}
	}

	/* layout: unique slots and ids, one dense set 0..n-1 each with bindings 0..m-1 */
	/* every non-forward entry of an id must agree on its class */
	std::map<StringView, BindClass> classOf {};
	for (const auto& desc : in_.interfaces) {
		for (const auto& candidate : desc.entries) {
			if (candidate.mode != BindMode::eForward && classOf.emplace(candidate.id, candidate.cls).first->second != candidate.cls) {
				return false;
			}
		}
	}

	std::set<std::pair<u32, u32>> slots {};
	std::set<StringView> ids {};
	std::map<u32, u32> perSet {};
	for (const auto& entry : in_.layout) {
		if (entry.set >= maxDescriptorSets) {
			return false;
		}
		if (not slots.emplace(entry.set, entry.binding).second || not ids.emplace(entry.id).second) {
			return false;
		}
		++perSet[entry.set];

		const auto found = classOf.find(entry.id);
		if (found == classOf.end()) {
			return false;
		}
		/* not bind slots */
		const auto cls = found->second;
		if (cls == BindClass::eNone || cls == BindClass::ePushConstant || cls == BindClass::eWorkgroup ||
			bindTypeOfClass(cls) != entry.type) {
			return false;
		}
	}
	u32 expectedSet = 0uL;
	for (const auto& [set, count] : perSet) {
		if (set != expectedSet++) {
			return false;
		}
		for (u32 binding = 0uL; binding < count; ++binding) {
			if (not slots.contains({ set, binding })) {
				return false;
			}
		}
	}

	for (const auto& range : in_.constants) {
		const auto stages = static_cast<u8>(range.stages.unwrap);
		if (range.offset % 4uL != 0uL || range.size % 4uL != 0uL || range.size == 0uL || (stages & ~flagUnion) != 0) {
			return false;
		}
	}

	/* vertex input */
	const auto& input = in_.vertexInput;
	if (input.rate > VertexRate::eInstance || input.stride > maxVertexStride) {
		return false;
	}
	std::set<u32> locations {};
	for (const auto& attribute : input.attributes) {
		if (attribute.location >= maxVertexAttributes || not locations.insert(attribute.location).second ||
			attribute.format == 0uL || attribute.offset >= input.stride) {
			return false;
		}
	}
	if (input.attributes.empty() != (input.stride == 0uL)) {
		return false;
	}

	std::vector<StringView> expectedAttributes {};
	for (std::size_t i = 0uz; i < in_.interfaces.size(); ++i) {
		if (in_.flags[i] != StageFlagBits::eVertex) {
			continue;
		}
		for (const auto& entry : in_.interfaces[i].entries) {
			if (isVertexAttribute(entry)) {
				expectedAttributes.emplace_back(entry.id);
			}
		}
	}
	std::vector<StringView> storedAttributes {};
	for (const auto& attribute : input.attributes) {
		storedAttributes.emplace_back(attribute.id);
	}
	std::ranges::sort(expectedAttributes);
	std::ranges::sort(storedAttributes);
	if (expectedAttributes != storedAttributes) {
		return false;
	}

	/* spec constants */
	std::set<StringView> expectedSpec {};
	for (const auto& desc : in_.interfaces) {
		expectedSpec.insert(desc.specConstantIds.begin(), desc.specConstantIds.end());
	}
	if (in_.specConstants.size() != expectedSpec.size()) {
		return false;
	}
	auto at = expectedSpec.begin();
	for (std::size_t i = 0uz; i < in_.specConstants.size(); ++i, ++at) {
		const auto& record = in_.specConstants[i];
		if (record.constantId != i || record.id != *at) {
			return false;
		}
	}
	return true;
}
