#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.UI.Main;
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui::service {
	struct Property;
	class PropertyService;
}

namespace hg::editor::ui {
	struct PropertySection {
		nmpt<const service::Property> property;
		/* The nth section of this property in the list, from 0. */
		u32 occurrence = 0u;
		/* How many sections before this one have the same title, of any property. */
		u32 sameTitleBefore = 0u;
		engine::acs::ComponentKey target;

		[[nodiscard]] bool operator==(ref<const PropertySection>) const noexcept = default;
	};

	/* What keeps a section over a selection change: its property and occurrence. */
	using PropertySectionKey = std::pair<nmpt<const service::Property>, u32>;
	using PropertySectionList = engine::reflow::ListSource<PropertySectionKey, PropertySection>;

	class PropertyModel {
	public:
		using selection_type = typename decltype(EditorUiModel::Scene::selected)::holder_type::type;

	public:
		explicit PropertyModel(SharedPtr<service::PropertyService> service_);

		~PropertyModel();

	private:
		engine::reflow::Signal<engine::acs::ComponentKey> _subject;
		u32 _changes = 0u;

	public:
		SharedPtr<service::PropertyService> service;

	public:
		/* Settles the open edits under the panel first, so that they reach the subject they were made for. */
		void changeSubject(
			ref<const Variant<std::nullptr_t, nmpt<Actor>, nmpt<HierarchyComponent>>> subject_,
			ref<const sptr<engine::reflow::Widget>> panel_
		);

		/* The sections of the subject, polled. The list may outlive the model. */
		[[nodiscard]] sptr<PropertySectionList> sections() const;
	};

	/**/

	[[nodiscard]] extern UniquePtr<PropertyModel> makePropertyModel(SharedPtr<service::PropertyService> service_);
}
