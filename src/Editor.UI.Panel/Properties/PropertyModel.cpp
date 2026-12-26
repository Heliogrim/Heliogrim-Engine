#include "PropertyModel.hpp"

import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

PropertyModel::PropertyModel(SharedPtr<service::PropertyService> service_) :
	_subject(),
	service(::hg::move(service_)) {}

PropertyModel::~PropertyModel() = default;

void PropertyModel::changeSubject(
	ref<const Variant<std::nullptr_t, nmpt<Actor>, nmpt<HierarchyComponent>>> subject_,
	ref<const sptr<Widget>> panel_
) {

	auto key = engine::acs::ComponentKey {};
	if (subject_.is<nmpt<Actor>>()) {
		key = service::keyOf(subject_.as<nmpt<Actor>>());

	} else if (subject_.is<nmpt<HierarchyComponent>>()) {
		key = service::keyOf(subject_.as<nmpt<HierarchyComponent>>());
	}

	/* Counted before the check, so that a commit which selects the current subject again wins too. */
	const auto change = ++_changes;
	if (service::sameSubject(key, _subject.value())) {
		return;
	}

	/* A commit runs listeners, which may change the selection again. The latest one wins. */
	settleEdits(panel_);
	if (change == _changes) {
		_subject.set(key);
	}
}

sptr<PropertySectionList> PropertyModel::sections() const {

	/* The vectors are kept, so that a steady poll does not allocate. */
	auto collect = [
			target = service::PropertyTarget { _subject.source() },
			properties = service,
			found = Vector<nmpt<const service::Property>> {},
			components = Vector<ptr<HierarchyComponent>> {},
			result = Vector<PropertySection> {}
		]() mutable -> ref<const Vector<PropertySection>> {

		result.clear();
		const auto append = [&](const auto subject_, const engine::acs::ComponentKey key_) {
			found.clear();
			properties->appendPropertiesFor(subject_, found);
			for (const auto property : found) {
				const auto occurrence = std::ranges::count(result, property, &PropertySection::property);
				const auto sameTitle = std::ranges::count_if(
					result,
					[&](ref<const PropertySection> section_) { return section_.property->section == property->section; }
				);
				result.push_back(
					{
						.property = property,
						.occurrence = static_cast<u32>(occurrence),
						.sameTitleBefore = static_cast<u32>(sameTitle),
						.target = key_
					}
				);
			}
		};

		if (auto* const actor = target.resolve<Actor>(); actor != nullptr) {
			append(nmpt<const Actor> { actor }, service::keyOf(actor));

			/* By serial, the order of getComponents() changes on a removal. */
			components.clear();
			::hg::CopyTo(actor->getComponents(), std::back_inserter(components));
			std::ranges::sort(components, {}, [](const auto* const component_) { return component_->serial(); });

			for (auto* const component : components) {
				append(nmpt<const HierarchyComponent> { component }, service::keyOf(component));
			}

		} else if (auto* const component = target.resolve<HierarchyComponent>(); component != nullptr) {
			append(nmpt<const HierarchyComponent> { component }, target.key());
		}

		return result;
	};

	/* The signal is an input too, so a new subject shows at the next tick and not at the next poll. */
	auto list = poll(::hg::move(collect), PollRate::eHz4) | combine(
		_subject.source(),
		[](ref<const Vector<PropertySection>> sections_, ref<const engine::acs::ComponentKey>) -> ref<const Vector<PropertySection>> {
			return sections_;
		}
	);

	return listOf(
		::hg::move(list),
		[](ref<const PropertySection> section_) { return PropertySectionKey { section_.property, section_.occurrence }; }
	);
}

UniquePtr<PropertyModel> editor::ui::makePropertyModel(SharedPtr<service::PropertyService> service_) {
	return make_uptr<PropertyModel>(::hg::move(service_));
}
