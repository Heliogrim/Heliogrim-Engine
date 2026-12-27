#pragma once

#include "../ShaderReader.hpp"
#include "../VertexInput.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** Edge of the square split-sum LUT. */
	inline constexpr u32 brdfLutSize = 512uL;

	/** The legacy `brdf/brdfLut.gen.*.asl` stages as one effect; `reader_` resolves their includes and, by name, the stages themselves. */
	[[nodiscard]] EffectRef makeBrdfLutEffect(const ShaderReaderRef reader_);

	/** A vertex and a fragment stage of the legacy shaders as one effect, empty when a stage is missing or does not parse. */
	[[nodiscard]] EffectRef makeStageEffect(
		const ShaderReaderRef reader_,
		const StringView name_,
		const StringView vs_,
		const StringView fs_,
		const std::span<const VertexInput> vertexInputs_ = {}
	);

	/** Draws the LUT quad into the resource bound through its handle. */
	class BrdfLutPass final :
		public PassBody {
	public:
		/** Test hook, called once per record. */
		using OnRecord = std::function<void()>;

	public:
		BrdfLutPass(const ResourceHandle handle_, OnRecord onRecord_) :
			_handle(handle_),
			_onRecord(std::move(onRecord_)) {}

	private:
		ResourceHandle _handle;
		OnRecord _onRecord;

	public:
		void record(ref<PassContext> context_) override;
	};
}
