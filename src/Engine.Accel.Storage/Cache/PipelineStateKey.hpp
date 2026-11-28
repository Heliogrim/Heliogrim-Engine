#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Common;
#endif

namespace hg::engine::accel {
	enum class PipelineKind : u8 {
		eGraphics,
		eCompute,
		eMesh,
		eRaytracing
	};

	/**
	 * @details What a pipeline is keyed by: the shader content key plus the pass's fixed state.
	 */
	struct PipelineStateKey {
		lang::ir::PipelineKey shaders;
		PipelineKind kind = PipelineKind::eGraphics;
		FixedState state;

		/** Memory key only, never written to disk (see `writeKeyBytes`). */
		// shortcut: graph features keyed explicitly until the front end folds Specialisation into toggles
		u64 features = 0uLL;

		[[nodiscard]] bool operator==(const PipelineStateKey&) const noexcept = default;
	};

	/** `hashCombine` over every field including `features`; memory only. */
	struct PipelineStateKeyHash {
		[[nodiscard]] size_t operator()(ref<const PipelineStateKey> key_) const noexcept;
	};

	/**
	 * Disk bytes of a shader key: little-endian, explicit field walk (stage count, then per stage `mod`, `toggles`,
	 * `outputs`; `follows`; `tier`). No `hashCombine` output.
	 */
	void writeKeyBytes(ref<const lang::ir::PipelineKey> key_, ref<Vector<u8>> out_);

	/**
	 * Disk bytes of a pipeline key: the shader bytes, `kind`, then the `FixedState` field walk (enums at declared width,
	 * blend vector length-prefixed). `features` is left out on purpose: it is a `hashCombine` value and must never reach disk.
	 * Sharing a disk entry across feature sets is safe while features do not change the compiled shader output; once the
	 * front end folds the specialisation into toggles/outputs, features enter through the shader key. The memory key
	 * (`PipelineStateKeyHash`, `operator==`) does include features.
	 */
	void writeKeyBytes(ref<const PipelineStateKey> key_, ref<Vector<u8>> out_);

	/** `ContentHasher` over the key bytes. */
	[[nodiscard]] u64 diskHashOf(const std::span<const u8> keyBytes_) noexcept;
}
