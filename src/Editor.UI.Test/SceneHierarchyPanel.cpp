#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>
#include <Heliogrim.Test/SpawnEngine.hpp>
#include <Heliogrim.Test/TestSupport.hpp>

#include "FieldHost.hpp"
#include "PanelTestKit.hpp"
#include "WidgetLookup.hpp"

import Editor.UI;
import Editor.UI.Main;
import Editor.UI.Panel;
import Editor.UI.Service;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Input;
import Engine.Level;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Scene;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine;
using namespace hg;

namespace eui = ::hg::editor::ui;
namespace service = ::hg::editor::ui::service;

namespace hg::test {
	namespace {
		template <class Ty_>
		void collectWidgets(ref<const sptr<Widget>> root_, std::vector<sptr<Ty_>>& out_);

		[[nodiscard]] sptr<Widget> findText(ref<const sptr<Widget>> root_, std::string_view text_);

		/**/

		[[nodiscard]] math::ivec2 middleOf(ref<const sptr<Widget>> widget_);
	}

	class SceneHierarchyPanel :
		public ::testing::Test {
	protected:
		inline static uptr<HeliogrimApi::test_engine::SpawnEngine> _engine;

		static void SetUpTestSuite() {
			_engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
		}

		static void TearDownTestSuite() {
			_engine.reset();
		}

		eui::EditorUiModel model;
		decltype(core::make_root_like_level()) level = core::make_root_like_level();

	protected:
		bool busy = false;
		/* The level key the claim refuses, every claimed key is recorded. */
		std::uintptr_t refused = 0u;
		std::vector<std::uintptr_t> claimed;

	protected:
		uptr<eui::SceneHierarchyController> controller;
		std::optional<FieldHost> host;

	protected:
		void SetUp() override {
			TestWindowManager::install();
			model.scene.instance.set(nmpt<core::Level> { level.get() });
			claimed.reserve(256u);
			showPanel(
				[this](std::uintptr_t key_, FnRef<void()> read_) {
					claimed.push_back(key_);
					if (busy || key_ == refused) {
						return false;
					}

					read_();
					return true;
				}
			);
		}

		void TearDown() override {
			host.reset();
			controller.reset();
			WindowManager::destroy();
		}

	protected:
		void showPanel(eui::SceneHierarchyClaim claim_) {
			host.reset();
			controller = eui::makeSceneHierarchy({ .editorUiModel = model, .claim = std::move(claim_) });
			host.emplace();
			host->show(controller->getView().main);
		}

		[[nodiscard]] static std::uintptr_t claimKey(ref<const decltype(core::make_root_like_level())> level_) {
			return reinterpret_cast<std::uintptr_t>(level_.get());
		}

		void settle() {
			host->tick(std::chrono::milliseconds { 300 });
			host->tick();
			host->reflow();
		}

	protected:
		template <class... Components_>
		ptr<Actor> add(ref<const String> label_) {
			auto* const actor = level->addActor(spawnActor<Components_...>());
			actor->setLabel({ .text = label_ });
			return actor;
		}

		static ptr<HierarchyComponent> addChild(ptr<Actor> actor_, ref<const String> label_) {
			auto* const child = std::addressof(
				actor_->addComponent<HierarchyComponent>({ .parent = Some(*actor_->getRootComponent()) }).value()
			);
			child->setLabel({ .text = label_ });
			return child;
		}

	protected:
		[[nodiscard]] std::vector<sptr<reflow::TreeItem>> rows() {
			auto out = std::vector<sptr<reflow::TreeItem>> {};
			/* Each list child is the menu provider around a row, TreeItem has no meta class of its own to cast to. */
			for (const auto& child : *controller->getView().list->children()) {
				out.push_back(std::static_pointer_cast<reflow::TreeItem>(*child->children()->begin()));
			}
			return out;
		}

		[[nodiscard]] static std::string labelOf(ref<const sptr<reflow::TreeItem>> row_) {
			auto texts = std::vector<sptr<uikit::Text>> {};
			collectWidgets(sptr<Widget> { row_ }, texts);
			return texts.empty() ? std::string {} : std::string { texts.front()->getText() };
		}

		[[nodiscard]] std::vector<std::string> labels() {
			auto out = std::vector<std::string> {};
			for (const auto& row : rows()) {
				out.push_back(labelOf(row));
			}
			return out;
		}

		[[nodiscard]] sptr<reflow::TreeItem> row(std::string_view label_) {
			for (const auto& entry : rows()) {
				if (labelOf(entry) == label_) {
					return entry;
				}
			}
			return nullptr;
		}

		/* The row below the one of the actor `first`. */
		[[nodiscard]] std::size_t rootIndex() {
			const auto all = labels();
			return static_cast<std::size_t>(std::ranges::find(all, "first") - all.begin()) + 1u;
		}

		[[nodiscard]] std::string selectedLabel() {
			auto result = std::string {};
			for (const auto& entry : rows()) {
				if (entry->isSelected()) {
					result += labelOf(entry);
				}
			}
			return result;
		}

	protected:
		static void clickAt(FieldHost& host_, const math::ivec2 at_, const u32 button_ = 1u) {
			const auto& manager = WindowManager::get();
			manager->registerWindow(host_.window);
			manager->route(host_.window, engine::input::event::MouseButtonEvent { at_, button_, true, 0u });
			manager->route(host_.window, engine::input::event::MouseButtonEvent { at_, button_, false, 0u });
			manager->unregisterWindow(host_.window.get());
		}

		void click(std::string_view label_) {
			const auto target = row(label_);
			ASSERT_NE(target, nullptr);
			clickAt(*host, middleOf(target));
			settle();
		}

		void press(const decltype(engine::input::key::up) key_) {
			const auto& manager = WindowManager::get();
			manager->registerWindow(host->window);
			manager->route(host->window, engine::input::event::KeyboardEvent { key_, true, 0u });
			manager->unregisterWindow(host->window.get());
			settle();
		}

	protected:
		/* The menu the provider around the row builds, empty when the row leaves it to the scene. */
		[[nodiscard]] EventResponse openRowMenu(std::string_view label_, eui::MenuBuilder& builder_) {
			const auto target = row(label_);
			if (target == nullptr) {
				return EventResponse::eUnhandled;
			}

			const auto provider = Cast<eui::ContextMenuProvider>(target->parent());
			return provider->invokeOnContextMenu(ContextMenuEvent { builder_ });
		}

		/* Opens the context menu of the row and clicks the item at the end of the path, `between_` runs while the menu is open. */
		void pick(std::string_view label_, const std::vector<std::string_view>& path_, const std::function<void()>& between_ = {}) {
			auto builder = eui::MenuBuilder {};
			ASSERT_EQ(openRowMenu(label_, builder), EventResponse::eHandled);
			const auto menu = builder.construct();

			auto menuHost = FieldHost {};
			menuHost.show(menu);
			const sptr<Widget> window = menuHost.window;
			for (auto i = std::size_t { 0u }; i + 1u < path_.size(); ++i) {
				auto widget = findText(window, path_[i]);
				while (widget != nullptr && Cast<eui::MenuItem>(widget) == nullptr) {
					widget = widget->parent();
				}
				ASSERT_NE(widget, nullptr) << path_[i];
				Cast<eui::MenuItem>(widget)->invokeOnSelected(true);
				menuHost.reflow();
			}

			const auto item = findText(window, path_.back());
			ASSERT_NE(item, nullptr);
			const auto at = middleOf(item);
			const auto hit = WindowManager::get()->hitPath(menuHost.window, math::vec2 { at });
			ASSERT_NE(std::ranges::find(hit, item), hit.end()) << "the item is covered";
			if (between_) {
				between_();
			}
			clickAt(menuHost, at);
		}

		void remove(std::string_view label_, const std::function<void()>& between_ = {}) {
			pick(label_, { "Remove" }, between_);
		}
	};

	TEST_F(SceneHierarchyPanel, ShowsActorsAfterAPoll) {
		std::ignore = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();

		EXPECT_EQ(labels().size(), 2u);
		EXPECT_NE(row("first"), nullptr);
		EXPECT_NE(row("second"), nullptr);
		ASSERT_FALSE(claimed.empty());
		for (const auto key : claimed) {
			EXPECT_EQ(key, claimKey(level));
		}
	}

	TEST_F(SceneHierarchyPanel, SpawnKeepsExpansionSelectionAndRowWidgets) {
		auto* const first = add<HierarchyComponent>("first");
		std::ignore = addChild(first, "child");
		settle();
		click("first");
		/* Opens the actor, moves to its root component and opens that. */
		press(engine::input::key::right);
		press(engine::input::key::right);
		press(engine::input::key::right);
		ASSERT_NE(row("child"), nullptr);
		const auto firstRow = row("first");
		const auto childRow = row("child");

		std::ignore = add<HierarchyComponent>("second");
		settle();

		EXPECT_EQ(labels().size(), 4u);
		EXPECT_EQ(row("first"), firstRow);
		EXPECT_EQ(row("child"), childRow);
		EXPECT_EQ(selectedLabel(), labelOf(rows().at(rootIndex())));
	}

	TEST_F(SceneHierarchyPanel, RenameChangesTheLabelInPlace) {
		auto* const actor = add<HierarchyComponent>("before");
		settle();
		const auto widget = row("before");

		actor->setLabel({ .text = "after" });
		settle();

		EXPECT_EQ(row("after"), widget);
		EXPECT_EQ(labels().size(), 1u);
	}

	TEST_F(SceneHierarchyPanel, ArrowKeysExpandCollapseAndMove) {
		auto* const first = add<HierarchyComponent>("first");
		std::ignore = addChild(first, "child");
		auto* const second = add<HierarchyComponent>("second");
		settle();
		click("first");
		ASSERT_EQ(labels().size(), 2u);

		press(engine::input::key::right);
		/* The actor row, its root component and the other actor. */
		ASSERT_EQ(labels().size(), 3u);
		EXPECT_EQ(selectedLabel(), "first");
		const auto root = labels().at(rootIndex());

		press(engine::input::key::right);
		EXPECT_EQ(selectedLabel(), root);
		press(engine::input::key::up);
		EXPECT_EQ(selectedLabel(), "first");
		press(engine::input::key::down);
		EXPECT_EQ(selectedLabel(), root);
		press(engine::input::key::right);
		ASSERT_EQ(labels().size(), 4u);
		EXPECT_EQ(selectedLabel(), root);
		press(engine::input::key::right);
		EXPECT_EQ(selectedLabel(), "child");
		/* A leaf has nothing to open, the key moves on to the next row. */
		press(engine::input::key::right);
		EXPECT_EQ(selectedLabel(), "second");
		press(engine::input::key::up);
		EXPECT_EQ(selectedLabel(), "child");
		press(engine::input::key::left);
		EXPECT_EQ(selectedLabel(), root);
		press(engine::input::key::left);
		EXPECT_EQ(labels().size(), 3u);
		press(engine::input::key::left);
		EXPECT_EQ(selectedLabel(), "first");
		press(engine::input::key::left);
		EXPECT_EQ(labels().size(), 2u);
		EXPECT_EQ(selectedLabel(), "first");

		/* The first row has nothing above it and no root row before it. */
		press(engine::input::key::up);
		EXPECT_EQ(selectedLabel(), "first");
		press(engine::input::key::left);
		EXPECT_EQ(selectedLabel(), "first");

		model.scene.selected.set({});
		settle();
		press(engine::input::key::down);
		EXPECT_EQ(selectedLabel(), "second");
		press(engine::input::key::down);
		EXPECT_EQ(selectedLabel(), "second");
		/* A closed root row moves to the root row before it. */
		press(engine::input::key::left);
		EXPECT_EQ(selectedLabel(), "first");

		ASSERT_TRUE(level->destroyActor(first));
		ASSERT_TRUE(level->destroyActor(second));
		settle();
		ASSERT_TRUE(labels().empty());
		model.scene.selected.set({});
		for (const auto key : { engine::input::key::up, engine::input::key::down, engine::input::key::left, engine::input::key::right }) {
			press(key);
		}
		EXPECT_TRUE(service::sameSubject(model.scene.selected.value(), {}));
	}

	TEST_F(SceneHierarchyPanel, ClickAndKeyDoNothingAfterTheControllerDied) {
		std::ignore = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();
		click("first");
		const auto second = middleOf(row("second"));
		const auto before = model.scene.selected.value();

		controller.reset();
		clickAt(*host, second);
		press(engine::input::key::down);

		EXPECT_TRUE(service::sameSubject(model.scene.selected.value(), before));
	}

	TEST_F(SceneHierarchyPanel, ListFillsThePanelInsetInFrontOfTheBackground) {
		std::ignore = add<HierarchyComponent>("first");
		settle();

		const sptr<Widget> list = controller->getView().list;
		const auto stack = list->parent();
		ASSERT_NE(stack, nullptr);
		ASSERT_EQ(stack->children()->size(), 2u);
		/* Children paint in order, so the first one is the background. */
		EXPECT_NE(Cast<uikit::Paint>(childOf(stack, 0u)), nullptr);
		EXPECT_EQ(childOf(stack, 1u), list);

		const auto& outer = stack->getLayoutState();
		const auto& inner = list->getLayoutState();
		EXPECT_FLOAT_EQ(outer.layoutSize.x, 320.F);
		EXPECT_FLOAT_EQ(outer.layoutOffset.y + outer.layoutSize.y, 240.F);
		EXPECT_FLOAT_EQ(inner.layoutOffset.x - outer.layoutOffset.x, 8.F);
		EXPECT_FLOAT_EQ(inner.layoutOffset.y - outer.layoutOffset.y, 8.F);
		EXPECT_FLOAT_EQ(inner.layoutSize.x, outer.layoutSize.x - 16.F);
		EXPECT_FLOAT_EQ(inner.layoutSize.y, outer.layoutSize.y - 16.F);
	}

	TEST_F(SceneHierarchyPanel, SteadyHierarchyAllocatesNothing) {
#if !defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "needs HG_ALLOC_GATE";
#else
		auto* const actor = add<HierarchyComponent>("the first actor of the steady hierarchy");
		std::ignore = addChild(actor, "the child component of the steady hierarchy");
		settle();
		click("the first actor of the steady hierarchy");
		/* Opens down to the child, the list source copies every long label each poll. */
		press(engine::input::key::right);
		press(engine::input::key::right);
		press(engine::input::key::right);
		ASSERT_NE(row("the child component of the steady hierarchy"), nullptr);
		for (auto i = 0; i < 4; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}

		claimed.clear();
		const auto before = allocations();
		for (auto i = 0; i < 20; ++i) {
			host->tick(std::chrono::milliseconds { 250 });
		}
		EXPECT_EQ(allocations() - before, 0u);
		/* The window holds polls, else it would measure nothing. */
		EXPECT_FALSE(claimed.empty());
#endif
	}

	/**/

	TEST_F(SceneHierarchyPanel, AnotherSceneShowsAtTheNextTick) {
		std::ignore = add<HierarchyComponent>("first");
		settle();
		const auto other = core::make_root_like_level();
		other->addActor(spawnActor<HierarchyComponent>())->setLabel({ .text = "second" });

		model.scene.instance.set(nmpt<core::Level> { other.get() });
		host->tick();
		host->reflow();

		EXPECT_EQ(labels(), std::vector<std::string> { "second" });

		model.scene.instance.set(nmpt<core::Level> { level.get() });
	}

	TEST_F(SceneHierarchyPanel, AnActorAsSceneShowsOnlyThatActor) {
		auto* const actor = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		const auto loose = spawnActor<HierarchyComponent>();
		loose.get()->setLabel({ .text = "loose" });

		claimed.clear();
		model.scene.instance.set(nmpt<Actor> { loose.get() });
		settle();
		EXPECT_EQ(labels(), std::vector<std::string> { "loose" });
		EXPECT_TRUE(claimed.empty());

		model.scene.instance.set(nmpt<Actor> { actor });
		settle();
		EXPECT_EQ(labels(), std::vector<std::string> { "first" });
		ASSERT_FALSE(claimed.empty());
		for (const auto key : claimed) {
			EXPECT_EQ(key, claimKey(level));
		}

		model.scene.instance.set(nmpt<core::Level> { level.get() });
		settle();
	}

	/**/

	TEST_F(SceneHierarchyPanel, DeleteRemovesTheRow) {
		auto* const first = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();
		const auto second = row("second");

		ASSERT_TRUE(level->destroyActor(first));
		settle();

		EXPECT_EQ(labels(), std::vector<std::string> { "second" });
		EXPECT_EQ(row("second"), second);
	}

	TEST_F(SceneHierarchyPanel, DeletedSelectedActorLeavesNothingFlagged) {
		auto* const actor = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();
		click("first");

		ASSERT_TRUE(level->destroyActor(actor));
		settle();

		EXPECT_EQ(labels(), std::vector<std::string> { "second" });
		EXPECT_EQ(selectedLabel(), "");
	}

	TEST_F(SceneHierarchyPanel, DeletingAnExpandedActorForgetsItsKey) {
		auto* const actor = add<HierarchyComponent>("first");
		settle();
		click("first");
		press(engine::input::key::right);
		const auto key = service::hierarchyKeyOf(service::keyOf(actor));
		ASSERT_TRUE(controller->getModel().isExpanded(key));

		ASSERT_TRUE(level->destroyActor(actor));
		settle();

		EXPECT_FALSE(controller->getModel().isExpanded(key));
	}

	/**/

	TEST_F(SceneHierarchyPanel, ClickSelectsTheKey) {
		auto* const actor = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();

		click("first");

		EXPECT_TRUE(service::sameSubject(model.scene.selected.value(), service::keyOf(actor)));
	}

	TEST_F(SceneHierarchyPanel, SelectionFromOutsideFlagsTheRow) {
		auto* const actor = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();

		model.scene.selected.set(service::keyOf(actor));
		settle();
		EXPECT_EQ(selectedLabel(), "first");

		model.scene.selected.set({});
		settle();
		EXPECT_EQ(selectedLabel(), "");
	}

	TEST_F(SceneHierarchyPanel, OtherButtonsAndTheSpaceBelowTheRowsKeepTheSelection) {
		std::ignore = add<HierarchyComponent>("first");
		std::ignore = add<HierarchyComponent>("second");
		settle();
		click("first");
		const auto& state = controller->getView().list->getLayoutState();
		const auto below = math::ivec2 {
			static_cast<int>(state.layoutOffset.x + state.layoutSize.x * 0.5F),
			static_cast<int>(state.layoutOffset.y + state.layoutSize.y - 2.F)
		};

		clickAt(*host, middleOf(row("second")), 2u);
		settle();
		EXPECT_EQ(selectedLabel(), "first");

		clickAt(*host, below);
		settle();
		EXPECT_EQ(selectedLabel(), "first");
	}

	/**/

	TEST_F(SceneHierarchyPanel, RemoveClearsTheSelectionOfAComponent) {
		auto* const actor = add<HierarchyComponent>("first");
		auto* const child = addChild(actor, "child");
		settle();
		model.scene.selected.set(service::keyOf(child));

		remove("first");
		settle();

		EXPECT_TRUE(labels().empty());
		EXPECT_TRUE(service::sameSubject(model.scene.selected.value(), {}));
	}

	TEST_F(SceneHierarchyPanel, ComponentRowLeavesTheMenuToTheScene) {
		auto* const actor = add<HierarchyComponent>("first");
		std::ignore = addChild(actor, "child");
		settle();
		click("first");
		press(engine::input::key::right);
		const auto root = labels().at(rootIndex());

		auto rowBuilder = eui::MenuBuilder {};
		ASSERT_EQ(openRowMenu(root, rowBuilder), EventResponse::eUnhandled);
		auto provider = row(root)->parent()->parent();
		while (provider != nullptr && Cast<eui::ContextMenuProvider>(provider) == nullptr) {
			provider = provider->parent();
		}
		ASSERT_NE(provider, nullptr);
		auto builder = eui::MenuBuilder {};
		Cast<eui::ContextMenuProvider>(provider)->invokeOnContextMenu(ContextMenuEvent { builder });
		const sptr<Widget> menu = builder.construct();

		EXPECT_NE(findText(menu, "Add to Level"), nullptr);
		EXPECT_EQ(findText(menu, "Add to Actor"), nullptr);
	}

	TEST_F(SceneHierarchyPanel, RowMenuShowsItsIcons) {
		std::ignore = add<HierarchyComponent>("first");
		settle();
		auto builder = eui::MenuBuilder {};
		ASSERT_EQ(openRowMenu("first", builder), EventResponse::eHandled);
		const sptr<Widget> menu = builder.construct();

		using Names = eui::EditorUiComponentNames;
		for (const auto [title, component] : {
			std::pair { "Rename", Names::menuIcon },
			std::pair { "Duplicate", Names::menuIcon },
			std::pair { "Remove", Names::menuIconDanger }
		}) {
			const auto item = rowOf(findText(menu, title));
			ASSERT_NE(item, nullptr) << title;
			EXPECT_NE(surfaceOf(item, component), nullptr) << title;
		}
	}

	TEST_F(SceneHierarchyPanel, MenuActionOfADeletedActorDoesNothing) {
		const std::vector<std::vector<std::string_view>> items {
			{ "Add to Actor", "Physics", "Box Shape Collision" },
			{ "Add to Actor", "Physics", "Sphere Shape Collision" },
			{ "Remove" }
		};
		std::ignore = add<HierarchyComponent>("other");

		for (const auto& path : items) {
			auto* const actor = add<HierarchyComponent>("first");
			settle();

			pick("first", path, [&] { ASSERT_TRUE(level->destroyActor(actor)); });
			settle();

			EXPECT_EQ(labels(), std::vector<std::string> { "other" }) << path.back();
		}
	}

	TEST_F(SceneHierarchyPanel, RemoveKeepsTheSelectionOfAnotherActor) {
		std::ignore = add<HierarchyComponent>("first");
		auto* const second = add<HierarchyComponent>("second");
		settle();
		model.scene.selected.set(service::keyOf(second));

		remove("first");
		settle();

		EXPECT_EQ(labels(), std::vector<std::string> { "second" });
		EXPECT_TRUE(service::sameSubject(model.scene.selected.value(), service::keyOf(second)));
	}

	/**/

	TEST_F(SceneHierarchyPanel, BusyLevelKeepsTheRows) {
		std::ignore = add<HierarchyComponent>("first");
		settle();

		busy = true;
		std::ignore = add<HierarchyComponent>("second");
		settle();
		EXPECT_EQ(labels(), std::vector<std::string> { "first" });

		busy = false;
		settle();
		EXPECT_EQ(labels().size(), 2u);
	}

	TEST_F(SceneHierarchyPanel, BusyBeforeTheFirstReadShowsNoRows) {
		std::ignore = add<HierarchyComponent>("first");
		busy = true;
		showPanel(
			[this](std::uintptr_t, FnRef<void()> read_) {
				if (busy) {
					return false;
				}

				read_();
				return true;
			}
		);
		settle();
		EXPECT_TRUE(labels().empty());

		busy = false;
		settle();
		EXPECT_EQ(labels(), std::vector<std::string> { "first" });
	}

	TEST_F(SceneHierarchyPanel, WithoutAClaimTheLevelIsReadDirectly) {
		std::ignore = add<HierarchyComponent>("first");
		showPanel({});
		settle();

		EXPECT_EQ(labels(), std::vector<std::string> { "first" });
	}

	TEST_F(SceneHierarchyPanel, UniverseListsItsLevelsAndKeepsTheRowsWhileOneRefuses) {
		const auto other = core::make_root_like_level();
		auto levels = DenseSet<Arci<core::Level>> {};
		levels.insert(clone(level));
		levels.insert(clone(other));
		const auto universe = make_uptr<core::Universe>(make_uptr<StubScene>(), ::hg::move(levels));
		std::ignore = add<HierarchyComponent>("first");
		other->addActor(spawnActor<HierarchyComponent>())->setLabel({ .text = "second" });

		model.scene.instance.set(nmpt<core::Universe> { universe.get() });
		settle();
		EXPECT_EQ(labels().size(), 2u);
		EXPECT_NE(row("first"), nullptr);
		EXPECT_NE(row("second"), nullptr);

		/* One poll claims the outer level and then the inner one. */
		claimed.clear();
		settle();
		ASSERT_GE(claimed.size(), 2u);
		EXPECT_NE(claimed[0], claimed[1]);
		for (const auto key : { claimed[0], claimed[1] }) {
			EXPECT_TRUE(key == claimKey(level) || key == claimKey(other));
		}

		refused = claimed[1];
		std::ignore = add<HierarchyComponent>("third");
		settle();
		EXPECT_EQ(labels().size(), 2u);

		refused = 0u;
		settle();
		EXPECT_EQ(labels().size(), 3u);

		model.scene.instance.set(nmpt<core::Universe> { nullptr });
		settle();
		EXPECT_TRUE(labels().empty());

		model.scene.instance.set(nmpt<core::Level> { level.get() });
	}

	/**/

	namespace {
		template <class Ty_>
		void collectWidgets(ref<const sptr<Widget>> root_, std::vector<sptr<Ty_>>& out_) {
			if (const auto match = Cast<Ty_>(root_); match != nullptr) {
				out_.push_back(match);
			}
			for (const auto& child : *root_->children()) {
				collectWidgets(child, out_);
			}
		}

		sptr<Widget> findText(ref<const sptr<Widget>> root_, const std::string_view text_) {
			auto texts = std::vector<sptr<uikit::Text>> {};
			collectWidgets(root_, texts);
			for (const auto& text : texts) {
				if (std::string_view { text->getText() } == text_) {
					return text;
				}
			}
			return nullptr;
		}

		/**/

		math::ivec2 middleOf(ref<const sptr<Widget>> widget_) {
			const auto& state = widget_->getLayoutState();
			const auto middle = state.layoutOffset + state.layoutSize * 0.5F;
			return math::ivec2 { static_cast<int>(middle.x), static_cast<int>(middle.y) };
		}
	}
}
