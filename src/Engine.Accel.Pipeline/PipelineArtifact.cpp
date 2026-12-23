#include "PipelineArtifact.hpp"

#include <Engine.Graphics/vkinc.hpp>

import std;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] bool isKnownVertexFormat(const u32 format_) noexcept;
	[[nodiscard]] bool hasOnlyEntryModel(const std::span<const u32> words_, const u32 model_);
	[[nodiscard]] constexpr u32 executionModelOf(const StageFlagBits flag_) noexcept;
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

	/* the kind must be the one the flags derive; compute has no vertex input */
	const auto derived = pipelineKindOf(in_.flags);
	if (not derived.has_value() || *derived != in_.kind) {
		return false;
	}

	if (in_.kind == PipelineKind::eCompute && (in_.vertexInput.stride != 0uL || not in_.vertexInput.attributes.empty())) {
		return false;
	}

	for (const auto& words : in_.stages) {
		if (words.size() < 5uz || words.front() != spirvMagic) {
			return false;
		}
	}

	if (in_.interfaces.size() != in_.stages.size() || in_.flags.size() != in_.stages.size()) {
		return false;
	}

	/* the stored SPIR-V must be the stage its flag claims */
	for (std::size_t i = 0uz; i < in_.stages.size(); ++i) {
		if (not hasOnlyEntryModel(in_.stages[i], executionModelOf(in_.flags[i]))) {
			return false;
		}
	}

	for (std::size_t i = 0uz; i < in_.interfaces.size(); ++i) {
		if (stageBitOf(in_.interfaces[i].stage) != in_.flags[i]) {
			return false;
		}
	}

	/**/

	/* layout: unique slots and ids, one dense set 0..n-1 each with bindings 0..m-1 */
	/* except a bindless set 0: only bindless ids, each at its reserved binding, holes allowed */
	/* every non-forward entry of an id must agree on its class */
	auto classOf = DenseMap<StringView, BindClass> {};
	for (const auto& desc : in_.interfaces) {
		for (const auto& candidate : desc.entries) {
			if (candidate.mode != BindMode::eForward && classOf.emplace(candidate.id, candidate.cls).first->second != candidate.cls) {
				return false;
			}
		}
	}

	/* slot = (set << 32) | binding */
	auto slots = DenseSet<u64> {};
	auto ids = DenseSet<StringView> {};
	auto perSet = Vector<u32>(maxDescriptorSets, 0uL);
	auto bindlessInSetZero = false;
	auto otherInSetZero = false;
	for (const auto& entry : in_.layout) {
		if (entry.set >= maxDescriptorSets) {
			return false;
		}

		if (not slots.insert((static_cast<u64>(entry.set) << 32) | entry.binding).second || not ids.emplace(entry.id).second) {
			return false;
		}

		++perSet[entry.set];

		const auto reserved = bindlessBinding(entry.id);
		if (reserved.has_value() && (entry.set != 0uL || *reserved != entry.binding)) {
			return false;
		}

		if (entry.set == 0uL) {
			(reserved.has_value() ? bindlessInSetZero : otherInSetZero) = true;
		}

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

		/* only image and sampler types form descriptor arrays */
		if ((entry.type == BindType::eUniformBuffer || entry.type == BindType::eStorageBuffer) && entry.count != 1uL) {
			return false;
		}
	}

	if (bindlessInSetZero && otherInSetZero) {
		return false;
	}

	auto gap = false;
	for (u32 set = 0uL; set < perSet.size(); ++set) {
		const auto count = perSet[set];
		if (count == 0uL) {
			gap = true;
			continue;
		}

		if (gap) {
			return false;
		}

		if (set == 0uL && bindlessInSetZero) {
			continue;
		}

		for (u32 binding = 0uL; binding < count; ++binding) {
			if (not slots.contains((static_cast<u64>(set) << 32) | binding)) {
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

	/**/

	/* vertex input */
	const auto& input = in_.vertexInput;
	if (input.rate > VertexRate::eInstance || input.stride > maxVertexStride) {
		return false;
	}

	auto locations = DenseSet<u32> {};
	for (const auto& attribute : input.attributes) {
		if (attribute.location >= maxVertexAttributes || not locations.insert(attribute.location).second ||
			not isKnownVertexFormat(attribute.format) || attribute.offset >= input.stride) {
			return false;
		}
	}

	if (input.attributes.empty() != (input.stride == 0uL)) {
		return false;
	}

	auto expectedAttributes = Vector<StringView> {};
	for (std::size_t i = 0uz; i < in_.interfaces.size(); ++i) {
		if (in_.flags[i] != StageFlagBits::eVertex) {
			continue;
		}

		for (const auto& entry : in_.interfaces[i].entries) {
			if (isVertexAttribute(entry)) {
				expectedAttributes.push_back(entry.id);
			}
		}
	}

	auto storedAttributes = Vector<StringView> {};
	for (const auto& attribute : input.attributes) {
		storedAttributes.push_back(attribute.id);
	}

	std::ranges::sort(expectedAttributes);
	std::ranges::sort(storedAttributes);
	if (expectedAttributes != storedAttributes) {
		return false;
	}

	/**/

	/* spec constants */
	auto expectedSpec = Vector<StringView> {};
	for (const auto& desc : in_.interfaces) {
		expectedSpec.insert(expectedSpec.end(), desc.specConstantIds.begin(), desc.specConstantIds.end());
	}

	std::ranges::sort(expectedSpec);
	expectedSpec.erase(std::ranges::unique(expectedSpec).begin(), expectedSpec.end());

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

/**/

namespace {
	/** The vertex formats the engine emits (vertexFormatOf); a stored value outside it never reaches Vulkan. */
	[[nodiscard]] bool isKnownVertexFormat(const u32 format_) noexcept {
		static constexpr std::array known {
		static_cast<u32>(vk::Format::eR8Uint),
		static_cast<u32>(vk::Format::eR8Unorm),
		static_cast<u32>(vk::Format::eR8G8Unorm),
		static_cast<u32>(vk::Format::eR8G8B8Unorm),
		static_cast<u32>(vk::Format::eR8G8B8A8Unorm),
		static_cast<u32>(vk::Format::eR8Sint),
		static_cast<u32>(vk::Format::eR8G8Sint),
		static_cast<u32>(vk::Format::eR8G8B8Sint),
		static_cast<u32>(vk::Format::eR8G8B8A8Sint),
		static_cast<u32>(vk::Format::eR16Uint),
		static_cast<u32>(vk::Format::eR16G16Uint),
		static_cast<u32>(vk::Format::eR16G16B16Uint),
		static_cast<u32>(vk::Format::eR16G16B16A16Uint),
		static_cast<u32>(vk::Format::eR16Sint),
		static_cast<u32>(vk::Format::eR16G16Sint),
		static_cast<u32>(vk::Format::eR16G16B16Sint),
		static_cast<u32>(vk::Format::eR16G16B16A16Sint),
		static_cast<u32>(vk::Format::eR32Uint),
		static_cast<u32>(vk::Format::eR32G32Uint),
		static_cast<u32>(vk::Format::eR32G32B32Uint),
		static_cast<u32>(vk::Format::eR32G32B32A32Uint),
		static_cast<u32>(vk::Format::eR32Sint),
		static_cast<u32>(vk::Format::eR32G32Sint),
		static_cast<u32>(vk::Format::eR32G32B32Sint),
		static_cast<u32>(vk::Format::eR32G32B32A32Sint),
		static_cast<u32>(vk::Format::eR16Sfloat),
		static_cast<u32>(vk::Format::eR16G16Sfloat),
		static_cast<u32>(vk::Format::eR16G16B16Sfloat),
		static_cast<u32>(vk::Format::eR16G16B16A16Sfloat),
		static_cast<u32>(vk::Format::eR32Sfloat),
		static_cast<u32>(vk::Format::eR32G32Sfloat),
		static_cast<u32>(vk::Format::eR32G32B32Sfloat),
		static_cast<u32>(vk::Format::eR32G32B32A32Sfloat),
		static_cast<u32>(vk::Format::eR64Sfloat),
		static_cast<u32>(vk::Format::eR64G64Sfloat),
		static_cast<u32>(vk::Format::eR64G64B64Sfloat),
		static_cast<u32>(vk::Format::eR64G64B64A64Sfloat)
		};
		return std::ranges::find(known, format_) != known.end();
	}

	/** Walks the instruction stream (bounds-checked); true iff every OpEntryPoint has `model_` and at least one exists. */
	[[nodiscard]] bool hasOnlyEntryModel(const std::span<const u32> words_, const u32 model_) {
		auto found = bool { false };
		for (std::size_t at = 5uz; at < words_.size();) {
			const auto count = static_cast<std::size_t>(words_[at] >> 16uL);
			const auto opcode = words_[at] & 0xFFFFuL;
			if (count == 0uz || count > words_.size() - at) {
				return false;
			}

			if (opcode == 15uL) {
				if (count < 4uz || words_[at + 1uz] != model_) {
					return false;
				}

				found = true;
			}

			at += count;
		}

		return found;
	}

	[[nodiscard]] constexpr u32 executionModelOf(const StageFlagBits flag_) noexcept {
		switch (flag_) {
			case StageFlagBits::eVertex: return 0uL;
			case StageFlagBits::eTessellationCtrl: return 1uL;
			case StageFlagBits::eTessellationEval: return 2uL;
			case StageFlagBits::eGeometry: return 3uL;
			case StageFlagBits::eFragment: return 4uL;
			default: return 5uL;
		}
	}
}
