#pragma once

#include "../Command/__fwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Observability;
#endif

namespace hg::engine::graphics {
	/**
	 * Debug-utils label on a command buffer; the caller only builds one when the instance enabled VK_EXT_debug_utils.
	 */
	class CommandLabelSink final {
	private:
		ref<CommandBuffer> _cmd;

	public:
		/** Resolves the debug-utils entry points (not exported by the loader); call once after instance creation. */
		static void bind(ptr<void> instance_) noexcept;

		explicit CommandLabelSink(ref<CommandBuffer> cmd_) noexcept;

		void beginLabel(ref<const obs::SpanSite> site_) noexcept;

		void endLabel() noexcept;
	};
}
