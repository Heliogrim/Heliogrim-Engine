#include "pch.h"

/**/

#include <Editor.UI/Widget/ClickChip.hpp>
#include <Editor.UI.Panel/Properties/ComponentTree.hpp>
#include <Editor.UI.Panel/Properties/ComponentTreePopup.hpp>
#include <Editor.UI.Panel/Properties/PropertyComponent.hpp>
#include <Engine.Common/__macro.hpp>

#include "PanelTestKit.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Heliogrim.Actors;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	class ComponentChips :
		public PropertyPanel {
	protected:
		/* A root and two components of one type. */
		std::optional<ActorPair<HierarchyComponent>> pair;

		void SetUp() override {
			PropertyPanel::SetUp();
			pair.emplace(spawnPair<HierarchyComponent>());
		}

		void TearDown() override {
			pair.reset();
			PropertyPanel::TearDown();
		}

		/* A poll, then the watches. */
		void settle() {
			host->tick(std::chrono::milliseconds { 250 });
			host->tick();
			host->tick();
			host->reflow();
		}

		void show(ref<const VolatileActor<>> actor_) {
			select(actor_);
			settle();
		}

		/* The chips of the row in order: the actor, the components, then "+N". */
		[[nodiscard]] std::vector<sptr<eui::ClickChip>> chips() const {
			return chipsOf(controller->getView().main);
		}

		[[nodiscard]] sptr<eui::ClickChip> addChip() const {
			const auto result = allOf<eui::ClickChip>(controller->getView().main);
			return result.empty() ? nullptr : result.back();
		}

		[[nodiscard]] static bool isOn(ref<const sptr<eui::ClickChip>> chip_) {
			return static_cast<bool>(chip_->styleStates() & InteractiveStateFlagBits::eSelected);
		}

		void click(ref<const sptr<Widget>> widget_) {
			clickAt(*host, middleOf(widget_));
			settle();
		}

		/* The chips of the pair with the second component folded, in a themed window which stays registered. */
		[[nodiscard]] std::vector<sptr<eui::ClickChip>> showFolded() {
			showRegistered(1200.F);

			pair->first->setLabel(ComponentLabel { .text = "Alpha" });
			pair->second->setLabel(ComponentLabel { .text = "Beta" });
			show(pair->actor);

			/* Wider than the row, it can only fold. */
			auto result = chips();
			result[3]->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 500.F });
			settle();
			return result;
		}

		void press(ref<const sptr<Widget>> widget_) {
			pressAt(*host, middleOf(widget_));
			settle();
		}

		[[nodiscard]] bool treeOpen() const {
			return WindowManager::get()->hasOpenPopup(host->window.get());
		}

		/* The open tree. Not to be held over the death of the popup. */
		[[nodiscard]] sptr<Widget> openTree() const {
			const auto search = [](const auto& self_, ref<const sptr<Widget>> root_) -> sptr<Widget> {
				if (Cast<eui::ComponentTree>(root_) != nullptr) {
					return root_;
				}

				for (const auto& child : *root_->children()) {
					if (auto found = self_(self_, child); found != nullptr) {
						return found;
					}
				}
				return nullptr;
			};
			return treeOpen() ? search(search, host->window->layers().back()->host.lock()) : nullptr;
		}

		void expectInsideWindow(ref<const sptr<Widget>> widget_) const {
			ASSERT_NE(widget_, nullptr);
			const auto& state = widget_->getLayoutState();
			const auto size = host->window->getClientSize();
			EXPECT_GT(state.layoutSize.x, 0.F);
			EXPECT_GT(state.layoutSize.y, 0.F);
			EXPECT_GE(state.layoutOffset.x, 0.F);
			EXPECT_GE(state.layoutOffset.y, 0.F);
			EXPECT_LE(state.layoutOffset.x + state.layoutSize.x, size.x);
			EXPECT_LE(state.layoutOffset.y + state.layoutSize.y, size.y);
		}

		/* The text of the open tree's row, null without one. Not to be held over the death of the popup. */
		[[nodiscard]] sptr<Widget> treeRow(ref<const String> label_) const {
			return treeOpen() ? findText(host->window->layers().back()->host.lock(), label_) : nullptr;
		}
	};

	TEST_F(ComponentChips, LabelsNameAndType) {
		auto component = eui::PropertyComponent { .type = "Point Light", .name = "Lamp", .number = 0u };
		EXPECT_EQ(eui::chipLabelOf(component), "Lamp \u00B7 Point Light");
		component.name = String {};
		EXPECT_EQ(eui::chipLabelOf(component), "Point Light");
		component.number = 2u;
		EXPECT_EQ(eui::chipLabelOf(component), "Point Light 2");
		component = { .type = "Point Light", .name = "Point Light", .number = 0u };
		EXPECT_EQ(eui::chipLabelOf(component), "Point Light");
	}

	TEST_F(ComponentChips, EqualComponentsAreNumbered) {
		::hg::discard = pair->actor->addComponent<HierarchyComponent>();
		::hg::discard = pair->actor->addComponent<HierarchyComponent>();
		const auto all = showFolded();

		ASSERT_EQ(all.size(), 7uz);
		EXPECT_EQ(all[1]->label(), "Hierarchy");
		EXPECT_EQ(all[4]->label(), "Hierarchy 2");
		EXPECT_EQ(all[5]->label(), "Hierarchy 3");

		press(all.back());
		EXPECT_NE(treeRow("Hierarchy 2"), nullptr);
		EXPECT_NE(treeRow("Hierarchy 3"), nullptr);
	}

	TEST_F(ComponentChips, NestedComponentStandsBelowItsParent) {
		auto& hand = pair->actor->addComponent<HierarchyComponent>(
			{ .parent = Some<ref<HierarchyComponent>>(*pair->first) }
		).value();
		hand.setLabel(ComponentLabel { .text = "Hand" });
		const auto all = showFolded();
		press(all.back());

		const auto parent = treeRow("Alpha \u00B7 Hierarchy");
		const auto child = treeRow("Hand \u00B7 Hierarchy");
		ASSERT_NE(parent, nullptr);
		ASSERT_NE(child, nullptr);
		EXPECT_GT(child->getLayoutState().layoutOffset.y, parent->getLayoutState().layoutOffset.y);
		EXPECT_GT(child->getLayoutState().layoutOffset.x, parent->getLayoutState().layoutOffset.x);
	}

	TEST_F(ComponentChips, ClickShowsOnlyThatComponent) {
		show(pair->actor);
		const auto whole = sections().size();
		const auto headBefore = head();
		const auto selected = model.scene.selected.value();
		ASSERT_EQ(chips().size(), 5uz);
		EXPECT_TRUE(isOn(chips()[0]));

		click(chips()[2]);
		EXPECT_LT(sections().size(), whole);
		EXPECT_TRUE(isOn(chips()[2]));
		EXPECT_FALSE(isOn(chips()[0]));
		EXPECT_EQ(head(), headBefore);
		EXPECT_TRUE(eui::service::sameSubject(model.scene.selected.value(), selected));
	}

	TEST_F(ComponentChips, ActorChipShowsAllAgain) {
		show(pair->actor);
		const auto whole = titles();
		click(chips()[2]);
		click(chips()[0]);
		EXPECT_EQ(titles(), whole);
		EXPECT_TRUE(isOn(chips()[0]));
		EXPECT_FALSE(isOn(chips()[2]));
	}

	TEST_F(ComponentChips, WorksWhileLocked) {
		show(pair->actor);
		auto other = spawnActor<HierarchyComponent>();
		controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
		show(other);
		const auto whole = sections().size();

		click(chips()[2]);
		ASSERT_EQ(chips().size(), 5uz);
		EXPECT_LT(sections().size(), whole);
		EXPECT_TRUE(isOn(chips()[2]));
	}

	TEST_F(ComponentChips, SelectedComponentIsOn) {
		pair->actor->setLabel(ActorLabel { .text = "Lamp" });
		model.scene.selected.set(eui::service::keyOf(nmpt<const HierarchyComponent> { pair->first }));
		settle();

		EXPECT_EQ(head().first, "Lamp");
		ASSERT_EQ(chips().size(), 5uz);
		EXPECT_EQ(chips()[0]->label(), "Lamp");
		EXPECT_TRUE(isOn(chips()[2]));
		EXPECT_FALSE(isOn(chips()[0]));
	}

	TEST_F(ComponentChips, SelectionWinsAfterAClick) {
		show(pair->actor);
		click(chips()[2]);
		auto other = spawnActor<HierarchyComponent>();
		show(other);

		ASSERT_EQ(chips().size(), 3uz);
		EXPECT_TRUE(isOn(chips()[0]));
	}

	TEST_F(ComponentChips, NoRowWithoutASubject) {
		settle();
		EXPECT_TRUE(chips().empty());
	}

	TEST_F(ComponentChips, RemovedChipDoesNotKeepTheFocus) {
		show(pair->actor);
		const auto before = chips();
		WindowManager::get()->focus(host->window, before[3]);

		pair->actor->destroyComponent(*pair->second);
		settle();

		ASSERT_EQ(chips().size(), 4uz);
		EXPECT_EQ(chips()[2], before[2]);
		EXPECT_EQ(host->window->getFocusTarget(), chips()[0]);
	}

	TEST_F(ComponentChips, KeptChipKeepsWidgetAndFocus) {
		show(pair->actor);
		const auto kept = chips()[2];
		WindowManager::get()->focus(host->window, kept);

		::hg::discard = pair->actor->addComponent<HierarchyComponent>();
		settle();

		ASSERT_EQ(chips().size(), 6uz);
		EXPECT_EQ(chips()[2], kept);
		EXPECT_EQ(host->window->getFocusTarget(), kept);
	}

	TEST_F(ComponentChips, SteadyRowAllocatesNothing) {
		#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
		#endif

		/* Names too long for a small string. */
		pair->first->setLabel(ComponentLabel { .text = "A component with a long name" });
		show(pair->actor);
		for (auto i = 0; i < 4; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		const auto before = allocations();
		for (auto i = 0; i < 20; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}
		EXPECT_EQ(allocations() - before, 0uz);

		const auto all = showFolded();
		pair->first->setLabel(ComponentLabel { .text = "A component with a long name" });
		press(all.back());
		ASSERT_TRUE(treeOpen());
		for (auto i = 0; i < 4; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		const auto open = allocations();
		for (auto i = 0; i < 20; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}
		EXPECT_EQ(allocations() - open, 0uz);
	}

	TEST_F(ComponentChips, AddSaysWhy) {
		using namespace std::chrono_literals;
		auto tooltips = make_sptr<uikit::TooltipService>();
		controller = eui::makeProperty(
			{ .editorUiModel = model, .service = properties, .tooltips = tooltips }
		);
		showThemed();

		auto router = EventRouter {};
		router.registerWindow(host->window);
		router.addObserver(tooltips.get());
		auto now = std::chrono::steady_clock::time_point {} + 1000s;
		const auto textAtAdd = [&]() {
			const auto add = addChip();
			if (add == nullptr || add->label() != "Add" || add->isEnabled()) {
				return std::string { "no disabled add chip" };
			}

			router.route(host->window, input::event::MouseMoveEvent { middleOf(add), math::fvec2 { 0.F }, 0u, 0u });
			now += 1s;
			tooltips->tick(now);
			tooltips->tick(now + 500ms);

			auto text = std::string {};
			const auto gather = [&](const auto& self_, ref<const sptr<Widget>> root_) -> void {
				if (const auto part = Cast<uikit::Text>(root_); part != nullptr) {
					text += part->getText();
				}
				for (const auto& child : *root_->children()) {
					self_(self_, child);
				}
			};
			if (tooltips->isOpen()) {
				gather(gather, host->window->layers().back()->host.lock());
			}
			tooltips->clear();
			return text;
		};

		show(pair->actor);
		EXPECT_EQ(textAtAdd(), "Adding components is not available here yet.");

		auto& registry = *ActorModule::get()->getRegistry();
		const auto created = registry.createActors(
			&StaticGeometryActor::actorClass(),
			1uz,
			registry.acquireDomain()
		);
		auto fixed = VolatileActor<> { ptr<Actor> { created.front() } };
		show(fixed);
		EXPECT_EQ(textAtAdd(), "This kind of actor has a fixed set of components.");

		router.removeObserver(tooltips.get());
	}

	TEST_F(ComponentChips, FoldsIntoOneRow) {
		host->resize(math::vec2 { 400.F, 1200.F });
		showThemed();
		for (auto i = 0; i < 9; ++i) {
			::hg::discard = pair->actor->addComponent<HierarchyComponent>();
		}
		show(pair->actor);

		const auto all = chips();
		ASSERT_EQ(all.size(), 14uz);
		/* Text measures nothing without a font. */
		for (auto i = 1uz; i < 13uz; ++i) {
			all[i]->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 60.F });
		}
		settle();

		const auto& more = all.back();
		ASSERT_TRUE(more->state().isVisible());
		const auto shown = std::ranges::count_if(all.begin() + 1, all.end() - 1, [](const auto& chip_) {
			return chip_->state().isVisible();
		});
		EXPECT_GE(shown, 1);
		const auto hidden = 12 - shown;
		EXPECT_EQ(more->label(), String { std::format("+{} \u25BE", hidden) });

		const auto& row = more->parent()->getLayoutState();
		EXPECT_EQ(row.layoutSize.y, 22.F);
		const auto& moreState = more->getLayoutState();
		EXPECT_LE(moreState.layoutOffset.x + moreState.layoutSize.x, 400.F - 12.F);
		const auto& addState = addChip()->getLayoutState();
		EXPECT_EQ(addChip()->label(), "Add");
		EXPECT_LE(addState.layoutOffset.x + addState.layoutSize.x, 400.F - 12.F);
	}

	TEST_F(ComponentChips, HiddenShownComponentLightsMore) {
		host->resize(math::vec2 { 400.F, 1200.F });
		show(pair->actor);
		const auto all = chips();
		ASSERT_EQ(all.size(), 5uz);
		/* Wider than the row, the second component can only fold. */
		all[3]->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 500.F });
		settle();
		ASSERT_FALSE(all[3]->state().isVisible());
		EXPECT_FALSE(isOn(all.back()));

		controller->getModel().show(
			eui::service::keyOf(nmpt<const HierarchyComponent> { pair->second }),
			controller->getView().main
		);
		settle();
		EXPECT_FALSE(all[3]->state().isVisible());
		EXPECT_TRUE(isOn(all.back()));

		controller->getModel().show(
			eui::service::keyOf(nmpt<const HierarchyComponent> { pair->first }),
			controller->getView().main
		);
		settle();
		ASSERT_TRUE(all[2]->state().isVisible());
		EXPECT_FALSE(isOn(all.back()));
	}

	TEST_F(ComponentChips, PickInTheTreeShowsIt) {
		const auto all = showFolded();
		const auto whole = sections().size();

		press(all.back());
		ASSERT_TRUE(treeOpen());

		const auto& manager = WindowManager::get();
		::hg::discard = manager->route(host->window, input::event::TextInputEvent { String { "Beta" }, false });
		settle();
		::hg::discard = manager->route(host->window, input::event::KeyboardEvent { input::key::enter, true, 0u });
		settle();

		EXPECT_FALSE(treeOpen());
		EXPECT_LT(sections().size(), whole);
		EXPECT_TRUE(isOn(all.back()));
		EXPECT_EQ(host->window->getFocusTarget(), all.back());
	}

	TEST_F(ComponentChips, ClickInTheTreeShowsIt) {
		/* Two components more than the pair: the search field moved the sections down, only a lower row lies over a
		 * header. */
		pair->actor->addComponent<HierarchyComponent>().value().setLabel(ComponentLabel { .text = "Gamma" });
		pair->actor->addComponent<HierarchyComponent>().value().setLabel(ComponentLabel { .text = "Delta" });
		const auto all = showFolded();
		const auto label = String { "Delta \u00B7 Hierarchy" };
		const auto whole = sections().size();

		press(all.back());
		ASSERT_NE(treeRow(label), nullptr);
		auto below = sptr<Widget> {};
		auto at = middleOf(all.back());
		{
			/* The row and a section header below the popup share this position. */
			const auto row = treeRow(label)->parent();
			at = middleOf(row);
			for (const auto& section : sections()) {
				const auto& header = childOf(section, 0)->getLayoutState();
				const auto top = std::max(header.layoutOffset.y, row->getLayoutState().layoutOffset.y);
				const auto bottom = std::min(
					header.layoutOffset.y + header.layoutSize.y,
					row->getLayoutState().layoutOffset.y + row->getLayoutState().layoutSize.y
				);
				if (bottom - top >= 2.F) {
					below = section;
					at.y = static_cast<s32>((top + bottom) / 2.F);
					break;
				}
			}
		}
		ASSERT_NE(below, nullptr);
		ASSERT_FALSE(Cast<eui::Collapse>(below)->isCollapsed());
		pressAt(*host, at);
		settle();

		EXPECT_FALSE(treeOpen());
		EXPECT_FALSE(Cast<eui::Collapse>(below)->isCollapsed());
		EXPECT_LT(sections().size(), whole);
		/* A click which fell through to a chip would show that one. */
		EXPECT_TRUE(isOn(all.back()));
		EXPECT_EQ(host->window->getFocusTarget(), all.back());
	}

	TEST_F(ComponentChips, LongTreeScrollsInsideTheWindow) {
		for (auto i = 0; i < 56; ++i) {
			::hg::discard = pair->actor->addComponent<HierarchyComponent>();
		}
		auto& last = pair->actor->addComponent<HierarchyComponent>().value();
		last.setLabel(ComponentLabel { .text = "Omega" });
		const auto all = showFolded();
		const auto whole = sections().size();
		press(all.back());
		ASSERT_TRUE(treeOpen());

		const auto key = [&](const auto key_) {
			::hg::discard = WindowManager::get()->route(
				host->window,
				input::event::KeyboardEvent { key_, true, 0u }
			);
			settle();
		};
		/* No widget of the popup is held over its death. */
		{
			const auto tree = openTree();
			expectInsideWindow(tree);

			/* The scrolled body below the search field. */
			const auto body = childOf(childOf(childOf(childOf(tree, 0), 1), 0), 2);
			ASSERT_NE(body, nullptr);
			const auto bottomOf = [](ref<const sptr<Widget>> widget_) {
				return widget_->getLayoutState().layoutOffset.y + widget_->getLayoutState().layoutSize.y;
			};
			/* A labelled component is named with its type. */
			const auto omega = "Omega \u00B7 Hierarchy";
			ASSERT_NE(treeRow(omega), nullptr);
			/* The content is higher than the view. */
			EXPECT_GT(bottomOf(treeRow(omega)), bottomOf(body));

			/* Further than there are rows, the highlight stops at the last one. */
			for (auto i = 0; i < 70; ++i) {
				key(input::key::down);
			}

			const auto row = treeRow(omega);
			ASSERT_NE(row, nullptr);
			EXPECT_GE(row->getLayoutState().layoutOffset.y, body->getLayoutState().layoutOffset.y);
			EXPECT_LE(bottomOf(row), bottomOf(body));
		}

		key(input::key::enter);
		EXPECT_FALSE(treeOpen());
		EXPECT_LT(sections().size(), whole);
		EXPECT_EQ(titles(), (std::vector<std::string> { "Local Transform" }));
		auto shown = engine::acs::ComponentKey {};
		EXPECT_TRUE(controller->getModel().shown().read(shown));
		EXPECT_EQ(shown, eui::service::keyOf(nmpt<const HierarchyComponent> { &last }));
	}

	TEST_F(ComponentChips, TreeNearTheCornerStaysInsideTheWindow) {
		const auto all = showFolded();

		/* A small window with the row of chips at its bottom and right. */
		auto sides = make_sptr<uikit::HorizontalLayout>();
		auto left = make_sptr<uikit::Stack>();
		left->set<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, 200.F });
		left->set<attr::BoxLayout::widthShrink>(0.F);
		sides->addChild(::hg::move(left));
		auto column = make_sptr<uikit::VerticalLayout>();
		auto above = make_sptr<uikit::Stack>();
		above->set<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, 300.F });
		above->set<attr::BoxLayout::heightShrink>(0.F);
		column->addChild(::hg::move(above));
		sides->addChild(column);
		host->show(::hg::move(sides));
		column->addChild(controller->getView().main);
		host->resize(math::vec2 { 400.F, 400.F });
		host->window->setClientSize(math::vec2 { 400.F, 400.F });
		settle();

		const auto& chip = all.back()->getLayoutState();
		ASSERT_GT(chip.layoutOffset.x, 200.F);
		ASSERT_GT(chip.layoutOffset.y, 300.F);

		press(all.back());
		ASSERT_TRUE(treeOpen());
		expectInsideWindow(openTree());
	}

	TEST_F(ComponentChips, SecondClickClosesTheTree) {
		const auto all = showFolded();
		press(all.back());
		ASSERT_TRUE(treeOpen());
		press(all.back());
		EXPECT_FALSE(treeOpen());
	}

	TEST_F(ComponentChips, TreePopupOpensAndClosesOnce) {
		showRegistered(1200.F);
		const auto anchor = controller->getView().main;
		const auto state = make_sptr<eui::ComponentTreePopup>();

		// Without a state, then below a chip without a window
		eui::showComponentTree({}, eui::makeComponentTree(), anchor);
		eui::showComponentTree(state, eui::makeComponentTree(), make_sptr<reflow::uikit::VerticalLayout>());
		EXPECT_FALSE(treeOpen());
		EXPECT_FALSE(eui::closeComponentTree(state));

		eui::showComponentTree(state, eui::makeComponentTree(), anchor);
		EXPECT_TRUE(treeOpen());
		EXPECT_TRUE(eui::closeComponentTree(state));
		EXPECT_FALSE(treeOpen());
		EXPECT_FALSE(eui::closeComponentTree(state));
	}

	TEST_F(ComponentChips, TreeStaysForTheSameActor) {
		const auto all = showFolded();
		press(all.back());
		ASSERT_TRUE(treeOpen());

		model.scene.selected.set(eui::service::keyOf(nmpt<const HierarchyComponent> { pair->first }));
		settle();
		EXPECT_TRUE(treeOpen());
		controller->getModel().setLocked(true, model.scene.selected, controller->getView().main);
		settle();
		EXPECT_TRUE(treeOpen());
		controller->getModel().setLocked(false, model.scene.selected, controller->getView().main);
		settle();
		EXPECT_TRUE(treeOpen());

		auto other = spawnActor<HierarchyComponent>();
		show(other);
		EXPECT_FALSE(treeOpen());
	}

	TEST_F(ComponentChips, TreeClosesWithTheActor) {
		const auto all = showFolded();
		press(all.back());
		ASSERT_TRUE(treeOpen());

		pair->actor.reset();
		host->tick(std::chrono::milliseconds { 300 });
		settle();

		EXPECT_FALSE(treeOpen());
	}

	TEST_F(ComponentChips, TreeFollowsARemoval) {
		const auto all = showFolded();
		const auto first = all[2]->label();
		const auto second = all[3]->label();
		press(all.back());
		ASSERT_NE(treeRow(second), nullptr);

		pair->actor->destroyComponent(*pair->second);
		host->tick(std::chrono::milliseconds { 300 });
		settle();

		/* "+N" went with the component, the tree stays where it opened. */
		EXPECT_FALSE(all.back()->state().isVisible());
		ASSERT_NE(treeRow(first), nullptr);
		EXPECT_EQ(treeRow(second), nullptr);

		pair->actor->destroyComponent(*pair->first);
		const auto at = middleOf(treeRow(first));
		pressAt(*host, at);
		settle();

		EXPECT_FALSE(treeOpen());
		EXPECT_TRUE(isOn(chips()[0]));
		EXPECT_EQ(host->window->getFocusTarget(), chips()[0]);
	}

	TEST_F(ComponentChips, EscapeAfterMoreWentFocusesTheActor) {
		const auto all = showFolded();
		press(all.back());

		pair->actor->destroyComponent(*pair->second);
		host->tick(std::chrono::milliseconds { 300 });
		settle();
		::hg::discard = WindowManager::get()->route(
			host->window,
			input::event::KeyboardEvent { input::key::escape, true, 0u }
		);
		settle();

		EXPECT_FALSE(treeOpen());
		EXPECT_EQ(host->window->getFocusTarget(), chips()[0]);
	}
}
