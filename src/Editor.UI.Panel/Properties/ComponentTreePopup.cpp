#include "ComponentTreePopup.hpp"

#include <Editor.UI.Service/Property/PropertySubject.hpp>

#include "ComponentTree.hpp"
#include "PropertyModel.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	void focusShown(ref<const wptr<Widget>> chip_, ref<const wptr<Widget>> fallback_);
}

void editor::ui::openComponentTree(
	std::weak_ptr<ComponentTreePopup> state_,
	ref<const sptr<Widget>> chip_,
	ref<const sptr<Widget>> fallback_
) {

	const auto state = state_.lock();
	if (state == nullptr) {
		return;
	}

	if (closeComponentTree(state_)) {
		return;
	}

	const auto model = state->model.lock();
	const auto& manager = WindowManager::get();
	const auto window = Cast<Window>(chip_->root());
	auto shown = engine::acs::ComponentKey {};
	if (model == nullptr || manager == nullptr || window == nullptr || not model->shown().read(shown)) {
		return;
	}

	const auto chip = wptr<Widget> { chip_ };
	const auto fallback = wptr<Widget> { fallback_ };

	/* The popup holds the tree and the tree its handlers, so none of them holds the tree. */
	auto tree = makeComponentTree();
	tree->onPick = [state_, chip, fallback](ref<const engine::acs::ComponentKey> key_) {
		const auto held = state_.lock();
		if (held == nullptr) {
			return;
		}

		/* The key may live in the tree, which closing drops. */
		const auto picked = key_;
		::hg::discard = closeComponentTree(state_);
		focusShown(chip, fallback);

		const auto model = held->model.lock();
		const auto panel = held->panel.lock();
		if (model != nullptr && panel != nullptr) {
			model->show(picked, panel);
		}
	};
	tree->onClose = [state_]() { ::hg::discard = closeComponentTree(state_); };

	/* Owned by the tree, so it ends with the popup. */
	watch(
		*tree,
		"components",
		model->components() | combine(
			model->shown(),
			[](ref<const Vector<PropertyComponent>> components_, ref<const engine::acs::ComponentKey> key_) {
				return std::pair { components_, key_ };
			}
		),
		[state_, weak = std::weak_ptr { tree }, actor = service::actorKeyOf(shown)](
		ref<const std::pair<Vector<PropertyComponent>, engine::acs::ComponentKey>> subject_
	) {
			/* Holds the tree while it closes itself. */
			const auto tree = weak.lock();
			if (tree == nullptr) {
				return;
			}

			/* A deleted actor stays the subject, it only has no components left. */
			if (subject_.first.empty() || not service::sameSubject(actor, service::actorKeyOf(subject_.second))) {
				::hg::discard = closeComponentTree(state_);
				return;
			}

			auto items = Vector<ComponentTreeItem> {};
			for (const auto& component : subject_.first) {
				items.emplace_back(component.key, component.parent, chipLabelOf(component));
			}
			tree->setItems(::hg::move(items), subject_.second);
		}
	);

	showComponentTree(
		state_,
		::hg::move(tree),
		chip_,
		[chip, fallback]() {
			/* The focus went back to a chip which is gone by now. */
			const auto& manager = WindowManager::get();
			const auto more = chip.lock();
			if (manager == nullptr || more == nullptr || more->state().isVisible()) {
				return;
			}

			const auto window = Cast<Window>(more->root());
			if (window != nullptr && window->getFocusTarget() == more) {
				focusShown(chip, fallback);
			}
		}
	);
}

void editor::ui::showComponentTree(
	std::weak_ptr<ComponentTreePopup> state_,
	sptr<ComponentTree> tree_,
	ref<const sptr<Widget>> chip_,
	std::function<void()> onDismiss_
) {
	const auto state = state_.lock();
	const auto& manager = WindowManager::get();
	const auto window = Cast<Window>(chip_->root());
	if (state == nullptr || manager == nullptr || window == nullptr) {
		return;
	}

	state->popup = manager->openPopup(
		window,
		::hg::move(tree_),
		anchorOf(*chip_, PopupSide::eBelow, PopupAlign::eStart),
		chip_,
		None,
		[state_, onDismiss = ::hg::move(onDismiss_)]() {
			if (const auto held = state_.lock(); held != nullptr) {
				held->popup = None;
			}

			if (onDismiss) {
				onDismiss();
			}
		}
	);
}

bool editor::ui::closeComponentTree(ref<const std::weak_ptr<ComponentTreePopup>> state_) {
	const auto state = state_.lock();
	const auto& manager = WindowManager::get();
	if (state == nullptr || manager == nullptr || not state->popup.has_value()) {
		return false;
	}

	manager->closePopup(*state->popup);
	return true;
}

/**/

namespace {
	void focusShown(ref<const wptr<Widget>> chip_, ref<const wptr<Widget>> fallback_) {
		const auto chip = chip_.lock();
		const auto target = chip != nullptr && chip->state().isVisible() ? chip : fallback_.lock();
		const auto& manager = WindowManager::get();
		if (target == nullptr || manager == nullptr) {
			return;
		}

		if (const auto window = Cast<Window>(target->root()); window != nullptr) {
			manager->focus(window, target);
		}
	}
}
