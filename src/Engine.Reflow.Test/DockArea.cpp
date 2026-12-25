#include "pch.h"

/**/

#include <Engine.Platform/NativeWindow.hpp>
#include <Engine.Reflow.Uikit/Organism/Dock/DockArea.hpp>
#include <Engine.Reflow.Uikit/Organism/Dock/DropMarkers.hpp>
#include <Engine.Reflow.Uikit/Organism/Dock/EdgeStripBar.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Event;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	namespace {
		[[nodiscard]] PanelId pid(const StringView key_) {
			return PanelId { "kind", String { key_ } };
		}

		[[nodiscard]] sptr<TabStack> findStack(ref<const sptr<Widget>> root_) {
			auto found = sptr<TabStack> { nullptr };
			const auto visit = [&](this auto&& self_, ref<const sptr<Widget>> widget_) -> void {
				if (const auto tabs = Cast<TabStack>(widget_)) {
					found = tabs;
				}
				for (const auto& child : *widget_->children()) {
					self_(child);
				}
			};
			visit(root_);
			return found;
		}

		struct DockAreaFixture :
			public RouterFixture {
			sptr<DockArea> area;

			Vector<string> made;
			DenseMap<string, sptr<Leaf>> leaves;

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

	TEST_F(DockAreaFixture, DirtySurvivesRebuild) {
		build(stack({ "A", "B" }));

		area->setDirty(pid("B"), true);
		ASSERT_NE(findStack(area), nullptr);
		EXPECT_TRUE(findStack(area)->isDirty(pid("B")));

		area->setTree(stack({ "A", "B" }));
		tick(window);

		ASSERT_NE(findStack(area), nullptr);
		EXPECT_TRUE(findStack(area)->isDirty(pid("B")));
		EXPECT_FALSE(findStack(area)->isDirty(pid("A")));
	}

	TEST_F(DockAreaFixture, CloseForgetsDirty) {
		build(stack({ "A", "B" }));
		area->setDirty(pid("B"), true);
		area->close(pid("B"));
		area->open(pid("B"), None);

		ASSERT_NE(findStack(area), nullptr);
		EXPECT_FALSE(findStack(area)->isDirty(pid("B")));

		area->setTree(stack({ "A", "B" }));
		tick(window);
		EXPECT_FALSE(findStack(area)->isDirty(pid("B")));
	}

	TEST_F(DockAreaFixture, SetTreeForgetsDirtyOfDroppedPanels) {
		build(stack({ "A", "B" }));
		area->setDirty(pid("B"), true);

		area->setTree(stack({ "A" }));
		tick(window);
		area->open(pid("B"), None);

		ASSERT_NE(findStack(area), nullptr);
		EXPECT_FALSE(findStack(area)->isDirty(pid("B")));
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

	TEST_F(DockAreaFixture, F6AfterClickBlurLandsOnPanel) {
		build(pair());
		const auto leaf = leaves.at("A");
		size(leaf, 50.F);
		tick(window);
		focusLeaf("A");

		// A press on something unfocusable inside the panel.
		leaf->focusable = false;
		const auto& state = leaf->getLayoutState();
		mouse(static_cast<s32>(state.layoutOffset.x + 4.F), static_cast<s32>(state.layoutOffset.y + 4.F), true);
		leaf->focusable = true;

		const auto blurred = window->getFocusTarget();
		ASSERT_NE(blurred, leaf);

		key(engine::input::key::f6);
		key(engine::input::key::f6);
		EXPECT_EQ(window->getFocusTarget(), blurred);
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
		auto requested = Vector<PanelId> {};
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
		auto requested = Vector<PanelId> {};
		area->onCloseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };
		focusLeaf("B");

		key(engine::input::key::w, 0x0040u);
		key(engine::input::key::w, 0x0080u);

		EXPECT_EQ(requested.size(), 2uz);
	}

	TEST_F(DockAreaFixture, CtrlWRequiresExactlyCtrl) {
		build(pair());
		auto requested = Vector<PanelId> {};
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
		auto released = Vector<string> {};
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

	namespace {
		[[nodiscard]] sptr<TabStack> stackOfContent(ref<const sptr<Widget>> content_) {
			for (auto widget = content_; widget != nullptr; widget = widget->parent()) {
				if (const auto stack = Cast<TabStack>(widget)) {
					return stack;
				}
			}
			return nullptr;
		}

		struct DockAreaCollapseFixture :
			public DockAreaFixture {
			u32 released = 0u;

			void collapseB() {
				build(pair());
				area->onContentReleased = [this](ref<const PanelId>, mref<sptr<Widget>>) { ++released; };
				area->setCollapsed(pid("B"), EdgeStrip::eRight);
				tick(window);
			}

			void clickOn(ref<const sptr<Widget>> widget_) {
				const auto& state = widget_->getLayoutState();
				const auto x = static_cast<s32>(state.layoutOffset.x + 2.F);
				const auto y = static_cast<s32>(state.layoutOffset.y + 2.F);
				mouse(x, y, true, 1u);
				mouse(x, y, false, 1u);
				tick(window);
			}
		};
	}

	TEST_F(DockAreaCollapseFixture, CollapsedPanelOpensAsOverlay) {
		collapseB();
		const auto strip = area->stripButtonOf(pid("B"));
		ASSERT_NE(strip, nullptr);
		EXPECT_EQ(strip->root(), window);
		EXPECT_FALSE(router.hasOpenPopup(window.get()));

		clickOn(strip);

		EXPECT_TRUE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(area->content(pid("B")), leaves.at("B"));
		EXPECT_EQ(leaves.at("B")->root(), window);
		EXPECT_EQ(stackOfContent(leaves.at("B")), nullptr);
		EXPECT_EQ(released, 0u);
	}

	TEST_F(DockAreaCollapseFixture, ExpandRestoresPlace) {
		collapseB();
		clickOn(area->stripButtonOf(pid("B")));
		const auto expand = area->expandButton();
		ASSERT_NE(expand, nullptr);

		clickOn(expand);

		EXPECT_FALSE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(area->tree().collapsed(pid("B")), EdgeStrip::eNone);
		EXPECT_EQ(area->content(pid("B")), leaves.at("B"));
		EXPECT_NE(stackOfContent(leaves.at("B")), nullptr);
		EXPECT_EQ(area->stripButtonOf(pid("B")), nullptr);
		EXPECT_EQ(released, 0u);
	}

	TEST_F(DockAreaCollapseFixture, CloseOverlaysClosesPopup) {
		collapseB();
		clickOn(area->stripButtonOf(pid("B")));
		ASSERT_TRUE(router.hasOpenPopup(window.get()));

		area->closeOverlays();

		EXPECT_FALSE(router.hasOpenPopup(window.get()));
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_EQ(area->content(pid("B")), leaves.at("B"));
		EXPECT_EQ(released, 0u);
	}

	TEST_F(DockAreaCollapseFixture, CloseOverlaysRestoresFocusOutOfOverlay) {
		collapseB();
		clickOn(area->stripButtonOf(pid("B")));
		ASSERT_TRUE(router.hasOpenPopup(window.get()));
		router.focus(window, sptr<Widget> { leaves.at("B") });

		area->closeOverlays();

		const auto target = window->getFocusTarget();
		ASSERT_NE(target, nullptr);
		EXPECT_EQ(target->root(), window);
		EXPECT_NE(target, leaves.at("B"));
	}

	TEST_F(DockAreaCollapseFixture, CollapseRequestCollapsesToNearestEdge) {
		build(pair());
		const auto stack = stackOfContent(area->content(pid("B")));
		stack->onCollapseRequested(pid("B"));
		EXPECT_EQ(area->tree().collapsed(pid("B")), EdgeStrip::eRight);
	}

	namespace {
		struct StubNativeWindow final :
			public hg::engine::platform::NativeWindow {
			math::ivec2 at;

			explicit StubNativeWindow(const math::ivec2 at_) :
				at(at_) {}

			[[nodiscard]] hg::engine::platform::NativeWindowFlags flags() const noexcept override { return {}; }
			[[nodiscard]] math::ivec2 offset() const noexcept override { return at; }
			[[nodiscard]] math::ivec2 size() const noexcept override { return { 100, 100 }; }
			[[nodiscard]] string_view title() const noexcept override { return {}; }
			void setTitle(const string_view) override {}
			void raise() override {}
			void setOffset(ref<const math::ivec2>) override {}
			void setSize(ref<const math::ivec2>) override {}
			void setMinimumSize(ref<const math::ivec2>) override {}
			void minimize() override {}
			void requestClose() override {}
			void setDragAreas(mref<hg::engine::platform::WindowDragAreas>) override {}
			void setMaximized(bool) override {}
			[[nodiscard]] bool maximized() const noexcept override { return false; }
		};

		struct DockAreaDragFixture :
			public DockAreaFixture {
			/** Presses tab A's header and moves past the drag threshold; returns the press point. */
			math::ivec2 startDrag() {
				build(pair());
				const auto header = stackOfContent(area->content(pid("A")))->headerOf(pid("A"));
				const auto& state = header->getLayoutState();
				const auto at = math::ivec2 { static_cast<s32>(state.layoutOffset.x + 4.F), static_cast<s32>(state.layoutOffset.y + 4.F) };
				mouse(at.x, at.y, true, 1u);
				move(static_cast<float>(at.x + 10), static_cast<float>(at.y));
				return at;
			}

			[[nodiscard]] size_t overlays() const {
				return std::ranges::count_if(window->layers(), [](const auto& layer_) { return layer_->band == LayerBand::eDockOverlay; });
			}
		};
	}

	TEST_F(DockAreaDragFixture, DragTabToRightMarkerSplits) {
		startDrag();
		EXPECT_EQ(overlays(), 1uz);

		const auto target = stackOfContent(area->content(pid("B")));
		const auto& state = target->getLayoutState();
		const auto [min, max] = DropMarkers::rectOf(DockSide::eRight, state.layoutOffset, state.layoutSize);
		const auto drop = (min + max) * 0.5F;
		move(drop.x, drop.y);
		EXPECT_EQ(overlays(), 1uz);
		mouse(static_cast<s32>(drop.x), static_cast<s32>(drop.y), false, 1u);

		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_EQ(area->content(pid("A")), leaves.at("A"));
		const auto stackA = area->tree().stackOf(pid("A"));
		const auto stackB = area->tree().stackOf(pid("B"));
		ASSERT_TRUE(stackA.has_value() && stackB.has_value());
		EXPECT_NE(*stackA, *stackB);
		EXPECT_EQ(area->tree().stacks().size(), 2uz);
	}

	TEST_F(DockAreaDragFixture, CloseOverlaysEndsDrag) {
		startDrag();
		ASSERT_EQ(overlays(), 1uz);

		area->closeOverlays();

		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(DockAreaDragFixture, DragEscapeCancels) {
		startDrag();
		EXPECT_EQ(overlays(), 1uz);

		key(engine::input::key::escape);

		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_NE(*area->tree().stackOf(pid("A")), *area->tree().stackOf(pid("B")));
	}

	TEST_F(DockAreaDragFixture, DragOutsideCallsTearOutOnlyWhenAllowed) {
		auto torn = Vector<std::pair<PanelId, math::vec2>> {};
		build(pair());
		area->onTearOut = [&](ref<const PanelId> id_, const math::vec2 at_) { torn.emplace_back(id_, at_); };
		const auto header = stackOfContent(area->content(pid("A")))->headerOf(pid("A"));
		const auto at = math::ivec2 {
			static_cast<s32>(header->getLayoutState().layoutOffset.x + 4.F),
			static_cast<s32>(header->getLayoutState().layoutOffset.y + 4.F)
		};

		const auto drag = [&] {
			mouse(at.x, at.y, true, 1u);
			move(static_cast<float>(at.x + 10), static_cast<float>(at.y));
			move(-20.F, 50.F);
			mouse(-20, 50, false, 1u);
		};

		area->canTearOut = [](ref<const PanelId>) { return false; };
		drag();
		EXPECT_TRUE(torn.empty());
		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_NE(*area->tree().stackOf(pid("A")), *area->tree().stackOf(pid("B")));

		auto native = StubNativeWindow { { 100, 200 } };
		window->setNativeWindow(&native);
		area->canTearOut = [](ref<const PanelId>) { return true; };
		drag();
		window->setNativeWindow(nullptr);
		ASSERT_EQ(torn.size(), 1uz);
		EXPECT_EQ(torn[0].first, pid("A"));
		EXPECT_EQ(torn[0].second, (math::vec2 { 80.F, 250.F }));
		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(DockAreaDragFixture, StructuralChangeMidDragEndsTheDrag) {
		auto changes = 0u;
		const auto at = startDrag();
		area->onChanged = [&] { ++changes; };

		focusLeaf("B");
		key(engine::input::key::w, engine::input::mod::ctrl);
		EXPECT_EQ(changes, 1u);
		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);

		mouse(at.x, at.y, false, 1u);
		EXPECT_EQ(changes, 1u);
	}

	TEST_F(DockAreaDragFixture, SetTreeMidDragReleasesCapture) {
		startDrag();
		area->setTree(pair());
		EXPECT_EQ(overlays(), 0uz);
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST(EdgeStripBar, AddsOneButtonPerPanel) {
		auto bar = make_sptr<EdgeStripBar>(EdgeStrip::eRight);
		auto clicks = 0;
		bar->addPanel(pid("A"), "A", [&] { ++clicks; });
		bar->addPanel(pid("B"), "B", [] {});

		EXPECT_EQ(bar->edge(), EdgeStrip::eRight);
		ASSERT_NE(bar->buttonOf(pid("A")), nullptr);
		ASSERT_NE(bar->buttonOf(pid("B")), nullptr);
		EXPECT_NE(bar->buttonOf(pid("A")), bar->buttonOf(pid("B")));
		EXPECT_EQ(bar->buttonOf(pid("C")), nullptr);

		const auto button = std::static_pointer_cast<ActionButton>(bar->buttonOf(pid("A")));
		button->onClick();
		EXPECT_EQ(clicks, 1);
	}

	TEST(DropMarkers, HitFindsEachMarkerAndMissesOutside) {
		const auto offset = math::vec2 { 10.F, 20.F };
		const auto size = math::vec2 { 200.F, 100.F };

		for (const auto side : { DockSide::eLeft, DockSide::eRight, DockSide::eTop, DockSide::eBottom, DockSide::eCenter }) {
			const auto [min, max] = DropMarkers::rectOf(side, offset, size);
			const auto hit = DropMarkers::hit(offset, size, (min + max) * 0.5F);
			ASSERT_TRUE(hit.has_value());
			EXPECT_EQ(*hit, side);
		}

		EXPECT_FALSE(DropMarkers::hit(offset, size, offset + math::vec2 { 1.F, 1.F }).has_value());
		EXPECT_FALSE(DropMarkers::hit(offset, size, offset + size + math::vec2 { 50.F }).has_value());
	}
}
