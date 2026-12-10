#include "SaveAllLevels.hpp"

#include <Engine.Common/__macro.hpp>

using namespace hg::editor::scene::actions;
using namespace hg;

SaveAllLevels::SaveAllLevels(mref<Vector<Arci<engine::core::Level>>> levels_) :
	DelegateAction([] {}, [] { ::hg::todo_panic(); }) {
	_parts.reserve(levels_.size());

	for (auto& level : levels_) {
		_parts.emplace_back(Arci<SaveLevel>::create(::hg::move(level)));
	}
}

SaveAllLevels::~SaveAllLevels() = default;

void SaveAllLevels::claims(ref<Vector<ActionClaim>> out_) const {
	for (const auto& part : _parts) {
		part->claims(out_);
	}
}

ref<const Vector<Arci<SaveLevel>>> SaveAllLevels::parts() const noexcept {
	return _parts;
}

Result<void, std::runtime_error> SaveAllLevels::apply() {
	setRunning();
	auto failures = String {};
	for (const auto& part : _parts) {
		auto result = part->apply();
		if (not result.has_value()) {
			failures += (failures.empty() ? "" : "; ");
			failures += result.error().what();
		}
	}
	setFinished();

	if (not failures.empty()) {
		return Unexpected { std::runtime_error { failures } };
	}

	return Expected<void> {};
}

Result<void, std::runtime_error> SaveAllLevels::revoke() {
	return Expected<void> {};
}
