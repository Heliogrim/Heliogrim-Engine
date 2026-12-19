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
		build();
		auto requested = Vector<PanelId> {};
		stack->onCloseRequested = [&](ref<const PanelId> id_) { requested.push_back(id_); };

		click(stack->closeButtonOf(ids[1]));

		EXPECT_EQ(requested, (Vector<PanelId> { ids[1] }));
		EXPECT_NE(stack->scopeOf(ids[1]), nullptr);
		EXPECT_EQ(stack->activeTab(), ids[0]);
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
			const auto surface = std::dynamic_pointer_cast<Surface>(widget_);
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

		const auto frame = std::dynamic_pointer_cast<Surface>(stack->children()->front());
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
		const auto surface = std::dynamic_pointer_cast<Surface>(header->children()->front());
		ASSERT_NE(surface, nullptr);

		EXPECT_NE(surface->get<attr::PaintStyle::tint>(), focusTint);

		router.focus(window, header);
		EXPECT_EQ(surface->get<attr::PaintStyle::tint>(), focusTint);
	}
}
