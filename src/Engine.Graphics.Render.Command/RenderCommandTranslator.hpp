#pragma once

#include <Engine.Common/__macro.hpp>
#include <Engine.Common/Sal.hpp>

#include "NativeBatch.hpp"
#include "Commands/__fwd.hpp"

namespace hg::engine::render::cmd {
	class RenderCommandBuffer;
}

namespace hg::engine::render::cmd {
	class macro_novtable RenderCommandTranslator {
	public:
		using this_type = RenderCommandTranslator;

	public:
		constexpr virtual ~RenderCommandTranslator() noexcept = default;

	public:
		[[nodiscard]] virtual uptr<NativeBatch> operator()(
			const ptr<const RenderCommandBuffer> commands_
		) noexcept = 0;

		[[nodiscard]] virtual uptr<NativeBatch> operator()(
			const ptr<const RenderCommandBuffer> commands_,
			mref<uptr<NativeBatch>> reuse_
		) noexcept = 0;

	public:
		/** Backend specific recording destination; the backend translator downcasts to its own type. */
		struct Target {
			virtual ~Target() = default;
		};

		/** Records `commands_` into `target_`; may throw, the target is then in an unspecified state. */
		virtual void record(_In_ ptr<const RenderCommandBuffer> commands_, _Inout_ ref<Target> target_) = 0;
	};
}
