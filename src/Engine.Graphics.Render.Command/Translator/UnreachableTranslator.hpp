#pragma once

#include <Engine.Common/__macro.hpp>

#include "../RenderCommandTranslator.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg::engine::render::cmd {
	class macro_novtable UnreachableCmdTl :
		public RenderCommandTranslator {
	public:
		using this_type = UnreachableCmdTl;

	protected:
		UnreachableCmdTl() noexcept = default;

	public:
		constexpr ~UnreachableCmdTl() noexcept override = default;

	public:
		uptr<NativeBatch> operator()(const ptr<const RenderCommandBuffer>) noexcept override {
			std::unreachable();
		}

		uptr<NativeBatch> operator()(const ptr<const RenderCommandBuffer>, mref<uptr<NativeBatch>>) noexcept override {
			std::unreachable();
		}

		void record(ptr<const RenderCommandBuffer>, ref<Target>) override {
			std::unreachable();
		}
	};
}
