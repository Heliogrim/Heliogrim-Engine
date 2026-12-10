#pragma once

#include <Engine.Common/Sal.hpp>

#include "SaveLevel.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Action;
import Engine.Level;
#endif

namespace hg::editor::scene::actions {
	class SaveAllLevels :
		public DelegateAction {
	public:
		SaveAllLevels(mref<Vector<Arci<engine::core::Level>>> levels_);

		~SaveAllLevels() override;

		void claims(_Inout_ ref<Vector<ActionClaim>> out_) const override;

	private:
		Vector<Arci<SaveLevel>> _parts;

	public:
		[[nodiscard]] ref<const Vector<Arci<SaveLevel>>> parts() const noexcept;

	public:
		/** Runs every part inline, keeps going past a failure and returns every error joined. */
		Result<void, std::runtime_error> apply() override;

		/** The levels already saved stay saved. */
		Result<void, std::runtime_error> revoke() override;
	};
}
