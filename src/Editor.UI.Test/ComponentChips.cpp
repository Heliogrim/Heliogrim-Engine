#include "pch.h"

/**/

#include <Editor.UI/Widget/ClickChip.hpp>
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
			auto result = std::vector<sptr<eui::ClickChip>> {};
			collect(controller->getView().main, result);
			std::erase_if(result, [](const auto& chip_) { return chip_->label() == "Add"; });
			return result;
		}

		[[nodiscard]] sptr<eui::ClickChip> addChip() const {
			auto result = std::vector<sptr<eui::ClickChip>> {};
			collect(controller->getView().main, result);
			return result.empty() ? nullptr : result.back();
		}

		static void collect(ref<const sptr<Widget>> root_, ref<std::vector<sptr<eui::ClickChip>>> into_) {
			if (auto chip = Cast<eui::ClickChip>(root_); chip != nullptr) {
				into_.push_back(std::move(chip));
				return;
			}

			for (const auto& child : *root_->children()) {
				collect(child, into_);
			}
		}

		[[nodiscard]] static bool isOn(ref<const sptr<eui::ClickChip>> chip_) {
			return static_cast<bool>(chip_->styleStates() & InteractiveStateFlagBits::eSelected);
		}

		void click(ref<const sptr<Widget>> widget_) {
			clickAt(*host, middleOf(widget_));
			settle();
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
}
