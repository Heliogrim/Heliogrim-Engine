#include "PropertyModel.hpp"

import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	using SubjectWriter = std::function<void(ref<const Actor>, ref<String>)>;

	[[nodiscard]] Source<String> pollSubject(
		Source<engine::acs::ComponentKey> subject_,
		SubjectWriter write_
	);

	/* Writes the entries in place, so that a second run over the same components does not allocate. */
	void collectComponents(
		ref<const Actor> actor_,
		ref<Vector<ptr<HierarchyComponent>>> scratch_,
		ref<Vector<PropertyComponent>> into_
	);

	void writeName(ref<const Actor> actor_, ref<String> into_);

	void writeType(ref<const Actor> actor_, ref<String> into_);

	[[nodiscard]] SubjectState stateOf(ref<const service::PropertyTarget> target_);
}

PropertyModel::PropertyModel(SharedPtr<service::PropertyService> service_) :
	service(::hg::move(service_)),
	_subject(),
	_locked(false) {}

PropertyModel::~PropertyModel() = default;

void PropertyModel::changeSubject(ref<const Signal<engine::acs::ComponentKey>> selected_, ref<const sptr<Widget>> panel_) {

	if (_locked.value()) {
		return;
	}

	if (service::sameSubject(selected_.value(), _subject.value())) {
		return;
	}

	/* A commit runs listeners, which may change the selection again, so it is read afterwards. */
	settleEdits(panel_);
	_subject.set(selected_.value());
}

void PropertyModel::show(ref<const engine::acs::ComponentKey> key_, ref<const sptr<Widget>> panel_) {

	/* The key may come from the subject itself, which a commit changes. */
	const auto key = key_;
	if (service::sameSubject(key, _subject.value())) {
		return;
	}

	settleEdits(panel_);
	_subject.set(key);
}

void PropertyModel::setLocked(
	const bool locked_,
	ref<const Signal<engine::acs::ComponentKey>> selected_,
	ref<const sptr<Widget>> panel_
) {

	/* Checked first, unlocking changes the watched state which may call this again. */
	if (_locked.value() == locked_) {
		return;
	}

	if (not locked_) {
		_locked.set(false);
		changeSubject(selected_, panel_);
		return;
	}

	if (service::resolveActor(service::actorKeyOf(_subject.value())) != nullptr) {
		_locked.set(true);
	}
}

Source<bool> PropertyModel::locked() const {
	return _locked.source();
}

Source<engine::acs::ComponentKey> PropertyModel::shown() const {
	return _subject.source();
}

Source<SubjectState> PropertyModel::state() const {
	auto read = [target = service::PropertyTarget { _subject.source() }]() { return stateOf(target); };
	return poll(::hg::move(read), PollRate::eHz4);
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
		const auto append = [&](
			const auto subject_,
			const engine::acs::ComponentKey key_,
			const ComponentTypeId type_
		) {
			found.clear();
			properties->appendPropertiesFor(subject_, found);
			for (const auto property : found) {
				const auto occurrence = std::ranges::count(result, property, &PropertySection::property);
				const auto sameTypeBefore = std::ranges::count_if(
					result,
					[property, type_](ref<const PropertySection> other_) {
						return other_.property == property && other_.componentType == type_;
					}
				);
				result.emplace_back(
					PropertySection {
						.property = property,
						.componentType = type_,
						.target = key_,
						.occurrence = static_cast<u32>(occurrence),
						.sameTypeBefore = static_cast<u32>(sameTypeBefore)
					}
				);
			}
		};

		if (auto* const actor = target.resolve<Actor>(); actor != nullptr) {
			append(nmpt<const Actor> { actor }, service::keyOf(actor), {});

			/* By serial, the order of getComponents() changes on a removal. */
			components.clear();
			::hg::CopyTo(actor->getComponents(), std::back_inserter(components));
			std::ranges::sort(components, {}, [](const auto* const component_) { return component_->serial(); });

			for (auto* const component : components) {
				append(
					nmpt<const HierarchyComponent> { component },
					service::keyOf(component),
					component->getTypeId()
				);
			}

		} else if (auto* const component = target.resolve<HierarchyComponent>(); component != nullptr) {
			append(nmpt<const HierarchyComponent> { component }, target.key(), component->getTypeId());
		}

		/* The totals first, they decide the suffix which the numbers depend on. */
		for (auto& section : result) {
			section.sameTitleTotal = static_cast<u32>(
				std::ranges::count_if(
					result,
					[&](ref<const PropertySection> other_) {
						return other_.property->section == section.property->section;
					}
				)
			);
		}

		for (auto section = result.begin(); section != result.end(); ++section) {
			section->sameTitleBefore = static_cast<u32>(
				std::count_if(
					result.begin(),
					section,
					[&](ref<const PropertySection> other_) {
						return other_.property->section == section->property->section &&
							titleSuffixOf(other_) == titleSuffixOf(*section);
					}
				)
			);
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

Source<String> PropertyModel::actorName() const {
	return pollSubject(_subject.source() | map(&service::actorKeyOf), &writeName);
}

Source<String> PropertyModel::actorType() const {
	return pollSubject(_subject.source() | map(&service::actorKeyOf), &writeType);
}

Source<Vector<PropertyComponent>> PropertyModel::components() const {

	auto actorKey = _subject.source() | map(&service::actorKeyOf);
	auto read = [
		target = service::PropertyTarget { actorKey },
		scratch = Vector<ptr<HierarchyComponent>> {},
		result = Vector<PropertyComponent> {}
	]() mutable
		-> ref<const Vector<PropertyComponent>> {

		if (auto* const actor = target.resolve<Actor>(); actor != nullptr) {
			collectComponents(*actor, scratch, result);

		} else {
			result.clear();
		}
		return result;
	};

	return poll(::hg::move(read), PollRate::eHz4) | combine(
		::hg::move(actorKey),
		[](
			ref<const Vector<PropertyComponent>> components_ [[clang::lifetimebound]],
			ref<const engine::acs::ComponentKey>
		)
			-> ref<const Vector<PropertyComponent>> { return components_; }
	);
}

String PropertyModel::shownName() const {
	auto name = String {};
	const service::PropertyTarget target { _subject.source() };
	if (const auto actor = target.resolve<Actor>(); actor != nullptr) {
		writeName(*actor, name);

	} else if (const auto component = target.resolve<HierarchyComponent>(); component != nullptr) {
		const auto* const owner = service::resolveActor(service::actorKeyOf(target.key()));
		if (owner == nullptr) {
			return name;
		}

		auto scratch = Vector<ptr<HierarchyComponent>> {};
		auto entries = Vector<PropertyComponent> {};
		collectComponents(*owner, scratch, entries);
		const auto entry = ::hg::FindIf(entries, [key = target.key()](ref<const PropertyComponent> entry_) {
			return service::sameSubject(entry_.key, key);
		});
		if (entry != entries.end()) {
			name = chipLabelOf(*entry);
		}
	}
	return name;
}

SharedPtr<PropertyModel> editor::ui::makePropertyModel(SharedPtr<service::PropertyService> service_) {
	return make_sptr<PropertyModel>(::hg::move(service_));
}

/**/

namespace {
	Source<String> pollSubject(Source<engine::acs::ComponentKey> subject_, SubjectWriter write_) {

		/* The string is kept, so that a steady poll does not allocate. */
		auto read = [
			target = service::PropertyTarget { subject_ },
			text = String {},
			write_ = ::hg::move(write_)
		]() mutable
			-> ref<const String> {

			text.clear();
			if (auto* const actor = target.resolve<Actor>(); actor != nullptr) {
				write_(*actor, text);
			}

			return text;
		};

		return poll(::hg::move(read), PollRate::eHz4) | combine(
			::hg::move(subject_),
			[](ref<const String> text_ [[clang::lifetimebound]], ref<const engine::acs::ComponentKey>)
				-> ref<const String> { return text_; }
		);
	}

	void collectComponents(
		ref<const Actor> actor_,
		ref<Vector<ptr<HierarchyComponent>>> scratch_,
		ref<Vector<PropertyComponent>> into_
	) {

		scratch_.clear();
		::hg::CopyTo(actor_.getComponents(), std::back_inserter(scratch_));
		std::ranges::sort(scratch_, {}, [](const auto component_) { return component_->serial(); });

		into_.resize(scratch_.size());
		for (auto i = 0uz; i < scratch_.size(); ++i) {
			const auto* const component = scratch_[i];
			const auto* const parent = component->getParentComponent();

			auto& entry = into_[i];
			entry.key = service::keyOf(nmpt<const HierarchyComponent> { component });
			entry.parent = parent != nullptr ? parent->serial() : engine::acs::ComponentKey {}.serial;
			entry.type = service::componentTypeName(component->getTypeId());
			entry.name = component->label().text;

			const auto equal = std::count_if(
				into_.begin(),
				into_.begin() + static_cast<std::ptrdiff_t>(i),
				[&](ref<const PropertyComponent> other_) {
					return other_.type == entry.type && other_.name == entry.name;
				}
			);
			entry.number = equal == 0 ? 0u : static_cast<u32>(equal) + 1u;
		}
	}

	void writeName(ref<const Actor> actor_, ref<String> into_) {

		const auto& label = actor_.label().text;
		if (label.empty()) {
			into_ = StringView { "Unnamed actor" };
			return;
		}

		into_ = label;
	}

	void writeType(ref<const Actor>, ref<String> into_) {
		into_ = "Actor";
	}

	SubjectState stateOf(ref<const service::PropertyTarget> target_) {

		const auto key = target_.key();
		if (service::sameSubject(key, {})) {
			return SubjectState::eAlive;
		}

		const auto actorKey = service::actorKeyOf(key);
		if (service::resolveActor(actorKey) == nullptr) {
			return SubjectState::eActorGone;
		}

		if (service::isActorKey(key) || target_.resolve<HierarchyComponent>() != nullptr) {
			return SubjectState::eAlive;
		}

		return SubjectState::eComponentGone;
	}
}
