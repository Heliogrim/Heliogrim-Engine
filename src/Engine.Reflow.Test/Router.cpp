#include "pch.h"

/**/

#include "RouterFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;

using namespace hg::engine::reflow;
using namespace hg;

namespace ReflowModule {
	using Log = Vector<string>;

	struct HoverRecorder final :
		RouterObserver {
	public:
		Vector<std::pair<sptr<engine::reflow::Window>, u64>> paths;

	public:
		void onHoverPath(ref<const sptr<engine::reflow::Window>> window_, ref<const Vector<wptr<Widget>>> path_) override {
			paths.emplace_back(window_, path_.size());
		}

		void onDismissInput(ref<const sptr<engine::reflow::Window>>) override {}

		void onWindowRemoved(ref<const sptr<engine::reflow::Window>>) override {}
	};

	TEST_F(RouterFixture, TunnelThenBubble) {
		mouse(5, 5, true);
		EXPECT_EQ(log, (Log { "preview-down:a", "preview-down:b", "preview-down:c", "down:c", "down:b", "down:a" }));
	}

	TEST_F(RouterFixture, PreviewConsumedStopsTarget) {
		b->previewDown = EventReply::consumed();
		mouse(5, 5, true);
		EXPECT_EQ(log, (Log { "preview-down:a", "preview-down:b" }));
	}

	TEST_F(RouterFixture, HoverEnterLeaveOrderAndFlags) {
		move(5.F, 5.F);
		EXPECT_EQ(filtered("enter"), (Log { "enter:a", "enter:b", "enter:c" }));
		EXPECT_TRUE(a->state().isHover());
		EXPECT_TRUE(c->state().isHover());

		move(150.F, 150.F);
		EXPECT_EQ(filtered("leave"), (Log { "leave:c", "leave:b" }));
		EXPECT_TRUE(a->state().isHover());
		EXPECT_FALSE(b->state().isHover());
		EXPECT_FALSE(c->state().isHover());
	}

	TEST_F(RouterFixture, ClearHoverEndsTheHoverOfAnEdgeWidget) {
		move(5.F, 5.F);
		// The last motion before the platform reports the leave is moved back onto the edge, so it still hits.
		move(0.F, 5.F);
		ASSERT_TRUE(c->state().isHover());

		router.clearHover(window);
		EXPECT_EQ(filtered("leave"), (Log { "leave:c", "leave:b", "leave:a" }));
		EXPECT_FALSE(a->state().isHover());
		EXPECT_FALSE(b->state().isHover());
		EXPECT_FALSE(c->state().isHover());

		router.clearHover(window);
		EXPECT_EQ(filtered("leave").size(), 3uz);
	}

	TEST_F(RouterFixture, HoverReturnsAfterClearHover) {
		move(5.F, 5.F);
		router.clearHover(window);

		log.clear();
		move(5.F, 5.F);
		EXPECT_EQ(filtered("enter"), (Log { "enter:a", "enter:b", "enter:c" }));
		EXPECT_TRUE(c->state().isHover());
	}

	TEST_F(RouterFixture, ClearHoverTellsObserversAnEmptyPath) {
		auto recorder = HoverRecorder {};
		router.addObserver(&recorder);
		move(5.F, 5.F);
		ASSERT_EQ(recorder.paths.size(), 1uz);
		// The window, a, b and c.
		ASSERT_EQ(recorder.paths.back().second, 4uLL);

		router.clearHover(window);
		router.removeObserver(&recorder);
		ASSERT_EQ(recorder.paths.size(), 2uz);
		EXPECT_EQ(recorder.paths.back().first, window);
		EXPECT_EQ(recorder.paths.back().second, 0uLL);
	}

	TEST_F(RouterFixture, ClearHoverKeepsCaptureAndPress) {
		b->down = EventReply::handled().withCapture();
		b->move = EventReply::consumed();
		move(5.F, 5.F);
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		log.clear();
		router.clearHover(window);
		EXPECT_FALSE(b->state().isHover());
		EXPECT_TRUE(b->state().isPressed());
		EXPECT_EQ(router.captured(), b);
		EXPECT_TRUE(filtered("move").empty());

		move(-5.F, 5.F);
		EXPECT_EQ(filtered("move"), (Log { "move:b" }));

		mouse(-5, 5, false);
		EXPECT_EQ(filtered("up"), (Log { "up:b", "up:a" }));
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(RouterFixture, ClearHoverLeavesOtherWindowsAlone) {
		const auto other = make_sptr<engine::reflow::Window>();
		const auto leaf = make_sptr<Leaf>("o", &log);
		other->setClientSize(math::vec2 { 320.F, 240.F });
		other->setContent(leaf);
		size(leaf, 50.F);
		router.registerWindow(other);
		tick(other);

		move(5.F, 5.F);
		router.route(other, engine::input::event::MouseMoveEvent { math::fvec2 { 5.F, 5.F }, math::fvec2 { 0.F }, 0u, 0u });
		ASSERT_TRUE(leaf->state().isHover());

		// A drag held by the first window must not redirect the leave of the second one.
		b->down = EventReply::handled().withCapture();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		router.clearHover(other);
		EXPECT_EQ(filtered("leave"), (Log { "leave:o" }));
		EXPECT_FALSE(leaf->state().isHover());
		EXPECT_TRUE(c->state().isHover());

		router.unregisterWindow(other.get());
	}

	TEST_F(RouterFixture, ClearHoverIgnoresAnUnregisteredWindow) {
		auto recorder = HoverRecorder {};
		router.addObserver(&recorder);

		router.clearHover(make_sptr<engine::reflow::Window>());
		router.removeObserver(&recorder);
		EXPECT_TRUE(recorder.paths.empty());
	}

	TEST_F(RouterFixture, ClearHoverSurvivesALeaveHandlerRemovingTheWindow) {
		move(5.F, 5.F);
		c->leaveHook = [&] { router.unregisterWindow(window.get()); };

		router.clearHover(window);
		EXPECT_EQ(filtered("leave"), (Log { "leave:c", "leave:b", "leave:a" }));
		EXPECT_FALSE(a->state().isHover());
		EXPECT_FALSE(b->state().isHover());
		EXPECT_FALSE(c->state().isHover());
	}

	TEST_F(RouterFixture, PressSetAndCleared) {
		mouse(5, 5, true);
		EXPECT_TRUE(a->state().isPressed());
		EXPECT_TRUE(b->state().isPressed());
		EXPECT_TRUE(c->state().isPressed());

		mouse(5, 5, false);
		EXPECT_FALSE(a->state().isPressed());
		EXPECT_FALSE(b->state().isPressed());
		EXPECT_FALSE(c->state().isPressed());
	}

	TEST_F(RouterFixture, WheelBubblesFromHit) {
		b->wheel = EventReply::consumed();
		router.route(window, engine::input::event::MouseWheelEvent { math::ivec2 { 5, 5 }, math::vec2 { 0.F, 1.F } });
		EXPECT_EQ(log, (Log { "wheel:c", "wheel:b" }));
	}

	TEST_F(RouterFixture, DropBubblesFromHit) {
		router.route(
			window,
			engine::input::event::DragDropEvent { math::ivec2 { 150, 150 }, engine::input::event::DragDropEventTextPayload { "text" } }
		);
		EXPECT_EQ(log, (Log { "drop:a" }));
	}

	TEST_F(RouterFixture, ReplyReleasesCapture) {
		b->down = EventReply::handled().withCapture();
		b->move = EventReply::consumed().withRelease();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		move(5.F, 5.F);
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(RouterFixture, PressHeldByOtherButtonStays) {
		mouse(5, 5, true, 1u);
		mouse(150, 150, true, 3u);

		mouse(5, 5, false, 1u);
		EXPECT_FALSE(c->state().isPressed());
		EXPECT_FALSE(b->state().isPressed());
		EXPECT_TRUE(a->state().isPressed());

		mouse(150, 150, false, 3u);
		EXPECT_FALSE(a->state().isPressed());
	}

	TEST_F(RouterFixture, CaptureRoutesMoveToCapturer) {
		b->down = EventReply::handled().withCapture();
		b->move = EventReply::consumed();
		mouse(5, 5, true);
		EXPECT_EQ(router.captured(), b);

		log.clear();
		move(5.F, 5.F);
		EXPECT_EQ(filtered("move"), (Log { "move:b" }));
	}

	TEST_F(RouterFixture, CaptureReleasedOnButtonUpOutside) {
		b->down = EventReply::handled().withCapture();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		mouse(-5, -5, false);
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(RouterFixture, CaptureTargetUnmounted) {
		b->down = EventReply::handled().withCapture();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		a->removeChild(b);
		log.clear();
		move(5.F, 5.F);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_EQ(filtered("move"), (Log { "move:a" }));
	}

	TEST_F(RouterFixture, TopLayerHitFirst) {
		const auto popup = make_sptr<Leaf>("popup", &log);
		size(popup, 50.F);
		const auto host = make_sptr<Host>(popup, math::vec2 { 0.F }, math::vec2 { 50.F });
		[[maybe_unused]] const auto layer = window->requestLayer(LayerBand::ePopup, host);
		tick(window);

		mouse(5, 5, true);
		EXPECT_EQ(filtered("down"), (Log { "down:popup" }));
		window->dropLayer(host.get());
	}

	TEST_F(RouterFixture, KeyBubblesFromFocusTarget) {
		router.focus(window, c);
		router.route(window, engine::input::event::KeyboardEvent { 'a', true, 0u });
		EXPECT_EQ(log, (Log { "preview-key:a", "preview-key:b", "preview-key:c", "key-down:c", "key-down:b", "key-down:a" }));
	}

	TEST_F(RouterFixture, TextInputGoesToFocusedWidget) {
		c->textInput = EventReply::consumed();
		router.focus(window, c);

		EXPECT_TRUE(text("\xC3\xA4").isConsumed());

		EXPECT_EQ(filtered("text"), (Log { "text:c" }));
		EXPECT_EQ(c->lastText, "\xC3\xA4");
		EXPECT_FALSE(c->lastComposing);
	}

	TEST_F(RouterFixture, TextInputWithoutFocusIsUnhandled) {
		EXPECT_FALSE(text("a").isConsumed());
		EXPECT_TRUE(filtered("text").empty());
	}

	TEST_F(RouterFixture, TextInputBubblesToParentWhenLeafDeclines) {
		b->textInput = EventReply::consumed();
		router.focus(window, c);

		EXPECT_TRUE(text("a").isConsumed());

		EXPECT_EQ(filtered("text"), (Log { "text:c", "text:b" }));
	}

	TEST_F(RouterFixture, KeyCodeAboveByteRoutes) {
		c->logKeyCode = true;
		router.focus(window, c);
		router.route(window, engine::input::event::KeyboardEvent { engine::input::key::f6, true, 0u });
		EXPECT_EQ(filtered("keydown"), (Log { "keydown:" + std::to_string(engine::input::key::f6) }));
	}

	TEST_F(RouterFixture, CaptureFollowsAcrossWindows) {
		auto other = make_sptr<engine::reflow::Window>();
		other->setClientSize(math::vec2 { 320.F, 240.F });
		other->setContent(make_sptr<Leaf>("o", &log));
		router.registerWindow(other);
		tick(other);

		b->down = EventReply::handled().withCapture();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		log.clear();
		router.route(other, engine::input::event::MouseButtonEvent { math::ivec2 { 5, 5 }, 0u, false, 0u });
		EXPECT_EQ(filtered("up"), (Log { "up:b", "up:a" }));
		EXPECT_EQ(router.captured(), nullptr);

		router.unregisterWindow(other.get());
	}

	TEST_F(RouterFixture, ReleaseOutsideEveryWindowOwnedByPress) {
		mouse(5, 5, true);
		ASSERT_EQ(router.pointerOwner(), window);

		router.route(router.pointerOwner(), engine::input::event::MouseButtonEvent { math::ivec2 { -5, -5 }, 0u, false, 0u });
		EXPECT_FALSE(c->state().isPressed());
		EXPECT_FALSE(a->state().isPressed());
		EXPECT_EQ(router.pointerOwner(), nullptr);
	}

	TEST_F(RouterFixture, PointerOwnerDropsUnmountedCapture) {
		b->down = EventReply::handled().withCapture();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		a->removeChild(b);
		EXPECT_EQ(router.pointerOwner(), window);
		EXPECT_EQ(router.captured(), nullptr);
	}

	TEST_F(RouterFixture, CtrlTabIsNotFocusTraversal) {
		c->focusable = true;
		b->focusable = true;
		router.focus(window, sptr<Widget> { c });
		ASSERT_EQ(window->getFocusTarget(), c);

		key(engine::input::key::tab, engine::input::mod::ctrl);
		EXPECT_EQ(window->getFocusTarget(), c);

		key(engine::input::key::tab);
		EXPECT_NE(window->getFocusTarget(), c);
	}

	TEST_F(RouterFixture, ReleaseCaptureDropsTheCapture) {
		b->down = EventReply::handled().withCapture();
		mouse(5, 5, true);
		ASSERT_EQ(router.captured(), b);

		router.releaseCapture();
		EXPECT_EQ(router.captured(), nullptr);

		router.releaseCapture();
		EXPECT_EQ(router.captured(), nullptr);
	}
}
