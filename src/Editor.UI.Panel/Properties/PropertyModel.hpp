#pragma once

#include "PropertyComponent.hpp"
#include "PropertySection.hpp"
#include "SubjectState.hpp"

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

	public:
		SharedPtr<service::PropertyService> service;

	private:
		engine::reflow::Signal<engine::acs::ComponentKey> _subject;
		engine::reflow::Signal<bool> _locked;

	public:
		/*
		 * Settles the open edits under the panel first, so that they reach the subject they were made for.
		 * Does nothing while locked.
		 */
		void changeSubject(
			ref<const engine::reflow::Signal<engine::acs::ComponentKey>> selected_,
			ref<const sptr<engine::reflow::Widget>> panel_
		);

		/* Shows another subject than the selected one, the selection stays. Settles like changeSubject. */
		void show(ref<const engine::acs::ComponentKey> key_, ref<const sptr<engine::reflow::Widget>> panel_);

		/* Keeps the shown subject while the selection changes; a subject without actor cannot be locked. */
		void setLocked(
			const bool locked_,
			ref<const engine::reflow::Signal<engine::acs::ComponentKey>> selected_,
			ref<const sptr<engine::reflow::Widget>> panel_
		);

		[[nodiscard]] engine::reflow::Source<bool> locked() const;

		[[nodiscard]] engine::reflow::Source<engine::acs::ComponentKey> shown() const;

		/* Whether the shown subject still exists, polled. */
		[[nodiscard]] engine::reflow::Source<SubjectState> state() const;

		/* The sections of the subject, polled. The list may outlive the model. */
		[[nodiscard]] sptr<PropertySectionList> sections() const;

		/* Name and type of the actor of the subject, polled; both empty without one. */
		[[nodiscard]] engine::reflow::Source<String> actorName() const;

		[[nodiscard]] engine::reflow::Source<String> actorType() const;

		/* The components of the actor of the subject in serial order, polled; empty without one. */
		[[nodiscard]] engine::reflow::Source<Vector<PropertyComponent>> components() const;

		/* Read once: name of the shown object, for a component its chip label. */
		[[nodiscard]] String shownName() const;
	};

	/**/

	[[nodiscard]] extern SharedPtr<PropertyModel> makePropertyModel(SharedPtr<service::PropertyService> service_);
}
