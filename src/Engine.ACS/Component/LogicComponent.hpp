#pragma once

#include <Engine.ACS/Component/ComponentGuid.hpp>
#include <Engine.ACS/Component/ComponentLabel.hpp>
#include <Engine.ACS/Component/ComponentTypeId.hpp>
#include <Engine.ACS/Handle/Handle.hpp>
#include <Engine.ACS/Serialization/SelectScheme.hpp>
#include <Engine.Serialization/Access/__fwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg {
	class LogicComponent :
		public InheritBase<LogicComponent> {
	private:
		friend class ::hg::Actor;

	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

	public:
		using this_type = LogicComponent;
		using underlying_type = InheritBase<LogicComponent>;

	protected:
		LogicComponent(mref<ComponentGuid> guid_, mref<ComponentTypeId> typeId_) noexcept;

	public:
		LogicComponent(mref<LogicComponent> other_) noexcept = default;

		~LogicComponent() override = default;

	private:
		// Per-actor, never reused; written by the owning actor only.
		engine::acs::ComponentSerial _serial = engine::acs::invalidSerial;
		ComponentTypeId _typeId;
		ComponentGuid _guid;
		ComponentLabel _label;

	public:
		[[nodiscard]] engine::acs::ComponentSerial serial() const noexcept;

		[[nodiscard]] cref<ComponentTypeId> getTypeId() const noexcept;

		[[nodiscard]] ref<const ComponentGuid> guid() const noexcept;

		[[nodiscard]] ref<const ComponentLabel> label() const noexcept;

		void setLabel(mref<ComponentLabel> label_);
	};
}

// Every component carries a String label; a debug-STL string proxy points back at the old slot, so a byte copy leaves it stale.
namespace hg {
	template <class Type_> requires std::derived_from<Type_, ::hg::LogicComponent>
	struct relocatable<Type_> : std::false_type {};
}
