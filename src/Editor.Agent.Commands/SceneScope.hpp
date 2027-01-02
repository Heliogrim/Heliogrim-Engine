#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Level;
#endif

namespace hg::editor::agent {
	/** What the scene hierarchy panel shows: the loaded levels of the editor instance, or a single actor. */
	struct SceneScope {
		Vector<ptr<const engine::core::Level>> levels;
		ptr<Actor> single = nullptr;
	};

	/** `None` without a UI model or an instance. */
	[[nodiscard]] Opt<SceneScope> readScene();

	[[nodiscard]] Vector<ptr<Actor>> actorsOf(ref<const SceneScope> scope_);
}
