#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Notification/Notice.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/NoticeAction.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/NoticeOrigin.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/NoticeSeverity.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/NotificationCenter.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/NotificationHistory.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/NotificationHost.hpp>
#include <Engine.Reflow.Uikit/Organism/Notification/ToastCard.hpp>

#include "ModalFixture.hpp"

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		using namespace std::chrono_literals;

		using Clock = std::chrono::steady_clock;

		constexpr u32 leftButton = 1u;
		constexpr float toastMargin = 16.F;

		struct NotificationFixture :
			public ReflowModule::ModalFixture {
			UiQueue queue;
			NotificationCenter center { queue };
			sptr<uikit::NotificationHost> host;

			~NotificationFixture() override {
				// The window outlives the queue, so the host must let go of the ticker first.
				if (host != nullptr) {
					host->unmount();
				}
			}

			u64 post(String title_ = "title", Vector<NoticeAction> actions_ = {}, const bool backgroundError_ = false) {
				const auto id = center.post(
					Notice {
						.id = 0uLL,
						.severity = backgroundError_ ? NoticeSeverity::eError : NoticeSeverity::eInfo,
						.origin = backgroundError_ ? NoticeOrigin::eBackground : NoticeOrigin::eUser,
						.title = std::move(title_),
						.description = "text",
						.actions = std::move(actions_),
						.progress = nullptr,
						.group = {},
						.posted = Clock::now()
					}
				);
				queue.drain();
				return id;
			}

			void mountHost() {
				host = uikit::NotificationHost::mount(router, window, center, queue);
			}

			/** The placement lags one tick, so drain, lay out, drain and lay out again. */
			void show() {
				queue.drain();
				tick(window);
				queue.drain();
				tick(window);
			}

			[[nodiscard]] sptr<Host> layerHost() const {
				for (const auto& layer : window->layers()) {
					if (layer->band == LayerBand::eNotification) {
						return layer->host.lock();
					}
				}
				return nullptr;
			}

			[[nodiscard]] sptr<Widget> card(const u64 id_) const {
				return find<Widget>(host, "toast-" + std::to_string(id_));
			}

			[[nodiscard]] static math::vec2 centreOf(ref<const sptr<Widget>> widget_) {
				const auto& state = widget_->getLayoutState();
				return state.layoutOffset + state.layoutSize * 0.5F;
			}

			void click(const math::vec2 at_) {
				mouse(static_cast<s32>(at_.x), static_cast<s32>(at_.y), true, leftButton);
				mouse(static_cast<s32>(at_.x), static_cast<s32>(at_.y), false, leftButton);
			}
		};

		struct NotificationHost :
			public NotificationFixture {};

		struct NotificationHistory :
			public NotificationFixture {};
	}

	TEST_F(NotificationHost, ShowsVisibleNewestAtBottom) {
		mountHost();
		const auto first = post("first");
		const auto second = post("second");
		show();

		const auto older = card(first);
		const auto newer = card(second);
		ASSERT_NE(older, nullptr);
		ASSERT_NE(newer, nullptr);
		EXPECT_LT(older->getLayoutState().layoutOffset.y, newer->getLayoutState().layoutOffset.y);

		const auto bottom = newer->getLayoutState().layoutOffset + newer->getLayoutState().layoutSize;
		EXPECT_NEAR(bottom.x, 320.F - toastMargin, 0.5F);
		EXPECT_NEAR(bottom.y, 240.F - toastMargin, 0.5F);
	}

	TEST_F(NotificationHost, DismissButtonDismisses) {
		mountHost();
		const auto id = post();
		show();

		const auto button = find<Widget>(host, "toast-dismiss-" + std::to_string(id));
		ASSERT_NE(button, nullptr);
		click(centreOf(button));
		queue.drain();

		EXPECT_TRUE(center.visible().empty());
		EXPECT_EQ(card(id), nullptr);
	}

	TEST_F(NotificationHost, ToastClickableUnderModal) {
		mountHost();
		auto runs = 0u;
		const auto id = post("title", { NoticeAction { "Run", [&runs]() { ++runs; } } });
		show();

		const auto modal = make_sptr<Leaf>("modal", &log);
		size(modal, 40.F);
		static_cast<void>(router.openModal(window, modal, []() {}));
		settle();

		const auto target = card(id);
		ASSERT_NE(target, nullptr);
		const auto& state = target->getLayoutState();
		click(state.layoutOffset + math::vec2 { 4.F, state.layoutSize.y * 0.5F });

		EXPECT_EQ(runs, 1u);
	}

	TEST_F(NotificationHost, HoverPausesFade) {
		mountHost();
		const auto base = Clock::now();
		const auto id = post();
		show();

		const auto target = card(id);
		ASSERT_NE(target, nullptr);
		const auto centre = centreOf(target);
		move(centre.x, centre.y);

		center.tick(base + 10s);
		ASSERT_EQ(center.visible().size(), 1uz);

		move(1.F, 1.F);
		center.tick(base + 10s);
		center.tick(base + 13s);
		EXPECT_EQ(center.visible().size(), 1uz);
		center.tick(base + 15s);
		EXPECT_TRUE(center.visible().empty());
	}

	TEST_F(NotificationHost, UnmountRemovesTickerAndLayer) {
		mountHost();
		post();
		show();
		auto layer = layerHost();
		ASSERT_NE(layer, nullptr);
		auto weakHost = wptr<Host> { layer };

		host->unmount();
		host->unmount();
		host.reset();
		const auto base = Clock::now();
		for (const auto& entry : window->layers()) {
			EXPECT_NE(entry->band, LayerBand::eNotification);
		}

		const auto later = post();
		center.tick(base + 100s);
		EXPECT_TRUE(std::ranges::contains(center.visible(), later));

		layer.reset();
		EXPECT_TRUE(weakHost.expired());
	}

	TEST_F(NotificationHost, DestroyedWithoutUnmountLeavesTickerInert) {
		mountHost();
		post();
		show();
		window->dropLayer(layerHost().get());
		auto weak = wptr<uikit::NotificationHost> { host };
		host.reset();
		ASSERT_TRUE(weak.expired());

		post("later");
		queue.drain();
		queue.drain();
		// The centre keeps working; only the dead host stayed untouched.
		EXPECT_EQ(center.history().size(), 2uz);
		EXPECT_EQ(center.visible().size(), 2uz);
		EXPECT_EQ(layerHost(), nullptr);
	}

	TEST_F(NotificationHost, CentreDestroyedFirstLeavesHostInert) {
		auto owned = std::make_unique<NotificationCenter>(queue);
		auto mounted = uikit::NotificationHost::mount(router, window, *owned, queue);
		const auto id = owned->post(
			Notice { .severity = NoticeSeverity::eInfo, .origin = NoticeOrigin::eUser, .title = "t", .posted = Clock::now() }
		);
		show();
		const auto button = find<Widget>(mounted, "toast-dismiss-" + std::to_string(id));
		ASSERT_NE(button, nullptr);
		const auto at = centreOf(button);

		owned.reset();
		queue.drain();
		queue.drain();
		move(at.x, at.y);
		click(at);
		queue.drain();
		tick(window);
		EXPECT_EQ(router.captured(), nullptr);
		EXPECT_NE(find<Widget>(mounted, "toast-" + std::to_string(id)), nullptr);
		mounted->unmount();
		EXPECT_EQ(layerHost(), nullptr);
	}

	TEST_F(NotificationHost, ClickBesideToastReachesContent) {
		mountHost();
		const auto id = post();
		show();

		const auto target = card(id);
		ASSERT_NE(target, nullptr);
		const auto y = target->getLayoutState().layoutOffset.y + 2.F;
		ASSERT_LT(y, 200.F);
		mouse(10, static_cast<s32>(y), true, leftButton);

		EXPECT_EQ(filtered("down:").size(), 1uz);
		EXPECT_EQ(filtered("down:").front(), "down:a");
	}

	TEST_F(NotificationHost, StaysBottomRightAfterResize) {
		mountHost();
		post();
		show();

		window->setClientSize(math::vec2 { 500.F, 400.F });
		ctx.localSize = math::vec2 { 500.F, 400.F };
		tick(window);
		queue.drain();
		auto layer = layerHost();
		ASSERT_NE(layer, nullptr);
		auto size = layer->getLayoutState().layoutSize;
		EXPECT_EQ(layer->getHostOffset(), math::vec2(500.F, 400.F) - size - math::vec2(toastMargin));

		post();
		queue.drain();
		tick(window);
		queue.drain();
		const auto grown = layer->getLayoutState().layoutSize;
		EXPECT_GT(grown.y, size.y);
		EXPECT_EQ(layer->getHostOffset(), math::vec2(500.F, 400.F) - grown - math::vec2(toastMargin));
	}

	TEST_F(NotificationHistory, NewestFirstAndMarksRead) {
		const auto first = post("first", {}, true);
		const auto second = post("second", {}, true);
		ASSERT_EQ(center.unread(), 2u);

		const auto list = makeNotificationHistory(router, center);
		EXPECT_EQ(center.unread(), 0u);
		mount(list);

		const auto older = find<Widget>(list, "history-entry-" + std::to_string(first));
		const auto newer = find<Widget>(list, "history-entry-" + std::to_string(second));
		ASSERT_NE(older, nullptr);
		ASSERT_NE(newer, nullptr);
		EXPECT_LT(newer->getLayoutState().layoutOffset.y, older->getLayoutState().layoutOffset.y);
	}

	TEST_F(NotificationHistory, EntryActionRuns) {
		auto runs = 0u;
		const auto id = post("title", { NoticeAction { "Run", [&runs]() { ++runs; } } });

		const auto list = makeNotificationHistory(router, center);
		mount(list);
		const auto entry = find<Widget>(list, "history-entry-" + std::to_string(id));
		ASSERT_NE(entry, nullptr);
		const auto button = find<Widget>(entry, "history-action-0");
		ASSERT_NE(button, nullptr);
		click(centreOf(button));

		EXPECT_EQ(runs, 1u);
	}

	TEST_F(NotificationHost, ToastCardMakesFromNoticeAndClickRunsAction) {
		auto ran = 0;
		auto history = 0;
		const auto notice = Notice {
			.id = 7uLL,
			.severity = NoticeSeverity::eInfo,
			.origin = NoticeOrigin::eUser,
			.title = "t",
			.actions = { NoticeAction { .label = "go", .run = [&] { ++ran; } } },
			.posted = Clock::now()
		};
		const auto card = ToastCard::make(center, notice, [&] { ++history; });

		EXPECT_EQ(card->noticeId(), 7uLL);
		EXPECT_EQ(card->getName(), "toast-7");
		EXPECT_NE(find<Widget>(card, "toast-action-0"), nullptr);

		const auto up = engine::input::event::MouseButtonEvent { math::ivec2 { 0 }, leftButton, false, 0u };
		EXPECT_TRUE(card->invokeOnMouseButtonUp(up).isConsumed());
		EXPECT_EQ(ran, 0);
		card->state().set(WidgetStateFlagBits::ePress);
		EXPECT_TRUE(card->invokeOnMouseButtonUp(up).isConsumed());
		EXPECT_EQ(ran, 1);
		EXPECT_EQ(history, 0);
	}

	TEST_F(NotificationHost, ToastCardDismissButtonDismissesAndPlainClickOpensHistory) {
		auto history = 0;
		const auto id = post("plain");
		const auto card = ToastCard::make(center, center.history().back(), [&] { ++history; });

		const auto dismiss = find<ActionButton>(card, "toast-dismiss-" + std::to_string(id));
		ASSERT_NE(dismiss, nullptr);
		ASSERT_FALSE(center.visible().empty());
		dismiss->onClick();
		EXPECT_TRUE(center.visible().empty());

		const auto up = engine::input::event::MouseButtonEvent { math::ivec2 { 0 }, leftButton, false, 0u };
		card->state().set(WidgetStateFlagBits::ePress);
		card->invokeOnMouseButtonUp(up);
		EXPECT_EQ(history, 1);
	}
}
