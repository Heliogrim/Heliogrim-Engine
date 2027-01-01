#include "SectionRegistry.hpp"

#include "PropertyModel.hpp"

import Editor.UI;
import Editor.UI.Service;
import Engine.Common;
import std;

using namespace hg::editor::ui;
using namespace hg;

void SectionRegistry::add(LiveSection section_) {

	std::erase_if(_sections, [](ref<const LiveSection> live_) { return live_.section.expired(); });
	_sections.emplace_back(::hg::move(section_));
}

void SectionRegistry::setAllCollapsed(const bool collapsed_) {
	for (const auto& live : _sections) {
		if (const auto section = live.section.lock(); section != nullptr) {
			section->setCollapsed(collapsed_);
			_folds.set(*live.key, collapsed_);
		}

		if (const auto advanced = live.advanced.lock(); advanced != nullptr) {
			advanced->setCollapsed(collapsed_);
			_folds.set(advancedKeyOf(*live.key), collapsed_);
		}
	}
}

u32 SectionRegistry::resetAll(ref<const engine::acs::ComponentKey> asked_) {
	const auto wholeActor = service::isActorKey(asked_);

	auto written = 0u;
	for (const auto& live : _sections) {
		if (live.section.expired() || live.target == nullptr) {
			continue;
		}

		/* The sections follow the subject a tick later, one may still write to the subject before. */
		const auto own = live.target->key();
		if (service::sameSubject(asked_, wholeActor ? service::actorKeyOf(own) : own)) {
			written += live.target->resetAll();
		}
	}
	return written;
}

void SectionRegistry::setSearching(const bool searching_) {
	_searching = searching_;
	if (not _searching) {
		forEach([this](ref<LiveSection> live_) { applyFolds(live_); });
	}
}

bool SectionRegistry::isSearching() const noexcept {
	return _searching;
}

void SectionRegistry::applyFolds(ref<const LiveSection> live_) const {
	if (const auto section = live_.section.lock(); section != nullptr) {
		section->setCollapsed(_folds.isCollapsed(*live_.key, false));
	}

	applyAdvancedFold(live_);
}

void SectionRegistry::applyAdvancedFold(ref<const LiveSection> live_) const {
	if (const auto advanced = live_.advanced.lock(); advanced != nullptr) {
		advanced->setCollapsed(_folds.isCollapsed(advancedKeyOf(*live_.key), true));
	}
}

void SectionRegistry::forEach(FnRef<void(ref<LiveSection>)> visit_) {
	for (auto& live : _sections) {
		if (not live.section.expired()) {
			visit_(live);
		}
	}
}

bool SectionRegistry::hasTransform() const {
	return std::ranges::any_of(_sections, [](ref<const LiveSection> live_) {
		return not live_.section.expired() && service::isTransformSection(live_.key->property->section);
	});
}

ref<FoldStates> SectionRegistry::folds() noexcept {
	return _folds;
}
