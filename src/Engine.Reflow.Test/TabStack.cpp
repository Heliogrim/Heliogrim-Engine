#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Dock/TabStack.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		[[nodiscard]] theming::ComponentStyle pinned(const Opt<float> width_, const Opt<float> height_);

		/** Distinct sizes, so every distance names the style it came from. */
		[[nodiscard]] theming::Theme tabTheme();

		[[nodiscard]] sptr<Widget> titleOf(ref<const sptr<Widget>> widget_);

		[[nodiscard]] float left(ref<const sptr<Widget>> widget_);

		[[nodiscard]] float right(ref<const sptr<Widget>> widget_);

		[[nodiscard]] float centreY(ref<const sptr<Widget>> widget_);
	}

	namespace {
		struct TabStackFixture :
			public ReflowModule::RouterFixture {
			sptr<TabStack> stack;
			sptr<Container> parent;
			Vector<PanelId> ids;
			Vector<sptr<Leaf>> leaves;

			void build(const u32 count_ = 3u) {
				stack = make_sptr<TabStack>(router);
				size(stack, 300.F);
				for (u32 idx = 0u; idx < count_; ++idx) {
					ids.push_back(PanelId { "kind", std::to_string(idx) });
					leaves.push_back(make_sptr<Leaf>("leaf" + std::to_string(idx), &log));
					leaves.back()->focusable = true;
					stack->addTab(ids.back(), "tab", leaves.back(), None);
				}
				parent = make_sptr<Container>("parent", &log);
				size(parent, 300.F);
				parent->addChild(stack);
				mount(parent);
			}

			/** Slot and dirty dot get fixed theme boxes (14 and 6), so the slot has a hit area. */
			void buildThemed(const u32 count_ = 2u) {
				const auto absolute = [](const float value_) { return ReflowUnit { ReflowUnitType::eAbsolute, value_ }; };
				const auto fixed = [&](const float extent_) {
					auto style = theming::ComponentStyle {};
					style.box.with<attr::BoxLayout::minWidth>(absolute(extent_));
					style.box.with<attr::BoxLayout::maxWidth>(absolute(extent_));
					style.box.with<attr::BoxLayout::minHeight>(absolute(extent_));
					style.box.with<attr::BoxLayout::maxHeight>(absolute(extent_));
					return style;
				};

				auto theme = theming::Theme {};
				theme.addComponentStyle(UikitComponentNames::tabSlot, fixed(14.F));
				theme.addComponentStyle(UikitComponentNames::tabDirty, fixed(6.F));
				auto themes = Vector<theming::Theme> {};
				themes.emplace_back(::hg::move(theme));

				stack = make_sptr<TabStack>(router);
				size(stack, 300.F);
				for (u32 idx = 0u; idx < count_; ++idx) {
					ids.push_back(PanelId { "kind", std::to_string(idx) });
					stack->addTab(ids.back(), "tab", make_sptr<Leaf>("leaf", &log), None);
				}

				const auto provider = make_sptr<ThemeProvider>();
				provider->setChild(stack);
				provider->setProviderThemes(::hg::move(themes));
				mount(provider);
			}

			[[nodiscard]] math::ivec2 centerOf(ref<const sptr<Widget>> widget_) const {
				const auto& state = widget_->getLayoutState();
				return math::ivec2 {
					static_cast<s32>(state.layoutOffset.x + 4.F),
					static_cast<s32>(state.layoutOffset.y + 4.F)
				};
			}

			void click(ref<const sptr<Widget>> widget_) {
				const auto at = centerOf(widget_);
				mouse(at.x, at.y, true, 1u);
				mouse(at.x, at.y, false, 1u);
			}
		};
	}

	TEST_F(TabStackFixture, ClickActivates) {
		build();
		ASSERT_EQ(stack->activeTab(), ids[0]);

		auto activated = Vector<PanelId> {};
		stack->onActivated = [&](ref<const PanelId> id_) { activated.push_back(id_); };
		click(stack->headerOf(ids[1]));

		EXPECT_EQ(stack->activeTab(), ids[1]);
		EXPECT_EQ(activated, (Vector<PanelId> { ids[1] }));
		EXPECT_NE(stack->scopeOf(ids[1])->root(), nullptr);
		EXPECT_EQ(stack->scopeOf(ids[1])->kind(), FocusScopeKind::ePanel);
	}

	TEST_F(TabStackFixture, CtrlTabCyclesAndWraps) {
		build();
		router.focus(window, sptr<Widget> { leaves[0] });

		key(engine::input::key::tab, engine::input::mod::ctrl);
		EXPECT_EQ(stack->activeTab(), ids[1]);
		key(engine::input::key::tab, engine::input::mod::ctrl);
		key(engine::input::key::tab, engine::input::mod::ctrl);
		EXPECT_EQ(stack->activeTab(), ids[0]);
	}

	TEST_F(TabStackFixture, CtrlShiftTabCyclesBack) {
		build();
		router.focus(window, sptr<Widget> { leaves[0] });

		key(engine::input::key::tab, engine::input::mod::ctrl | engine::input::mod::shift);
		EXPECT_EQ(stack->activeTab(), ids[2]);
		key(engine::input::key::tab, engine::input::mod::ctrl | engine::input::mod::shift);
		EXPECT_EQ(stack->activeTab(), ids[1]);
	}

	TEST_F(TabStackFixture, CloseButtonRequestsClose) {
		buildThemed(3u);
		auto requested = Vector<PanelId> {};
		stack->onCloseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };

		click(stack->closeButtonOf(ids[1]));

		EXPECT_EQ(requested, (Vector<PanelId> { ids[1] }));
		EXPECT_NE(stack->scopeOf(ids[1]), nullptr);
		EXPECT_EQ(stack->activeTab(), ids[0]);
	}

	namespace {
		[[nodiscard]] bool hasSurface(ref<const sptr<Widget>> slot_, const StringView component_) {
			return std::ranges::any_of(*slot_->children(), [&](ref<const sptr<Widget>> child_) {
				const auto surface = Cast<Surface>(child_);
				return surface != nullptr && surface->component == component_;
			});
		}

		[[nodiscard]] bool hasText(ref<const sptr<Widget>> slot_) {
			return std::ranges::any_of(*slot_->children(), [](ref<const sptr<Widget>> child_) {
				return Cast<Text>(child_) != nullptr;
			});
		}
	}

	TEST_F(TabStackFixture, SlotShowsDirtyOnIdleTab) {
		build();
		stack->setDirty(ids[1], true);

		const auto slot = stack->closeButtonOf(ids[1]);
		EXPECT_TRUE(stack->isDirty(ids[1]));
		EXPECT_TRUE(hasSurface(slot, UikitComponentNames::tabDirty));
		EXPECT_FALSE(hasText(slot));
	}

	TEST_F(TabStackFixture, SlotShowsCloseOnActiveTab) {
		build();
		stack->setDirty(ids[0], true);

		const auto slot = stack->closeButtonOf(ids[0]);
		EXPECT_TRUE(hasText(slot));
		EXPECT_FALSE(hasSurface(slot, UikitComponentNames::tabDirty));
	}

	TEST_F(TabStackFixture, SlotKeepsSizeAcrossStates) {
		buildThemed();

		const auto slot = stack->closeButtonOf(ids[1]);
		const auto empty = slot->getLayoutState().layoutSize;
		EXPECT_EQ(empty.x, 14.F);
		EXPECT_EQ(empty.y, 14.F);

		stack->setDirty(ids[1], true);
		tick(window);
		EXPECT_TRUE(hasSurface(slot, UikitComponentNames::tabDirty));
		EXPECT_EQ(slot->getLayoutState().layoutSize, empty);

		stack->activate(ids[1]);
		tick(window);
		EXPECT_TRUE(hasText(slot));
		EXPECT_EQ(slot->getLayoutState().layoutSize, empty);
	}

	TEST_F(TabStackFixture, HoverSwapsDirtyDotForCloseGlyph) {
		buildThemed();
		stack->setDirty(ids[1], true);
		tick(window);

		const auto slot = stack->closeButtonOf(ids[1]);
		ASSERT_TRUE(hasSurface(slot, UikitComponentNames::tabDirty));

		const auto at = centerOf(stack->headerOf(ids[1]));
		move(static_cast<float>(at.x), static_cast<float>(at.y));
		EXPECT_TRUE(hasText(slot));
		EXPECT_FALSE(hasSurface(slot, UikitComponentNames::tabDirty));

		move(150.F, static_cast<float>(at.y));
		EXPECT_FALSE(hasText(slot));
		EXPECT_TRUE(hasSurface(slot, UikitComponentNames::tabDirty));
	}

	TEST_F(TabStackFixture, HeaderTakesNoPaddingWithoutATheme) {
		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		const auto icon = make_sptr<Leaf>("icon", &log);
		size(icon, 16.F);
		stack->makeIcon = [&](ref<const PanelId>, ref<const Widget>) -> sptr<Widget> { return icon; };
		const auto id = PanelId { "kind", "0" };
		stack->addTab(id, "tab", make_sptr<Leaf>("leaf", &log), None);
		parent = make_sptr<Container>("parent", &log);
		size(parent, 300.F);
		parent->addChild(stack);
		mount(parent);

		const auto header = stack->headerOf(id);
		const auto title = titleOf(header);
		ASSERT_NE(title, nullptr);
		EXPECT_FLOAT_EQ(left(header), left(stack));
		EXPECT_FLOAT_EQ(left(icon), left(header));
		EXPECT_FLOAT_EQ(left(title), right(icon));
		EXPECT_FLOAT_EQ(left(stack->closeButtonOf(id)), right(title));
	}

	TEST_F(TabStackFixture, NarrowStackKeepsAGapBeforeCollapse) {
		// As wide as band pads, pill and collapse button alone, so no free space is left for the gap.
		stack = make_sptr<TabStack>(router);
		size(stack, 127.F);
		const auto id = PanelId { "kind", "0" };
		stack->addTab(id, "tab", make_sptr<Leaf>("leaf", &log), None);
		parent = make_sptr<Container>("parent", &log);
		size(parent, 127.F);
		parent->addChild(stack);
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(tabTheme());
		const auto provider = make_sptr<ThemeProvider>();
		provider->setChild(parent);
		provider->setProviderThemes(::hg::move(themes));
		provider->cascadeContextChange(false);
		mount(provider);

		EXPECT_FLOAT_EQ(left(stack->collapseButtonOf(id)) - right(stack->headerOf(id)), 14.F);
	}

	TEST_F(TabStackFixture, TitleStaysOneLineInNarrowStack) {
		stack = make_sptr<TabStack>(router);
		size(stack, 220.F);
		const auto id = PanelId { "kind", "0" };
		stack->addTab(id, "Scene Hierarchy", make_sptr<Leaf>("leaf", &log), None);
		parent = make_sptr<Container>("parent", &log);
		size(parent, 220.F);
		parent->addChild(stack);
		mount(parent);

		const auto header = stack->headerOf(id);
		const auto title = Cast<Text>(titleOf(header));
		ASSERT_NE(title, nullptr);

		// Title keeps its intrinsic width, so the text never wraps onto a second line.
		EXPECT_EQ(title->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		EXPECT_LE(header->getLayoutState().layoutSize.y, 24.F);
	}

	TEST_F(TabStackFixture, IconHookGetsHeaderAsHost) {
		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		auto hosts = Vector<const Widget*> {};
		stack->makeIcon = [&](ref<const PanelId>, ref<const Widget> host_) -> sptr<Widget> {
			hosts.push_back(&host_);
			return make_sptr<Leaf>("icon", &log);
		};

		const auto id = PanelId { "kind", "0" };
		stack->addTab(id, "tab", make_sptr<Leaf>("leaf", &log), None);

		ASSERT_EQ(hosts.size(), 1uz);
		EXPECT_EQ(hosts[0], stack->headerOf(id).get());
	}

	TEST_F(TabStackFixture, CollapseButtonRequestsCollapse) {
		build();
		auto requested = Vector<PanelId> {};
		stack->onCollapseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };

		stack->activate(ids[1]);
		EXPECT_EQ(stack->collapseButtonOf(ids[0]), nullptr);
		ASSERT_NE(stack->collapseButtonOf(ids[1]), nullptr);
		click(stack->collapseButtonOf(ids[1]));

		EXPECT_EQ(requested, (Vector<PanelId> { ids[1] }));
		EXPECT_NE(stack->scopeOf(ids[1]), nullptr);
		EXPECT_EQ(stack->activeTab(), ids[1]);
	}

	TEST_F(TabStackFixture, ActivateFocusesRememberedWidget) {
		build();
		const auto pair = make_sptr<Container>("pair", &log);
		const auto first = make_sptr<Leaf>("first", &log);
		const auto second = make_sptr<Leaf>("second", &log);
		first->focusable = true;
		second->focusable = true;
		pair->addChild(first);
		pair->addChild(second);
		const auto pairId = PanelId { "kind", "pair" };
		stack->addTab(pairId, "pair", pair, None);

		stack->activate(pairId);
		router.focus(window, sptr<Widget> { second });
		ASSERT_EQ(window->getFocusTarget(), second);

		stack->activate(ids[0]);
		EXPECT_NE(window->getFocusTarget(), second);

		stack->activate(pairId);
		EXPECT_EQ(window->getFocusTarget(), second);
	}

	TEST_F(TabStackFixture, TabPressAfterBlurDoesNotRestoreField) {
		build();
		router.focus(window, sptr<Widget> { leaves[0] });
		router.blur(window);

		click(stack->headerOf(ids[0]));
		EXPECT_EQ(window->getFocusTarget(), stack->scopeOf(ids[0]));
	}

	TEST_F(TabStackFixture, TabPressBlursFocusedField) {
		build();
		router.focus(window, sptr<Widget> { leaves[0] });

		click(stack->headerOf(ids[0]));
		EXPECT_EQ(window->getFocusTarget(), stack->scopeOf(ids[0]));
		EXPECT_FALSE(leaves[0]->state().isFocus());
	}

	TEST_F(TabStackFixture, TabDownCapturesPointer) {
		build();
		const auto header = stack->headerOf(ids[1]);
		const auto at = centerOf(header);

		mouse(at.x, at.y, true, 1u);
		EXPECT_EQ(router.captured(), header);

		Vector<std::pair<PanelId, math::vec2>> drags {};
		stack->onTabDragStart = [&](ref<const PanelId> id_, const math::vec2 pointer_) { drags.emplace_back(id_, pointer_); };

		log.clear();
		move(static_cast<float>(at.x + 3), static_cast<float>(at.y));
		EXPECT_TRUE(filtered("move").empty());
		EXPECT_TRUE(drags.empty());

		move(static_cast<float>(at.x + 10), static_cast<float>(at.y));
		ASSERT_EQ(drags.size(), 1uz);
		EXPECT_EQ(drags[0].first, ids[1]);
		EXPECT_EQ(filtered("move"), (Vector<string> { "move:parent" }));

		mouse(at.x + 10, at.y, false, 1u);
		EXPECT_EQ(filtered("up"), (Vector<string> { "up:parent" }));
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(TabStackFixture, ActiveContentFillsBelowBar) {
		// A growing panel content (viewport, hierarchy) must get the stack's space, not its own desired size.
		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		const auto content = make_sptr<Leaf>("content", &log);
		content->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		content->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);
		stack->addTab(PanelId { "kind", "0" }, "tab", content, None);
		parent = make_sptr<Container>("parent", &log);
		size(parent, 300.F);
		parent->addChild(stack);
		mount(parent);

		const auto& state = content->getLayoutState();
		EXPECT_EQ(state.layoutOffset.x, 4.F);
		EXPECT_EQ(state.layoutOffset.x + state.layoutSize.x, 296.F);
		EXPECT_GT(state.layoutSize.y, 200.F);
		EXPECT_EQ(state.layoutOffset.y + state.layoutSize.y, 296.F);
	}

	TEST_F(TabStackFixture, HeaderHeightFromTheme) {
		const auto absolute = [](const float value_) { return ReflowUnit { ReflowUnitType::eAbsolute, value_ }; };
		auto band = theming::ComponentStyle {};
		band.box.with<attr::BoxLayout::minHeight>(absolute(34.F));
		band.box.with<attr::BoxLayout::maxHeight>(absolute(34.F));
		auto divider = theming::ComponentStyle {};
		divider.box.with<attr::BoxLayout::minHeight>(absolute(1.F));
		divider.box.with<attr::BoxLayout::maxHeight>(absolute(1.F));

		auto theme = theming::Theme {};
		theme.addComponentStyle(UikitComponentNames::tabStack, ::hg::move(band));
		theme.addComponentStyle(UikitComponentNames::islandDivider, ::hg::move(divider));
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(::hg::move(theme));

		const auto leaf = make_sptr<Leaf>("content", &log);
		leaf->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		leaf->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);
		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		stack->addTab(PanelId { "kind", "0" }, "tab", leaf, None);

		const auto provider = make_sptr<ThemeProvider>();
		provider->setChild(stack);
		provider->setProviderThemes(::hg::move(themes));
		mount(provider);

		const auto top = stack->getLayoutState().layoutOffset.y;
		EXPECT_EQ(leaf->getLayoutState().layoutOffset.y, top + 34.F);

		auto line_ = sptr<Widget> { nullptr };
		const auto visit = [&](this auto&& self_, ref<const sptr<Widget>> widget_) -> void {
			const auto surface = Cast<Surface>(widget_);
			if (surface != nullptr && surface->component == UikitComponentNames::islandDivider) {
				line_ = widget_;
			}
			for (const auto& child : *widget_->children()) {
				self_(child);
			}
		};
		visit(sptr<Widget> { stack });
		ASSERT_NE(line_, nullptr);
		const auto& line = line_->getLayoutState();
		EXPECT_EQ(line.layoutOffset.y, top + 33.F);
		EXPECT_EQ(line.layoutSize.x, stack->getLayoutState().layoutSize.x);
		EXPECT_EQ(line.layoutSize.y, 1.F);
	}

	TEST_F(TabStackFixture, IconTitleAndCloseShareOneCentre) {
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(tabTheme());

		auto icon = sptr<Leaf> {};
		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		stack->makeIcon = [&](ref<const PanelId> id_, ref<const Widget>) -> sptr<Widget> {
			if (!(id_ == ids.front())) {
				return nullptr;
			}

			icon = make_sptr<Leaf>("icon", &log);
			size(icon, 16.F);
			return icon;
		};
		for (const auto* instance : { "0", "1" }) {
			ids.push_back(PanelId { "kind", instance });
			stack->addTab(ids.back(), "tab", make_sptr<Leaf>("leaf", &log), None);
		}

		const auto provider = make_sptr<ThemeProvider>();
		provider->setChild(stack);
		provider->setProviderThemes(::hg::move(themes));
		mount(provider);

		const auto band = stack->getLayoutState().layoutOffset.y + 30.F;
		ASSERT_NE(icon, nullptr);

		for (const auto& id : ids) {
			const auto header = stack->headerOf(id);
			const auto centre = centreY(header);
			EXPECT_NEAR(centre, band, 0.5F);
			EXPECT_NEAR(centreY(titleOf(header)), centre, 0.5F);
			EXPECT_NEAR(centreY(stack->closeButtonOf(id)), centre, 0.5F);
		}
		EXPECT_NEAR(centreY(icon), centreY(stack->headerOf(ids[0])), 0.5F);
		EXPECT_NEAR(centreY(stack->collapseButtonOf(ids[0])), band, 0.5F);
	}

	TEST_F(TabStackFixture, PillSizesComeFromTheTheme) {
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(tabTheme());

		const auto content = make_sptr<Leaf>("content", &log);
		content->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
		content->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);
		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		ids.push_back(PanelId { "kind", "0" });
		stack->addTab(ids[0], "tab", content, None);

		const auto provider = make_sptr<ThemeProvider>();
		provider->setChild(stack);
		provider->setProviderThemes(::hg::move(themes));
		mount(provider);

		const auto origin = stack->getLayoutState().layoutOffset;
		const auto first = stack->headerOf(ids[0]);
		const auto expectPill = [&](ref<const sptr<Widget>> header_, ref<const PanelId> id_) {
			EXPECT_EQ(left(titleOf(header_)) - left(header_), 9.F);
			EXPECT_EQ(left(stack->closeButtonOf(id_)) - right(titleOf(header_)), 5.F);
			EXPECT_EQ(right(header_) - right(stack->closeButtonOf(id_)), 9.F);
			EXPECT_EQ(header_->getLayoutState().layoutSize.y, 26.F);
		};

		// One tab: no gap in front of or behind the only pill.
		EXPECT_EQ(left(first) - origin.x, 21.F);
		expectPill(first, ids[0]);
		EXPECT_EQ(origin.x + 300.F - right(stack->collapseButtonOf(ids[0])), 13.F);

		EXPECT_EQ(content->getLayoutState().layoutOffset.x - origin.x, 4.F);
		EXPECT_EQ(content->getLayoutState().layoutSize.x, 292.F);
		EXPECT_EQ(content->getLayoutState().layoutOffset.y - origin.y, 60.F);
		EXPECT_EQ(content->getLayoutState().layoutSize.y, 236.F);

		ids.push_back(PanelId { "kind", "1" });
		stack->addTab(ids[1], "tab", make_sptr<Leaf>("leaf", &log), None);
		tick(window);

		const auto second = stack->headerOf(ids[1]);
		expectPill(second, ids[1]);
		EXPECT_EQ(left(second) - right(first), 7.F);

		stack->removeTab(ids[0]);
		tick(window);
		EXPECT_EQ(left(second) - origin.x, 21.F);
	}

	TEST_F(TabStackFixture, IslandFrameResolvesTheme) {
		const auto tint = engine::color { 0.1F, 0.2F, 0.3F, 1.F };
		const auto border = engine::color { 0.4F, 0.5F, 0.6F, 1.F };

		auto island = theming::ComponentStyle {};
		island.paint.with<attr::PaintStyle::tint>(tint);
		island.paint.with<attr::PaintStyle::borderColor>(border);
		island.paint.with<attr::PaintStyle::borderRadius>(math::vec4 { 10.F });
		auto theme = theming::Theme {};
		theme.addComponentStyle(UikitComponentNames::island, ::hg::move(island));
		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(::hg::move(theme));

		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		stack->addTab(PanelId { "kind", "0" }, "tab", make_sptr<Leaf>("leaf", &log), None);

		const auto provider = make_sptr<ThemeProvider>();
		provider->setChild(stack);
		provider->setProviderThemes(::hg::move(themes));
		mount(provider);

		const auto frame = Cast<Surface>(stack->children()->front());
		ASSERT_NE(frame, nullptr);
		EXPECT_EQ(frame->get<attr::PaintStyle::tint>(), tint);
		EXPECT_EQ(frame->get<attr::PaintStyle::borderColor>(), border);
		EXPECT_EQ(frame->get<attr::PaintStyle::borderRadius>(), math::vec4 { 10.F });
		EXPECT_EQ(frame->getLayoutState().layoutOffset, stack->getLayoutState().layoutOffset);
		EXPECT_EQ(frame->getLayoutState().layoutSize, stack->getLayoutState().layoutSize);
	}

	TEST_F(TabStackFixture, FocusedHeaderResolvesTabFocusLayer) {
		const auto focusTint = engine::color { 0.1F, 0.2F, 0.3F, 1.F };

		auto tab = theming::ComponentStyle {};
		auto focus = theming::StateLayer { .mask = StyleStates { InteractiveStateFlagBits::eFocus } };
		focus.paint.with<attr::PaintStyle::tint>(focusTint);
		tab.states.emplace_back(::hg::move(focus));

		auto theme = theming::Theme {};
		theme.addComponentStyle("tab"sv, ::hg::move(tab));

		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(::hg::move(theme));

		stack = make_sptr<TabStack>(router);
		size(stack, 300.F);
		const auto leaf = make_sptr<Leaf>("leaf", &log);
		leaf->focusable = true;
		stack->addTab(PanelId { "kind", "0" }, "tab", leaf, None);

		const auto provider = make_sptr<ThemeProvider>();
		provider->setChild(stack);
		provider->setProviderThemes(::hg::move(themes));
		mount(provider);

		const auto header = stack->headerOf(PanelId { "kind", "0" });
		const auto surface = Cast<Surface>(header->children()->front());
		ASSERT_NE(surface, nullptr);

		EXPECT_NE(surface->get<attr::PaintStyle::tint>(), focusTint);

		router.focus(window, header);
		EXPECT_EQ(surface->get<attr::PaintStyle::tint>(), focusTint);
	}

	/**/

	namespace {
		[[nodiscard]] theming::ComponentStyle pinned(const Opt<float> width_, const Opt<float> height_) {
			const auto absolute = [](const float value_) { return ReflowUnit { ReflowUnitType::eAbsolute, value_ }; };

			auto style = theming::ComponentStyle {};
			if (width_.has_value()) {
				style.box.with<attr::BoxLayout::minWidth>(absolute(*width_));
				style.box.with<attr::BoxLayout::maxWidth>(absolute(*width_));
			}
			if (height_.has_value()) {
				style.box.with<attr::BoxLayout::minHeight>(absolute(*height_));
				style.box.with<attr::BoxLayout::maxHeight>(absolute(*height_));
			}

			return style;
		}

		[[nodiscard]] theming::Theme tabTheme() {
			auto theme = theming::Theme {};
			theme.addComponentStyle(UikitComponentNames::tabStack, pinned(None, 60.F));
			theme.addComponentStyle(UikitComponentNames::islandAction, pinned(26.F, 26.F));
			theme.addComponentStyle(UikitComponentNames::tabSlot, pinned(14.F, 14.F));
			theme.addComponentStyle(UikitComponentNames::tabTitle, pinned(30.F, 20.F));
			theme.addComponentStyle(UikitComponentNames::tabBandPadStart, pinned(21.F, None));
			theme.addComponentStyle(UikitComponentNames::tabBandPadEnd, pinned(13.F, None));
			theme.addComponentStyle(UikitComponentNames::tabGap, pinned(7.F, None));
			theme.addComponentStyle(UikitComponentNames::tabPadX, pinned(9.F, None));
			theme.addComponentStyle(UikitComponentNames::tabPadY, pinned(None, 3.F));
			theme.addComponentStyle(UikitComponentNames::tabContentGap, pinned(5.F, None));
			return theme;
		}

		[[nodiscard]] sptr<Widget> titleOf(ref<const sptr<Widget>> widget_) {
			if (Cast<Text>(widget_) != nullptr) {
				return widget_;
			}

			for (const auto& child : *widget_->children()) {
				if (auto found = titleOf(child); found != nullptr) {
					return found;
				}
			}

			return nullptr;
		}

		[[nodiscard]] float left(ref<const sptr<Widget>> widget_) {
			return widget_->getLayoutState().layoutOffset.x;
		}

		[[nodiscard]] float right(ref<const sptr<Widget>> widget_) {
			return left(widget_) + widget_->getLayoutState().layoutSize.x;
		}

		[[nodiscard]] float centreY(ref<const sptr<Widget>> widget_) {
			const auto& state = widget_->getLayoutState();
			return state.layoutOffset.y + state.layoutSize.y / 2.F;
		}
	}
}
