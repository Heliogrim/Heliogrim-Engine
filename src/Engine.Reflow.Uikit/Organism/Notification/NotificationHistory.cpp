#include "NotificationHistory.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>
#include <Engine.Reflow.Uikit/Molecule/Layout/Stack.hpp>

import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// shortcut: list metrics are constants until the theme provides notification sizes, move them there with the colours.
	constexpr float historyWidth = 320.F;
	constexpr float historyPadding = 8.F;
	constexpr float historyGap = 4.F;

	[[nodiscard]] ReflowUnit absolute(const float value_);
}

sptr<Widget> hg::engine::reflow::uikit::makeNotificationHistory(ref<EventRouter>, ref<NotificationCenter> center_) {
	center_.markRead();

	auto root = make_sptr<uikit::Stack>();
	root->setName("notification-history");
	root->set<attr::BoxLayout::minWidth>(absolute(historyWidth));
	root->set<attr::BoxLayout::maxWidth>(absolute(historyWidth));

	auto background = make_sptr<Surface>();
	background->component = UikitComponentNames::notificationHistory;
	root->addChild(std::move(background));

	auto column = make_sptr<VerticalLayout>();
	column->set<attr::BoxLayout::padding>(Padding { historyPadding });
	column->set<attr::FlexLayout::rowGap>(historyGap);
	root->addChild(column);

	// The history is oldest first.
	const auto& history = center_.history();
	for (auto it = history.rbegin(); it != history.rend(); ++it) {
		auto entry = make_sptr<VerticalLayout>();
		entry->setName("history-entry-" + std::to_string(it->id));

		auto title = make_sptr<Text>();
		title->setText(string { it->title });
		entry->addChild(std::move(title));

		auto description = make_sptr<Text>();
		description->setText(string { it->description });
		entry->addChild(std::move(description));

		if (not it->actions.empty()) {
			auto row = make_sptr<HorizontalLayout>();
			row->set<attr::FlexLayout::colGap>(historyGap);
			entry->addChild(row);

			for (auto idx = 0uz; idx < it->actions.size() && idx < 2uz; ++idx) {
				auto button = make_sptr<ActionButton>();
				button->setName("history-action-" + std::to_string(idx));
				button->addChild(makeStateSurface(UikitComponentNames::button));
				auto label = make_sptr<Text>();
				label->setText(string { it->actions[idx].label });
				button->addChild(std::move(label));
				button->onClick = it->actions[idx].run;
				row->addChild(std::move(button));
			}
		}

		column->addChild(std::move(entry));
	}

	return root;
}

/**/

namespace {
	[[nodiscard]] ReflowUnit absolute(const float value_) {
		return ReflowUnit { .type = ReflowUnitType::eAbsolute, .value = value_ };
	}
}
