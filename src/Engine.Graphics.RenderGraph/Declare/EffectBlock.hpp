#pragma once

#include "BlockBuilder.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * A declarative render feature: describes its resources and passes into a builder, never records commands.
	 */
	class EffectBlock {
	public:
		virtual ~EffectBlock();

	public:
		[[nodiscard]] virtual StringView name() const noexcept = 0;

		virtual void declare(ref<BlockBuilder> builder_) const = 0;
	};
}
