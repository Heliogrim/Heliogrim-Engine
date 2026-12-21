#pragma once

#include <Engine.Common/String/Utf8String.hpp>
#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Common;
import Engine.Graphics.Render.Passes;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::test::gpu {
	using namespace hg;
	using namespace hg::engine;
	using namespace hg::engine::render::graph;
	using namespace hg::engine::accel;

	/** Reads a shader include below `HG_TEST_SHADER_ROOT`; refuses anything that escapes it. */
	[[nodiscard]] inline Opt<String> readShader(const StringView include_) {
		const auto base = std::filesystem::path { HG_TEST_SHADER_ROOT }.lexically_normal();
		const auto nameText = fromByteString(include_);
		const auto namePath = nameText.has_value() ? pathFromUtf8(*nameText) : None;
		if (not namePath.has_value()) {
			return None;
		}

		const auto& name = *namePath;
		const auto candidate = (base / name).lexically_normal();
		const auto relative = candidate.lexically_relative(base);
		if (name.is_absolute() || relative.empty() || *relative.begin() == "..") {
			return None;
		}

		std::ifstream in { candidate, std::ios::binary };
		if (not in) {
			return None;
		}

		std::stringstream text;
		text << in.rdbuf();
		return SomeVal<String>(text.str());
	}

	[[nodiscard]] inline TargetExtent extentOf(const u32 size_) {
		return TargetExtent { .extent = math::uivec3 { size_, size_, 1 } };
	}

	/** Declares the LUT through declareBrdfLut and reads it back to the host. */
	class LutReadbackBlock final :
		public EffectBlock {
	public:
		LutReadbackBlock(EffectRef effect_, BrdfLutPass::OnRecord onRecord_) :
			effect(std::move(effect_)),
			onRecord(std::move(onRecord_)) {}

	public:
		EffectRef effect;
		BrdfLutPass::OnRecord onRecord;

	public:
		[[nodiscard]] StringView name() const noexcept override {
			return "lut-readback";
		}

		void declare(ref<BlockBuilder> builder_) const override {
			builder_.provides(feature("sceneView"));
			const auto lut = declareBrdfLut(builder_, effect, onRecord);

			static_cast<void>(builder_.readback(lut));
		}
	};
}
