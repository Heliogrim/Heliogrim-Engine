#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Command;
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

	using ShaderReader = std::function<Opt<String>(StringView)>;

	/** The legacy `brdf/brdfLut.gen.*.asl` stages as one effect; `reader_` resolves their includes and, by name, the stages themselves. */
	[[nodiscard]] EffectRef makeBrdfLutEffect(ref<const ShaderReader> reader_);

	/** Two stages of the legacy `brdf/` shaders as one effect, empty when a stage is missing or does not parse. */
	[[nodiscard]] EffectRef makeBrdfEffect(ref<const ShaderReader> reader_, StringView name_, StringView vs_, StringView fs_);

	/** Draws the LUT quad into the resource bound through its handle. */
	class BrdfLutPass final :
		public PassBody {
	public:
		/** Test hook, called from the recorded command stream after the draw with the LUT image. */
		using AfterDraw = std::function<void(ref<accel::AccelCommandBuffer>, vk::Image)>;

	private:
		ResourceHandle _handle;
		AfterDraw _afterDraw;

	public:
		BrdfLutPass(const ResourceHandle handle_, AfterDraw afterDraw_) :
			_handle(handle_),
			_afterDraw(std::move(afterDraw_)) {}

	public:
		void record(ref<PassContext> context_) override;
	};
}
