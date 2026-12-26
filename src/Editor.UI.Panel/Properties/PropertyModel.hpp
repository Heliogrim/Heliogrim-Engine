#pragma once

#include "PropertySection.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::editor::ui::service {
	class PropertyService;
}

namespace hg::editor::ui {
	class PropertyModel {
	public:
		explicit PropertyModel(SharedPtr<service::PropertyService> service_);

		~PropertyModel();

	private:
		engine::reflow::Signal<engine::acs::ComponentKey> _subject;

	public:
		SharedPtr<service::PropertyService> service;

	public:
		/* Settles the open edits under the panel first, so that they reach the subject they were made for. */
		void changeSubject(
			ref<const engine::reflow::Signal<engine::acs::ComponentKey>> selected_,
			ref<const sptr<engine::reflow::Widget>> panel_
		);

		/* The sections of the subject, polled. The list may outlive the model. */
		[[nodiscard]] sptr<PropertySectionList> sections() const;
	};

	/**/

	[[nodiscard]] extern UniquePtr<PropertyModel> makePropertyModel(SharedPtr<service::PropertyService> service_);
}
