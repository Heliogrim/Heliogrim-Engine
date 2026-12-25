#include "CellViewView.hpp"

#include "CellViewController.hpp"
#include "CellViewModel.hpp"

import Engine.Cell;
import Engine.Common;
import Engine.Level;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg::engine::cell;
using namespace hg;

/**/

namespace {
	[[nodiscard]] StringView stateName(const CellState state_) noexcept;

	[[nodiscard]] SharedPtr<uikit::Button> makeTextButton(String text_, std::function<void()> onClick_);
}

/**/

CellViewView::CellViewView(
	ref<CellViewController> controller_,
	SharedPtr<uikit::Card> main_,
	SharedPtr<uikit::HorizontalLayout> layers_,
	SharedPtr<uikit::Text> stats_,
	SharedPtr<uikit::VerticalLayout> cells_
) :
	main(::hg::move(main_)),
	_controller(controller_),
	_layers(::hg::move(layers_)),
	_stats(::hg::move(stats_)),
	_cells(::hg::move(cells_)) {}

void CellViewView::display(ref<const CellViewModel> model_) {

	_layers->clearChildren();
	for (const auto& layer : model_.layers()) {
		const auto marker = layer.id == model_.layer() ? "> "sv : ""sv;
		_layers->addChild(makeTextButton(std::format("{}{}", marker, layer.name), [this, id = layer.id] { _controller.onSelectLayer(id); }));
	}

	const auto inspect = model_.viewportTarget() == StreamTarget::eLoaded;
	_layers->addChild(makeTextButton(inspect ? "Inspect: on" : "Inspect: off", [this, inspect] { _controller.onInspect(not inspect); }));
	// shortcut: manual refresh, no per-step update of the panel; subscribe to a cell streaming step event once the shell routes one (G-W43.6)
	_layers->addChild(makeTextButton("Refresh", [this] { _controller.onRefresh(); }));

	/**/

	const auto budgets = model_.budgets();
	if (const auto stats = model_.stats(); stats.has_value() && budgets.has_value()) {
		_stats->setText(
			std::format(
				"resident {} B | in flight {} / {} B | groups {} | stage {} / {} us",
				stats->residentBytes,
				stats->bytesInFlight,
				budgets->cellBytesInFlight,
				stats->groupsThisStep,
				std::chrono::duration_cast<std::chrono::microseconds>(stats->stageTime).count(),
				std::chrono::duration_cast<std::chrono::microseconds>(budgets->activationBudget).count()
			)
		);

	} else {
		_stats->setText("No cell streaming");
	}

	/**/

	// shortcut: a list with the state as text, no X/Z grid by state colour and no streaming sources; draw them with the world overlay (G-W43.5 overlay)
	// shortcut: no save-cell or partition-level action; add them with Task 14 (save cell) and Task 15 (partition level)
	_cells->clearChildren();
	const auto leafSize = model_.leafSize();
	for (const auto& row : model_.rows()) {
		auto line = make_sptr<uikit::HorizontalLayout>();

		auto text = make_sptr<uikit::Text>();
		text->setText(
			std::format(
				"[{}, {}] at ({:.0f}, {:.0f}) {}{}{}{} | level {}-{} | {} members",
				row.key.coord.x,
				row.key.coord.z,
				row.key.coord.x * leafSize,
				row.key.coord.z * leafSize,
				stateName(row.state),
				(row.flags & CellFlag::ePinned) ? " pinned"sv : ""sv,
				(row.flags & CellFlag::eFailed) ? " failed"sv : ""sv,
				row.dirty ? " dirty"sv : ""sv,
				row.level.pre,
				row.level.post,
				row.members
			)
		);
		line->addChild(::hg::move(text));

		const auto key = row.key;
		if ((row.flags & CellFlag::ePinned)) {
			line->addChild(makeTextButton("Unpin", [this, key] { _controller.onUnpin(key); }));

		} else {
			line->addChild(makeTextButton("Pin", [this, key] { _controller.onPin(key); }));
		}

		_cells->addChild(::hg::move(line));
	}
}

UniquePtr<CellViewView> editor::ui::makeCellViewView(ref<CellViewController> controller_) {

	auto layers = make_sptr<uikit::HorizontalLayout>();
	auto stats = make_sptr<uikit::Text>();
	auto cells = make_sptr<uikit::VerticalLayout>();

	cells->set<attr::BoxLayout::widthGrow>(1.F);

	auto wrapper = make_sptr<uikit::VerticalLayout>();
	wrapper->set<attr::BoxLayout::widthGrow>(1.F);
	wrapper->set<attr::BoxLayout::heightGrow>(1.F);
	wrapper->set<attr::BoxLayout::padding>(Padding { 8.F });

	wrapper->addChild(clone(layers));
	wrapper->addChild(clone(stats));
	wrapper->addChild(clone(cells));

	// The island already draws the frame, so the card is a bare host without the themed background.
	auto card = make_sptr<uikit::Card>();
	card->addChild(::hg::move(wrapper));

	return make_uptr<CellViewView>(controller_, ::hg::move(card), ::hg::move(layers), ::hg::move(stats), ::hg::move(cells));
}

/**/

namespace {
	[[nodiscard]] StringView stateName(const CellState state_) noexcept {
		switch (state_) {
			case CellState::eUnloaded: return "Unloaded"sv;
			case CellState::eRequested: return "Requested"sv;
			case CellState::eLoading: return "Loading"sv;
			case CellState::eLoadedInactive: return "Loaded"sv;
			case CellState::eActivating: return "Activating"sv;
			case CellState::eActive: return "Active"sv;
			case CellState::eDeactivating: return "Deactivating"sv;
			case CellState::eUnloading: return "Unloading"sv;
			default: return "?"sv;
		}
	}

	[[nodiscard]] SharedPtr<uikit::Button> makeTextButton(String text_, std::function<void()> onClick_) {
		auto text = make_sptr<uikit::Text>();
		text->setText(::hg::move(text_));
		auto button = uikit::makeButton(uikit::TextButtonCreateOptions { .component = uikit::UikitComponentNames::ghostButton, .text = ::hg::move(text) });
		::hg::discard = button->onClick(
			[fn = ::hg::move(onClick_)]([[maybe_unused]] const auto&) {
				fn();
				return EventResponse::eHandled;
			}
		);
		return button;
	}
}
