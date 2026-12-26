#pragma once

#include "Property.hpp"
#include "../UiService.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
#endif

namespace hg::editor::ui::service {
	struct SceneHierarchyEntry;
}

namespace hg::editor::ui::service {
	class PropertyService :
		public UiService {
	public:
		using this_type = PropertyService;

	public:
		PropertyService();

		~PropertyService() override;

	private:
		Vector<UniquePtr<Property>> _registered;

	public:
		void registerProperty(mref<Property> property_);

		/* Appends, so that a polled caller can reuse the vector. */
		void appendPropertiesFor(nmpt<const Actor> actor_, ref<Vector<nmpt<const Property>>> into_) const;

		void appendPropertiesFor(nmpt<const HierarchyComponent> component_, ref<Vector<nmpt<const Property>>> into_) const;
	};
}
