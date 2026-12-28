#pragma once

#include "Universe.hpp"
#include "UniverseContext.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::core {
	/**
	 * Lazy view over the current universes of the contexts that simulate.
	 */
	[[nodiscard]] inline auto simulatingUniverses(std::span<const nmpt<UniverseContext>> contexts_) noexcept {
		return contexts_
			| std::views::transform(
				[](ref<const nmpt<UniverseContext>> context_) -> ref<const SharedPtr<Universe>> {
					return context_->getCurrentUniverse();
				}
			)
			| std::views::filter([](ref<const SharedPtr<Universe>> universe_) { return universe_ != nullptr && universe_->isSimulating(); });
	}
}
