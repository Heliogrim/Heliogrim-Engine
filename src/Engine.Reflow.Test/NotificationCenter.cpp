#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Notification/NotificationCenter.hpp>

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

		struct Case {
			NoticeSeverity severity;
			std::chrono::milliseconds fade;
		};

		struct Harness {
			UiQueue queue;
			NotificationCenter center { queue };
			Clock::time_point t0 = Clock::time_point {} + 1000s;

			u64 post(
				const NoticeSeverity severity_ = NoticeSeverity::eInfo,
				const NoticeOrigin origin_ = NoticeOrigin::eUser,
				String group_ = {},
				sptr<NoticeProgress> progress_ = nullptr
			) {
				const auto id = center.post(
					Notice {
						.id = 0uLL,
						.severity = severity_,
						.origin = origin_,
						.title = "title",
						.description = "text",
						.actions = {},
						.progress = std::move(progress_),
						.group = std::move(group_),
						.posted = t0
					}
				);
				queue.drain();
				return id;
			}

			[[nodiscard]] bool isVisible(const u64 id_) const {
				const auto v = center.visible();
				return std::ranges::find(v, id_) != v.end();
			}
		};
	}

	TEST(NotificationCenter, AtMostThreeVisible) {
		auto f = Harness {};
		auto ids = Vector<u64> {};
		for (auto i = 0; i < 5; ++i) { ids.push_back(f.post()); }
		f.center.tick(f.t0);
		EXPECT_EQ(f.center.visible().size(), 3uz);
		// the newest three win; visible() stays oldest first
		EXPECT_FALSE(f.isVisible(ids[1]));
		EXPECT_TRUE(f.isVisible(ids[4]));
		EXPECT_EQ(f.center.visible().front(), ids[2]);
		// older ones surface once the newest fade
		f.center.tick(f.t0 + 4s);
		EXPECT_TRUE(f.isVisible(ids[1]));
	}

	TEST(NotificationCenter, TransientSeveritiesFadeOnTheirOwnTimer) {
		const auto cases = std::array<Case, 3> {
			Case { NoticeSeverity::eInfo, 4000ms },
			Case { NoticeSeverity::eSuccess, 4000ms },
			Case { NoticeSeverity::eWarning, 8000ms }
		};
		for (const auto& c : cases) {
			auto f = Harness {};
			const auto id = f.post(c.severity);
			f.center.tick(f.t0);
			f.center.tick(f.t0 + c.fade - 100ms);
			EXPECT_TRUE(f.isVisible(id));
			f.center.tick(f.t0 + c.fade);
			EXPECT_FALSE(f.isVisible(id));
		}
	}

	TEST(NotificationCenter, UserErrorStays) {
		auto f = Harness {};
		const auto id = f.post(NoticeSeverity::eError);
		f.center.tick(f.t0);
		f.center.tick(f.t0 + 1000s);
		EXPECT_TRUE(f.isVisible(id));
		f.center.dismiss(id);
		EXPECT_FALSE(f.isVisible(id));
	}

	TEST(NotificationCenter, BackgroundErrorOnlyCountsUnread) {
		auto f = Harness {};
		const auto id = f.post(NoticeSeverity::eError, NoticeOrigin::eBackground);
		f.center.tick(f.t0);
		EXPECT_FALSE(f.isVisible(id));
		EXPECT_EQ(f.center.unread(), 1u);
		EXPECT_EQ(f.center.history().size(), 1uz);
		f.center.markRead();
		EXPECT_EQ(f.center.unread(), 0u);
	}

	TEST(NotificationCenter, HoverPausesFade) {
		auto f = Harness {};
		const auto id = f.post(NoticeSeverity::eInfo);
		f.center.tick(f.t0);
		f.center.setHovered(id, true);
		f.center.tick(f.t0 + 3s);
		f.center.tick(f.t0 + 60s);
		EXPECT_TRUE(f.isVisible(id));
		f.center.setHovered(id, false);
		f.center.tick(f.t0 + 61s);
		f.center.tick(f.t0 + 64s);
		EXPECT_TRUE(f.isVisible(id));
		f.center.tick(f.t0 + 65s);
		EXPECT_FALSE(f.isVisible(id));
	}

	TEST(NotificationCenter, GroupUpdatesCount) {
		auto f = Harness {};
		const auto a = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g");
		const auto b = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g");
		const auto c = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "other");
		EXPECT_EQ(f.center.history().size(), 2uz);
		EXPECT_EQ(f.center.history().front().id, a);
		EXPECT_EQ(f.center.history().front().count, 2u);
		EXPECT_EQ(f.center.history().back().id, c);
		EXPECT_NE(a, b);
		EXPECT_EQ(f.center.history().front().title, "title");
		// an empty key never groups
		f.post();
		f.post();
		EXPECT_EQ(f.center.history().size(), 4uz);
	}

	TEST(NotificationCenter, PlayModeOnlyErrors) {
		auto f = Harness {};
		const auto info = f.post(NoticeSeverity::eInfo);
		const auto err = f.post(NoticeSeverity::eError);
		f.center.tick(f.t0);
		f.center.setPlayMode(true);
		EXPECT_FALSE(f.isVisible(info));
		EXPECT_TRUE(f.isVisible(err));
		f.center.setPlayMode(false);
		EXPECT_TRUE(f.isVisible(info));
	}

	TEST(NotificationCenter, HistoryCapDropsOldest) {
		auto f = Harness {};
		auto first = 0uLL;
		for (auto i = 0; i < 501; ++i) {
			const auto id = f.post();
			if (i == 0) { first = id; }
		}
		EXPECT_EQ(f.center.history().size(), 500uz);
		EXPECT_NE(f.center.history().front().id, first);
	}

	TEST(NotificationCenter, CompleteTurnsProgressIntoResult) {
		auto f = Harness {};
		const auto id = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, {}, std::make_shared<NoticeProgress>());
		f.center.tick(f.t0);
		f.center.tick(f.t0 + 100s);
		EXPECT_TRUE(f.isVisible(id));
		EXPECT_EQ(f.center.running().size(), 1uz);

		f.center.complete(id, NoticeSeverity::eSuccess, "done", "all fine");
		f.queue.drain();
		f.center.tick(f.t0 + 101s);
		const auto& n = f.center.history().front();
		EXPECT_EQ(n.severity, NoticeSeverity::eSuccess);
		EXPECT_EQ(n.title, "done");
		EXPECT_EQ(n.description, "all fine");
		EXPECT_EQ(n.progress, nullptr);
		EXPECT_TRUE(f.center.running().empty());
		f.center.tick(f.t0 + 104900ms);
		EXPECT_TRUE(f.isVisible(id));
		f.center.tick(f.t0 + 105s);
		EXPECT_FALSE(f.isVisible(id));
	}

	TEST(NotificationCenter, DismissedRunningProgressStaysInFooter) {
		auto f = Harness {};
		const auto id = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, {}, std::make_shared<NoticeProgress>());
		f.center.tick(f.t0);
		f.center.dismiss(id);
		EXPECT_FALSE(f.isVisible(id));
		const auto r = f.center.running();
		ASSERT_EQ(r.size(), 1uz);
		EXPECT_EQ(r.front(), id);
	}

	TEST(NotificationCenter, GroupReplacesContent) {
		auto f = Harness {};
		const auto a = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g");
		f.center.post(
			Notice {
				.severity = NoticeSeverity::eWarning,
				.origin = NoticeOrigin::eUser,
				.title = "new",
				.description = "newer",
				.group = "g"
			}
		);
		f.queue.drain();
		f.center.tick(f.t0);
		f.center.dismiss(a);
		EXPECT_FALSE(f.isVisible(a));
		f.center.post(Notice { .severity = NoticeSeverity::eWarning, .origin = NoticeOrigin::eUser, .title = "new", .group = "g" });
		f.queue.drain();
		const auto& n = f.center.history().front();
		EXPECT_EQ(n.severity, NoticeSeverity::eWarning);
		EXPECT_EQ(n.title, "new");
		EXPECT_EQ(n.count, 3u);
		EXPECT_TRUE(f.isVisible(a));
	}

	TEST(NotificationCenter, ActionsCappedAtTwo) {
		auto f = Harness {};
		auto actions = Vector<NoticeAction> {};
		for (auto i = 0; i < 4; ++i) { actions.push_back(NoticeAction { "a", [] {} }); }
		f.center.post(Notice { .origin = NoticeOrigin::eUser, .actions = std::move(actions) });
		f.queue.drain();
		EXPECT_EQ(f.center.history().front().actions.size(), 2uz);
	}

	TEST(NotificationCenter, DestroyedCentreIgnoresQueuedPosts) {
		auto queue = UiQueue {};
		{
			auto center = NotificationCenter { queue };
			const auto id = center.post(Notice { .origin = NoticeOrigin::eUser });
			center.complete(id, NoticeSeverity::eSuccess, "t", "d");
		}
		auto ran = 0;
		queue.post([&] { ++ran; });
		queue.drain();
		EXPECT_EQ(ran, 1);
	}

	TEST(NotificationCenter, GroupedProgressCompletesThroughSecondId) {
		auto f = Harness {};
		const auto a = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g", std::make_shared<NoticeProgress>());
		const auto b = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g", std::make_shared<NoticeProgress>());
		EXPECT_EQ(f.center.history().size(), 1uz);
		EXPECT_EQ(f.center.running().size(), 1uz);
		f.center.complete(b, NoticeSeverity::eSuccess, "done", "ok");
		f.queue.drain();
		EXPECT_TRUE(f.center.running().empty());
		EXPECT_EQ(f.center.history().front().id, a);
		EXPECT_EQ(f.center.history().front().title, "done");
	}

	TEST(NotificationCenter, GroupMergeKeepsRunningProgress) {
		auto f = Harness {};
		f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g", std::make_shared<NoticeProgress>());
		f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, "g");
		EXPECT_EQ(f.center.running().size(), 1uz);
	}

	TEST(NotificationCenter, CompleteBackgroundErrorCountsUnread) {
		auto f = Harness {};
		const auto id = f.post(NoticeSeverity::eInfo, NoticeOrigin::eBackground, {}, std::make_shared<NoticeProgress>());
		f.center.complete(id, NoticeSeverity::eError, "bad", "");
		f.queue.drain();
		EXPECT_EQ(f.center.unread(), 1u);
		f.center.tick(f.t0);
		EXPECT_FALSE(f.isVisible(id));
	}

	TEST(NotificationCenter, CompleteUserErrorReshowsDismissedCard) {
		auto f = Harness {};
		const auto a = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, {}, std::make_shared<NoticeProgress>());
		const auto b = f.post(NoticeSeverity::eInfo, NoticeOrigin::eUser, {}, std::make_shared<NoticeProgress>());
		f.center.dismiss(a);
		f.center.dismiss(b);
		f.center.complete(a, NoticeSeverity::eError, "bad", "");
		f.center.complete(b, NoticeSeverity::eSuccess, "ok", "");
		f.queue.drain();
		EXPECT_TRUE(f.isVisible(a));
		EXPECT_FALSE(f.isVisible(b));
	}

	TEST(NotificationCenter, SubscribeAcrossThreadsWhileNotifying) {
		auto f = Harness {};
		std::atomic<u32> calls { 0u };
		auto worker = std::thread { [&]() {
			for (auto i = 0; i < 2000; ++i) {
				const auto id = f.center.subscribe([&]() { calls.fetch_add(1u); });
				f.center.unsubscribe(id);
			}
		} };
		for (auto i = 0; i < 2000; ++i) { f.center.markRead(); }
		worker.join();
		EXPECT_EQ(f.center.subscriberCount(), 0uz);
	}
}
