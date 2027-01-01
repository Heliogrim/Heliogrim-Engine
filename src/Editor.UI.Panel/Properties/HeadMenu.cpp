#include "HeadMenu.hpp"

#include <Editor.UI/Builder/MenuBuilder.hpp>
#include <Editor.UI.Service/Property/PropertySubject.hpp>

#include "PropertyModel.hpp"
#include "SectionRegistry.hpp"

import Engine.ACS;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void askReset(std::weak_ptr<HeadMenu> state_, ref<const sptr<Widget>> button_);
}

void editor::ui::openMoreMenu(std::weak_ptr<HeadMenu> state_, ref<const sptr<Widget>> button_) {

	const auto state = state_.lock();
	if (state == nullptr) {
		return;
	}

	auto builder = MenuBuilder {};
	auto expand = builder.addItem("expand");
	expand.setTitle("Expand all");
	expand.setAction([sections = state->sections]() {
		if (const auto held = sections.lock(); held != nullptr) {
			held->setAllCollapsed(false);
		}
		return true;
	});
	auto collapse = builder.addItem("collapse");
	collapse.setTitle("Collapse all");
	collapse.setAction([sections = state->sections]() {
		if (const auto held = sections.lock(); held != nullptr) {
			held->setAllCollapsed(true);
		}
		return true;
	});
	collapse.setSpacer(false, true);
	auto reset = builder.addItem("reset");
	reset.setTitle("Reset all");
	reset.setDestructive(true);
	reset.setAction([state_, button = wptr<Widget> { button_ }]() {
		if (const auto held = button.lock(); held != nullptr) {
			askReset(state_, held);
		}
		return true;
	});

	const auto& manager = WindowManager::get();
	const auto window = Cast<Window>(button_->root());
	if (manager == nullptr || window == nullptr) {
		return;
	}

	state->menu = manager->openPopup(
		window,
		builder.construct(),
		anchorOf(*button_, PopupSide::eBelow, PopupAlign::eEnd),
		button_,
		None,
		[state_]() {
			if (const auto held = state_.lock(); held != nullptr) {
				held->menu = None;
			}
		}
	);
}

/**/

namespace {
	void askReset(std::weak_ptr<HeadMenu> state_, ref<const sptr<Widget>> button_) {
		const auto state = state_.lock();
		if (state == nullptr || state->dialog.has_value()) {
			return;
		}

		const auto model = state->model.lock();
		const auto sections = state->sections.lock();
		const auto panel = state->panel.lock();
		if (model == nullptr || sections == nullptr || panel == nullptr) {
			return;
		}

		const auto& manager = WindowManager::get();
		const auto window = Cast<Window>(button_->root());
		if (manager == nullptr || window == nullptr) {
			return;
		}

		/* The dialog gives the focus back to what had it. */
		manager->focus(window, button_);
		/* The focus leaving ends an edit already; this holds for a field which does not end on blur. */
		settleEdits(panel);

		auto asked = engine::acs::ComponentKey {};
		if (not model->shown().read(asked)) {
			return;
		}

		/* Empty once the actor is gone and the panel has not followed; such a question names nothing. */
		const auto name = model->shownName();
		if (name.empty()) {
			return;
		}

		const auto text = std::format(
			"Every property of \"{}\" that has a default returns to it{}. This cannot be undone.",
			std::string_view { name },
			sections->isSearching()
				? sections->hasTransform() ? ", including its transform and those the search hides" :
					", including those the search hides"
				: sections->hasTransform() ? ", including its transform" : ""
		);
		auto spec = uikit::confirmDialog("Reset all?", StringView { text }, "Reset all", true);
		spec.defaultButton = spec.cancelButton;

		state->dialog = uikit::showDialog(*manager, window, ::hg::move(spec), [state_, asked](const u32 choice_) {
			const auto held = state_.lock();
			if (held == nullptr) {
				return;
			}

			held->dialog = None;

			const auto model = held->model.lock();
			const auto sections = held->sections.lock();
			auto shown = engine::acs::ComponentKey {};
			/* Refused without a word when the panel shows something else by now. */
			if (choice_ == 1u && model != nullptr && sections != nullptr && model->shown().read(shown) &&
				service::sameSubject(asked, shown)) {
				static_cast<void>(sections->resetAll(asked));
			}
		});
	}
}
