#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Action;
import Engine.Assets.Type;
import Engine.Level;
#endif

namespace hg::editor::scene::actions {
	class SaveLevel :
		public DelegateAction {
	public:
		SaveLevel(mref<Arci<engine::core::Level>> level_);

		~SaveLevel() override;

		void claims(_Inout_ ref<Vector<ActionClaim>> out_) const override;

		Result<void, std::runtime_error> apply() override;

		/** A failed save has nothing to roll back. */
		Result<void, std::runtime_error> revoke() override;

	private:
		Arci<engine::core::Level> _level;
		Arci<engine::assets::LevelAsset> _levelAsset;
	};
}
