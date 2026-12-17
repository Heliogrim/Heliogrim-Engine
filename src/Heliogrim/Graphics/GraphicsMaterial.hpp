#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg {
	class GraphicsMaterial {
	private:
		/**
		 * Internal
		 */
		SharedPtr<void> _internal;

	public:
		/**
		 * Gets the internal state
		 *
		 * @returns A cref&lt;SharedPtr&lt;void&gt;&gt;
		 */
		[[nodiscard]] cref<SharedPtr<void>> unwrap() const noexcept;
	};
}
