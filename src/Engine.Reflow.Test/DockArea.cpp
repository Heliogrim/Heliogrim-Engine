#include "pch.h"

/**/

#include "RouterFixture.hpp"
#include <Engine.Reflow.Uikit/Organism/Dock/DockArea.hpp>

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import Engine.Input;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	namespace {
		[[nodiscard]] PanelId pid(const StringView key_) {
			return PanelId { "kind", String { key_ } };
		}

		struct DockAreaFixture :
			public RouterFixture {
			sptr<DockArea> area;
			Vector<string> made;
			std::map<string, sptr<Leaf>> leaves;
			bool keepLeaves = true;
			bool reuseLeaves = false;

			void build(DockTree tree_) {
				area = make_sptr<DockArea>(
					router,
					window,
					std::function<sptr<Widget>(ref<const PanelId>)> { [this](ref<const PanelId> id_) -> sptr<Widget> {
						made.push_back(id_.key);
						if (reuseLeaves) {
							if (const auto it = leaves.find(id_.key); it != leaves.end()) {
								return it->second;
							}
						}
						auto leaf = make_sptr<Leaf>("leaf" + id_.key, &log);
						leaf->focusable = true;
						if (keepLeaves) {
							leaves[id_.key] = leaf;
						}
						return leaf;
					} },
					std::function<String(ref<const PanelId>)> { [](ref<const PanelId> id_) { return String { id_.key }; } }
				);
				area->setTree(::hg::move(tree_));
				mount(area);
			}

			[[nodiscard]] static DockTree stack(std::initializer_list<StringView> keys_) {
				auto tree = DockTree {};
				for (const auto key : keys_) {
					tree.insertIntoStack(tree.root(), pid(key), None);
				}
				return tree;
			}

			/** Left stack [A], right stack [B]. */
			[[nodiscard]] static DockTree pair() {
				auto tree = stack({ "A" });
				tree.dock(tree.root(), DockSide::eRight, pid("B"));
				return tree;
			}

			void focusLeaf(const StringView key_) {
				router.focus(window, sptr<Widget> { leaves.at(String { key_ }) });
			}
		};
	}

	TEST_F(DockAreaFixture, BuildsWidgetsFromTree) {
		auto tree = stack({ "A", "B" });
		tree.dock(tree.root(), DockSide::eRight, pid("C"));
		build(::hg::move(tree));

		ASSERT_NE(area->content(pid("A")), nullptr);
		ASSERT_NE(area->content(pid("B")), nullptr);
		ASSERT_NE(area->content(pid("C")), nullptr);
		EXPECT_EQ(area->content(pid("A")), leaves.at("A"));
		EXPECT_NE(area->content(pid("A"))->root(), window);
		EXPECT_EQ(area->content(pid("C"))->root(), window);
		EXPECT_EQ(area->content(pid("B"))->root(), window);
		EXPECT_EQ(made.size(), 3uz);
		EXPECT_EQ(area->content(pid("X")), nullptr);
	}

	TEST_F(DockAreaFixture, CloseFocusesNextTab) {
		auto tree = stack({ "A", "B", "C" });
		tree.activate(pid("A"));
		build(::hg::move(tree));
		focusLeaf("A");

		area->close(pid("A"));

		EXPECT_EQ(area->content(pid("A")), nullptr);
		ASSERT_TRUE(area->focusedPanel().has_value());
		EXPECT_EQ(*area->focusedPanel(), pid("B"));
		EXPECT_EQ(window->getFocusTarget(), leaves.at("B"));
	}

	TEST_F(DockAreaFixture, CloseLastTabFocusesReplacingPanel) {
		build(pair());
		focusLeaf("A");

		area->close(pid("A"));

		ASSERT_TRUE(area->focusedPanel().has_value());
		EXPECT_EQ(*area->focusedPanel(), pid("B"));
		EXPECT_EQ(window->getFocusTarget(), leaves.at("B"));
	}

	TEST_F(DockAreaFixture, F6CyclesPanels) {
		build(pair());
		focusLeaf("A");

		key(engine::input::key::f6);
		EXPECT_EQ(area->focusedPanel().value_or(pid("-")), pid("B"));
		key(engine::input::key::f6);
		EXPECT_EQ(area->focusedPanel().value_or(pid("-")), pid("A"));
		key(engine::input::key::f6, engine::input::mod::shift);
		EXPECT_EQ(area->focusedPanel().value_or(pid("-")), pid("B"));
	}

	TEST_F(DockAreaFixture, F6LeavesTextInputUnconsumed) {
		const auto text = uikit::makeInputText();
		const auto parent = make_sptr<Container>("parent", &log);
		size(parent, 200.F);
		parent->addChild(text);
		mount(parent);
		router.focus(window, sptr<Widget> { text });
		ASSERT_TRUE(text->state().isFocus());

		key(engine::input::key::f6);

		EXPECT_EQ(filtered("key-down:parent").size(), 1uz);
	}

	TEST_F(DockAreaFixture, CtrlWRequestsCloseOfFocusedTab) {
		build(pair());
		Vector<PanelId> requested {};
		area->onCloseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };
		focusLeaf("B");

		key(engine::input::key::w, engine::input::mod::ctrl);

		EXPECT_EQ(requested, (Vector<PanelId> { pid("B") }));
		EXPECT_NE(area->content(pid("B")), nullptr);
	}

	TEST_F(DockAreaFixture, CloseWithoutHookClosesDirectly) {
		build(pair());
		focusLeaf("B");

		key(engine::input::key::w, engine::input::mod::ctrl);

		EXPECT_EQ(area->content(pid("B")), nullptr);
		EXPECT_FALSE(area->tree().stackOf(pid("B")).has_value());
	}

	TEST_F(DockAreaFixture, CtrlWAcceptsEitherCtrlKey) {
		build(pair());
		Vector<PanelId> requested {};
		area->onCloseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };
		focusLeaf("B");

		key(engine::input::key::w, 0x0040u);
		key(engine::input::key::w, 0x0080u);

		EXPECT_EQ(requested.size(), 2uz);
	}

	TEST_F(DockAreaFixture, CtrlWRequiresExactlyCtrl) {
		build(pair());
		Vector<PanelId> requested {};
		area->onCloseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };
		focusLeaf("B");

		key(engine::input::key::w, engine::input::mod::ctrl | engine::input::mod::shift);

		EXPECT_TRUE(requested.empty());
	}

	TEST_F(DockAreaFixture, RebuildKeepsFocusInsideLiveSubtree) {
		build(pair());
		focusLeaf("B");
		const auto before = window->getFocusTarget();

		area->setCollapsed(pid("A"), EdgeStrip::eLeft);

		ASSERT_NE(window->getFocusTarget(), nullptr);
		EXPECT_EQ(window->getFocusTarget()->root(), window);
		EXPECT_EQ(window->getFocusTarget(), before);
		EXPECT_EQ(area->focusedPanel().value_or(pid("-")), pid("B"));
	}

	TEST_F(DockAreaFixture, RebuildKeepsFocusOnPanelWithoutFocusableContent) {
		build(pair());
		leaves.at("B")->focusable = false;
		area->open(pid("B"), None);
		ASSERT_EQ(area->focusedPanel().value_or(pid("-")), pid("B"));

		area->setCollapsed(pid("A"), EdgeStrip::eLeft);

		ASSERT_NE(window->getFocusTarget(), nullptr);
		EXPECT_EQ(window->getFocusTarget()->root(), window);
		EXPECT_EQ(area->focusedPanel().value_or(pid("-")), pid("B"));
	}

	TEST_F(DockAreaFixture, SplitResizeWritesFractions) {
		build(pair());
		auto fired = 0;
		area->onChanged = [&] { ++fired; };

		mouse(160, 120, true);
		move(200.F, 120.F);
		mouse(200, 120, false);

		EXPECT_EQ(fired, 1);
		const auto& split = std::get<DockSplit>(*area->tree().node(area->tree().root()));
		EXPECT_GT(split.fractions[0], 0.55F);
		EXPECT_NEAR(split.fractions[0] + split.fractions[1], 1.F, 1e-4F);
	}

	TEST_F(DockAreaFixture, ChangesNotify) {
		build(pair());
		auto fired = 0;
		area->onChanged = [&] { ++fired; };

		area->open(pid("C"), None);
		EXPECT_EQ(fired, 1);
		area->close(pid("C"));
		EXPECT_EQ(fired, 2);
		area->move(pid("B"), *area->tree().stackOf(pid("A")), DockSide::eCenter);
		EXPECT_EQ(fired, 3);
		area->setCollapsed(pid("B"), EdgeStrip::eLeft);
		EXPECT_EQ(fired, 4);
	}

	TEST_F(DockAreaFixture, MoveKeepsContentWidget) {
		build(pair());
		const auto before = area->content(pid("B"));

		area->move(pid("B"), *area->tree().stackOf(pid("A")), DockSide::eLeft);
		EXPECT_EQ(area->content(pid("B")), before);
		area->setCollapsed(pid("B"), EdgeStrip::eLeft);
		EXPECT_EQ(area->content(pid("B")), before);
		area->setCollapsed(pid("B"), EdgeStrip::eNone);
		EXPECT_EQ(area->content(pid("B")), before);

		EXPECT_EQ(std::ranges::count(made, string { "B" }), 1);
	}

	TEST_F(DockAreaFixture, DroppedContentGoesToReleaseHook) {
		build(pair());
		Vector<string> released {};
		area->onContentReleased = [&](ref<const PanelId> id_, mref<sptr<Widget>> widget_) {
			released.push_back(id_.key);
			EXPECT_EQ(widget_, leaves.at(id_.key));
		};

		area->close(pid("A"));
		EXPECT_EQ(released, (Vector<string> { "A" }));

		area->move(pid("B"), *area->tree().stackOf(pid("B")), DockSide::eLeft);
		area->setCollapsed(pid("B"), EdgeStrip::eLeft);
		EXPECT_EQ(released.size(), 1uz);

		area->setTree(stack({ "B", "Z" }));
		EXPECT_EQ(released, (Vector<string> { "A", "B" }));

		mount(a);
		area.reset();
		EXPECT_EQ(released.size(), 4uz);
	}

	TEST_F(DockAreaFixture, UnsetHookDropsClosedWidget) {
		keepLeaves = false;
		build(pair());
		const auto weak = wptr<Widget> { area->content(pid("A")) };
		ASSERT_FALSE(weak.expired());

		area->close(pid("A"));

		EXPECT_TRUE(weak.expired());
	}

	TEST_F(DockAreaFixture, SetTreeAcceptsSameInstanceAgain) {
		reuseLeaves = true;
		build(pair());
		const auto first = leaves.at("A");

		area->setTree(pair());
		tick(window);

		EXPECT_EQ(area->content(pid("A")), first);
		ASSERT_NE(first->parent(), nullptr);
		EXPECT_EQ(first->root(), window);
	}
}
