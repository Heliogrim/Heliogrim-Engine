#include "PanelRegistry.hpp"

import std;

using namespace hg::editor::ui;
using namespace hg;

void PanelRegistry::add(mref<PanelKind> kind_) {
	::hg::assertd(not find(kind_.id).has_value());
	_kinds.emplace_back(make_uptr<PanelKind>(::hg::move(kind_)));
}

Opt<ref<const PanelKind>> PanelRegistry::find(const StringView id_) const {
	const auto it = FindIf(_kinds, [&](const auto& kind_) { return kind_->id == id_; });
	return it != _kinds.end() ? Some<const PanelKind>(**it) : None;
}

Vector<nmpt<const PanelKind>> PanelRegistry::toolPanels() const {
	auto tools = Vector<nmpt<const PanelKind>> {};
	for (const auto& kind : _kinds) {
		if (kind->tool) { tools.emplace_back(nmpt<const PanelKind> { kind.get() }); }
	}

	return tools;
}

bool PanelRegistry::canTearOut(const StringView id_) const {
	const auto kind = find(id_);
	return kind.has_value() && not kind->rendersScene;
}
