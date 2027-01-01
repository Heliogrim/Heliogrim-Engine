#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Dialog/Dialog.hpp>
#include <Engine.Reflow.Uikit/Organism/Tooltip/TooltipService.hpp>

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Input;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace ReflowModule {
	namespace {
		using namespace std::chrono_literals;

		using Clock = std::chrono::steady_clock;

		constexpr char escape = 0x1B;
		const auto t0 = Clock::time_point {} + 1000s;

		[[nodiscard]] bool tooltipOpen(ref<const sptr<Window>> window_) {
			return not window_->layers().empty() && window_->layers().back()->band == LayerBand::eTooltip;
		}
	}

	class TooltipFixture :
		public RouterFixture {
	public:
		TooltipService service;

		void SetUp() override {
			RouterFixture::SetUp();
			router.addObserver(&service);
			const auto target = sptr<Widget> { c };
			service.attach(target, TooltipContent { .text = "Hint", .kbd = "Ctrl+K" });
		}

		[[nodiscard]] sptr<Leaf> addTarget(string name_) {
			auto leaf = make_sptr<Leaf>(::hg::move(name_), &log);
			size(leaf, 20.F);
			b->addChild(leaf);
			tick(window);
			service.attach(sptr<Widget> { leaf }, TooltipContent { .text = "Other" });
			return leaf;
		}

		void moveOver(ref<const sptr<Widget>> widget_) {
			const auto& layout = widget_->getLayoutState();
			move(layout.layoutOffset.x + 5.F, layout.layoutOffset.y + 5.F);
		}

		void moveOver(ref<const sptr<Leaf>> widget_) {
			moveOver(sptr<Widget> { widget_ });
		}

		void TearDown() override {
			router.removeObserver(&service);
			service.clear();
			RouterFixture::TearDown();
		}
	};

	TEST_F(TooltipFixture, OpensAfterDelay) {
		move(5, 5);
		service.tick(t0);
		EXPECT_FALSE(service.isOpen());

		service.tick(t0 + 499ms);
		EXPECT_FALSE(service.isOpen());

		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());
		ASSERT_TRUE(tooltipOpen(window));
		EXPECT_FALSE(isHitTestable(LayerBand::eTooltip));
	}

	TEST_F(TooltipFixture, LeaveClosesAtOnce) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		move(150, 150);
		EXPECT_FALSE(service.isOpen());
		EXPECT_TRUE(window->layers().empty());
	}

	TEST_F(TooltipFixture, PressWheelKeyClose) {
		auto now = t0;
		const auto open = [&]() -> ::testing::AssertionResult {
			move(5, 5);
			now += 1ms;
			service.tick(now);
			now += 500ms;
			service.tick(now);
			return service.isOpen() ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << "tooltip did not open";
		};
		const auto staysClosed = [&]() {
			now += 2000ms;
			service.tick(now);
			EXPECT_FALSE(service.isOpen());
		};

		ASSERT_TRUE(open());
		mouse(5, 5, true);
		EXPECT_FALSE(service.isOpen());
		mouse(5, 5, false);
		staysClosed();

		move(150, 150);
		ASSERT_TRUE(open());
		router.route(window, engine::input::event::MouseWheelEvent { math::ivec2 { 5, 5 }, math::vec2 { 0.F, 1.F } });
		EXPECT_FALSE(service.isOpen());
		staysClosed();

		move(150, 150);
		ASSERT_TRUE(open());
		key(escape);
		EXPECT_FALSE(service.isOpen());
		staysClosed();
	}

	TEST_F(TooltipFixture, DismissInOtherWindowKeepsTooltip) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		const auto other = make_sptr<engine::reflow::Window>();
		service.onDismissInput(other);
		EXPECT_TRUE(service.isOpen());

		service.onDismissInput(window);
		EXPECT_FALSE(service.isOpen());
	}

	TEST_F(TooltipFixture, EmptyHoverInOtherWindowKeepsTooltip) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		const auto other = make_sptr<engine::reflow::Window>();
		service.onHoverPath(other, Vector<wptr<Widget>> {});
		EXPECT_TRUE(service.isOpen());

		service.tick(t0 + 600ms);
		EXPECT_TRUE(service.isOpen());
	}

	TEST_F(TooltipFixture, PlainHoverInOtherWindowClosesTooltip) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		const auto other = make_sptr<engine::reflow::Window>();
		const auto plain = make_sptr<Leaf>("plain", &log);
		service.onHoverPath(other, Vector<wptr<Widget>> { wptr<Widget> { sptr<Widget> { plain } } });
		EXPECT_FALSE(service.isOpen());
	}

	TEST_F(TooltipFixture, DismissCloseDoesNotWarm) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		service.onDismissInput(window);
		move(150, 150);
		move(5, 5);
		service.tick(t0 + 600ms);
		EXPECT_FALSE(service.isOpen());
	}

	TEST_F(TooltipFixture, KeyDownDismissesRequestedWindowNotModal) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		const auto other = make_sptr<engine::reflow::Window>();
		const auto handle = showDialog(
			router,
			other,
			DialogSpec { .title = "T", .body = nullptr, .buttons = { DialogButton { "Ok", DialogRole::ePrimary } }, .modal = true },
			[](const u32) {}
		);
		key(::hg::engine::input::key::space);
		EXPECT_FALSE(service.isOpen());
	}

	TEST_F(TooltipFixture, NextTargetShowsAtOnce) {
		const auto other = addTarget("o");

		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		// Within the warm window of the previous close.
		moveOver(other);
		service.tick(t0 + 700ms);
		EXPECT_TRUE(service.isOpen());

		// Closed by leaving, then hovering B within the warm window opens at once.
		move(150, 150);
		service.tick(t0 + 800ms);
		EXPECT_FALSE(service.isOpen());
		moveOver(other);
		service.tick(t0 + 900ms);
		EXPECT_TRUE(service.isOpen());

		// Past the warm window, the delay applies again.
		move(150, 150);
		service.tick(t0 + 1000ms);
		service.tick(t0 + 1400ms);
		moveOver(other);
		service.tick(t0 + 1401ms);
		EXPECT_FALSE(service.isOpen());
		service.tick(t0 + 1900ms);
		EXPECT_FALSE(service.isOpen());
		service.tick(t0 + 1901ms);
		EXPECT_TRUE(service.isOpen());
	}

	TEST_F(TooltipFixture, CarriedStateDoesNotOutliveTheChain) {
		const auto second = addTarget("o");
		const auto third = addTarget("p");

		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		moveOver(second);
		move(150, 150);
		EXPECT_FALSE(service.isOpen());

		moveOver(third);
		service.tick(t0 + 5000ms);
		EXPECT_FALSE(service.isOpen());
		service.tick(t0 + 5499ms);
		EXPECT_FALSE(service.isOpen());
		service.tick(t0 + 5500ms);
		EXPECT_TRUE(service.isOpen());
	}

	TEST_F(TooltipFixture, TargetDestroyedWhileOpen) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		b->removeChild(c);
		c.reset();
		service.tick(t0 + 600ms);

		EXPECT_FALSE(service.isOpen());
		EXPECT_TRUE(window->layers().empty());
	}

	TEST_F(TooltipFixture, ClearDropsOpenLayer) {
		move(5, 5);
		service.tick(t0);
		service.tick(t0 + 500ms);
		ASSERT_TRUE(service.isOpen());

		service.clear();
		EXPECT_FALSE(service.isOpen());
		EXPECT_TRUE(window->layers().empty());
	}

	TEST_F(TooltipFixture, DisabledWidgetShowsTooltip) {
		auto filler = make_sptr<Leaf>("f", &log);
		size(filler, 20.F);
		const auto button = makeButton(ButtonCreateOptions { .children = ::hg::move(filler) });
		ASSERT_NE(button, nullptr);
		size(button, 20.F);
		button->setEnabled(false);
		ASSERT_FALSE(button->isEnabled());

		b->addChild(button);
		tick(window);
		service.attach(sptr<Widget> { button }, TooltipContent { .text = "Disabled" });

		moveOver(button);
		service.tick(t0);
		service.tick(t0 + 500ms);
		EXPECT_TRUE(service.isOpen());
	}

	TEST_F(RouterFixture, ObserverRemovedByEarlierObserverIsNotCalled) {
		struct Probe final :
			RouterObserver {
			ptr<EventRouter> router = nullptr;
			ptr<Probe> other = nullptr;
			bool removeOther = false;
			u32 hovered = 0u;

			void onHoverPath(ref<const sptr<Window>>, ref<const Vector<wptr<Widget>>>) override {
				++hovered;
				if (removeOther) {
					router->removeObserver(other);
				}
			}

			void onDismissInput(ref<const sptr<Window>>) override {}

			void onWindowRemoved(ref<const sptr<Window>>) override {}
		};

		Probe first {};
		Probe second {};
		first.router = &router;
		first.other = &second;
		first.removeOther = true;
		router.addObserver(&first);
		router.addObserver(&second);

		move(5, 5);

		EXPECT_EQ(first.hovered, 1u);
		EXPECT_EQ(second.hovered, 0u);
		router.removeObserver(&first);
	}

	namespace {
		[[nodiscard]] sptr<VerticalLayout> columnOf(ref<const sptr<uikit::Stack>> tooltip_) {
			const auto& stack = *tooltip_->children();
			if (stack.size() != 2uLL) {
				return nullptr;
			}
			return Cast<VerticalLayout>(stack[1]);
		}
	}

	TEST(Tooltip, ContentIsSingleLineWithKbd) {
		const auto plain = makeTooltip(TooltipContent { .text = "Hint" });
		const auto withKbd = makeTooltip(TooltipContent { .text = "Hint", .kbd = "Ctrl+K" });
		ASSERT_NE(plain, nullptr);
		ASSERT_NE(withKbd, nullptr);

		const auto plainColumn = columnOf(plain);
		const auto kbdColumn = columnOf(withKbd);
		ASSERT_NE(plainColumn, nullptr);
		ASSERT_NE(kbdColumn, nullptr);
		ASSERT_EQ(plainColumn->children()->size(), 3uLL);
		ASSERT_EQ(kbdColumn->children()->size(), 3uLL);

		const auto plainRow = Cast<HorizontalLayout>((*plainColumn->children())[1]);
		const auto kbdRow = Cast<HorizontalLayout>((*kbdColumn->children())[1]);
		ASSERT_NE(plainRow, nullptr);
		ASSERT_NE(kbdRow, nullptr);

		// pad, text, pad versus pad, text, gap, kbd, pad: one row, so no wrapping onto a second line.
		ASSERT_EQ(plainRow->children()->size(), 3uLL);
		ASSERT_EQ(kbdRow->children()->size(), 5uLL);

		for (const auto& row : { plainRow, kbdRow }) {
			EXPECT_EQ(row->getLayoutAttributes().get<attr::BoxLayout::widthShrink>(), 0.F);
			EXPECT_EQ(row->getLayoutAttributes().get<attr::FlexLayout::colGap>(), 0.F);

			const auto text = Cast<Text>((*row->children())[1]);
			ASSERT_NE(text, nullptr);
			EXPECT_EQ(text->getLayoutAttributes().get<attr::BoxLayout::widthShrink>().value(), 0.F);
			EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
		}

		EXPECT_NE(Cast<uikit::Stack>((*kbdRow->children())[3]), nullptr);
	}

	TEST_F(TooltipFixture, ShortcutBadgeIsCentredOnTheText) {
		const auto tooltip = makeTooltip(TooltipContent { .text = "Hint", .kbd = "Ctrl+K" });
		b->addChild(tooltip);

		const auto column = columnOf(tooltip);
		ASSERT_NE(column, nullptr);
		const auto row = Cast<HorizontalLayout>((*column->children())[1]);
		ASSERT_NE(row, nullptr);

		/* Without a font the text is only its padding; the fixed size keeps the heights apart. */
		size(Cast<uikit::Stack>((*row->children())[3]), 20.F);
		tick(window);

		const auto& text = (*row->children())[1]->getLayoutState();
		const auto& badge = (*row->children())[3]->getLayoutState();
		ASSERT_NE(text.layoutSize.y, badge.layoutSize.y);
		EXPECT_NEAR(
			text.layoutOffset.y + text.layoutSize.y * 0.5F,
			badge.layoutOffset.y + badge.layoutSize.y * 0.5F,
			0.01F
		);
	}
}
