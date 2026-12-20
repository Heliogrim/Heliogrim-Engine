#pragma once

#include "Bind/BindLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::engine::accel {
	/** One row of the layout record: a symbol's string id mapped to its set, binding and kind. */
	struct LayoutRecordEntry {
		String id;
		u32 set = 0uL;
		u32 binding = 0uL;
		BindType type = BindType::eUniformBuffer;
		/** Descriptor array length; 0 = runtime array. */
		u32 count = 1uL;
	};

	enum class VertexRate : u8 {
		eVertex,
		eInstance
	};

	struct VertexAttributeRecord {
		String id;
		u32 location = 0uL;
		u32 offset = 0uL;
		/* VkFormat value */
		u32 format = 0uL;

		[[nodiscard]] bool operator==(const VertexAttributeRecord&) const noexcept = default;
	};

	/** Vertex binding 0. */
	struct VertexInputRecord {
		u32 stride = 0uL;
		VertexRate rate = VertexRate::eVertex;
		Vector<VertexAttributeRecord> attributes;

		[[nodiscard]] bool operator==(const VertexInputRecord&) const = default;
	};

	struct SpecConstantRecord {
		String id;
		u32 constantId = 0uL;

		[[nodiscard]] bool operator==(const SpecConstantRecord&) const noexcept = default;
	};

	/** Loader limits of the pipeline artifact. */
	constexpr u32 maxDescriptorSets = 4uL;
	constexpr u32 maxVertexAttributes = 32uL;
	constexpr u32 maxVertexStride = 4096uL;
	constexpr u32 spirvMagic = 0x07230203uL;

	/** The stage flag an interface of this entry kind must be stored under. */
	[[nodiscard]] constexpr StageFlagBits stageBitOf(const lang::ir::EntryKind kind_) noexcept {
		switch (kind_) {
			case lang::ir::EntryKind::eVertex: return StageFlagBits::eVertex;
			case lang::ir::EntryKind::eTessCtrl: return StageFlagBits::eTessellationCtrl;
			case lang::ir::EntryKind::eTessEval: return StageFlagBits::eTessellationEval;
			case lang::ir::EntryKind::eGeometry: return StageFlagBits::eGeometry;
			case lang::ir::EntryKind::eFragment: return StageFlagBits::eFragment;
			default: return StageFlagBits::eCompute;
		}
	}

	/**
	 * The vertex-stage inputs `linkVk` turns into attributes: every forward input, implicit ones too (they get a
	 * location in the layout and an offset and format in `ResolvedPipeline::vertexOffsets`, or the lowering fails
	 * without a vertex offset).
	 */
	[[nodiscard]] constexpr bool isVertexAttribute(ref<const lang::ir::InterfaceEntry> e_) noexcept {
		return e_.mode == lang::ir::BindMode::eForward && e_.input;
	}

	/** Other classes (e.g. acceleration structures) map to a uniform buffer, as the producer does today. */
	[[nodiscard]] constexpr BindType bindTypeOfClass(const lang::ir::BindClass cls_) noexcept {
		switch (cls_) {
			case lang::ir::BindClass::eStorageBuffer: return BindType::eStorageBuffer;
			case lang::ir::BindClass::eTexture: return BindType::eTexture;
			case lang::ir::BindClass::eSampler: return BindType::eTextureSampler;
			case lang::ir::BindClass::eStorageImage: return BindType::eStorageImage;
			default: return BindType::eUniformBuffer;
		}
	}

	/**
	 * @details What the T1a artifact store keeps per `PipelineKey`: everything a backend needs to skip resolve, slice,
	 *  layout, emit and optimise. Spec constant ids by name are carried in
	 *  `InterfaceDesc::specConstantIds`; the pipeline-wide numbering is re-derived with the same rule as
	 *  `assignPipelineSpecConstants` (Ir/Layout.hpp), which the consumer must call instead of reimplementing it.
	 */
	struct PipelineArtifact {
		/** SPIR-V words per stage */
		Vector<Vector<u32>> stages;
		Vector<StageFlagBits> flags;
		Vector<LayoutRecordEntry> layout;
		Vector<PushConstant> constants;
		Vector<lang::ir::InterfaceDesc> interfaces;
		VertexInputRecord vertexInput;
		/* sorted by id, constantId == index */
		Vector<SpecConstantRecord> specConstants;
		PipelineKind kind = PipelineKind::eGraphics;
	};

	/** Cross-record rules of the loader: what a backend may rely on when it builds from the artifact. */
	[[nodiscard]] bool isValidArtifact(ref<const PipelineArtifact> in_);
}
