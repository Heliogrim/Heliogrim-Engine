#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
#endif

namespace hg::editor::ui {
	/**
	 * A tinted icon which follows the states of its host: an image when the icon id has a texture, else a placeholder surface.
	 * Both resolve the one component style `component_`, so the tint is a theme matter.
	 */
	[[nodiscard]] extern sptr<engine::reflow::Widget> makeIcon(
		const StringView id_,
		const StringView component_,
		ref<const engine::reflow::Widget> host_
	);
}
