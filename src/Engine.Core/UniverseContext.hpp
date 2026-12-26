#pragma once

#include "UniverseType.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::core {
	class UniverseContext {
	public:
		using this_type = UniverseContext;

	public:
		explicit UniverseContext(ref<class Session> owner_);

		UniverseContext(cref<this_type>) = delete;

		UniverseContext(mref<this_type>) noexcept = delete;

		~UniverseContext();

	private:
		nmpt<class Session> _owner;

		// Unsynchronised: setCurrentUniverse() must not run while stages read the universe.
		SharedPtr<class Universe> _universe;
		UniverseType _universeType;

	public:
		[[nodiscard]] ref<class Session> getOwner() const noexcept;

		[[nodiscard]] cref<SharedPtr<Universe>> getCurrentUniverse() const noexcept;

		void setCurrentUniverse(mref<SharedPtr<Universe>> nextUniverse_);

		[[nodiscard]] UniverseType getUniverseType() const noexcept;
	};
}
