#pragma once

#include "FoldKey.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::editor::ui {
	/* The folds the user has toggled, for the session. */
	class FoldStates {
	private:
		Vector<std::pair<FoldKey, bool>> _states;

	public:
		void set(ref<const FoldKey> key_, const bool collapsed_);

		/* The initial state for a key which was never set. */
		[[nodiscard]] bool isCollapsed(ref<const FoldKey> key_, const bool initial_) const;
	};
}
