#include "pch.h"

/**/

#include <Engine.Common/Managed/Rc.hpp>

import Engine.Common;
import Engine.Resource;
import std;

using namespace hg;
using namespace hg::engine::resource;

namespace ResourceModule {
	namespace {
		struct FakeSink final :
			RetireSink {
			std::vector<std::move_only_function<void()>> items;
			Vector<ptr<CopyOnWriteBase>> list;
			size_t unstagedCalls = 0;

			void defer(mref<std::move_only_function<void()>> item_) override {
				items.push_back(std::move(item_));
			}

			void staged(nmpt<CopyOnWriteBase> res_) override {
				if (std::ranges::find(list, res_.get()) == list.end()) {
					list.push_back(res_.get());
				}
			}

			void unstaged(nmpt<CopyOnWriteBase> res_) override {
				++unstagedCalls;
				std::erase(list, res_.get());
			}

			void run() {
				auto local = std::move(items);
				items.clear();
				for (auto& item : local) {
					item();
				}
			}
		};

		std::vector<int*> freed;

		void freeInt(ptr<int> value_) {
			freed.push_back(value_);
			delete value_;
		}

		[[nodiscard]] size_t freedCount(const int* value_) {
			return static_cast<size_t>(std::ranges::count(freed, value_));
		}
	}

	TEST(CopyOnWriteResource, StageIsInvisibleUntilPublish) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 };
		{
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, a, &freeInt };
			res.stage(b);
			EXPECT_EQ(res.peek(), a);
			res.publish();
			EXPECT_EQ(res.peek(), b);
		}
		sink->run();
	}

	TEST(CopyOnWriteResource, PublishDefersOldValue) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 };
		{
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, a, &freeInt };

			res.stage(b);
			EXPECT_TRUE(res.publish());
			EXPECT_TRUE(freed.empty());

			sink->run();
			ASSERT_EQ(freed.size(), 1u);
			EXPECT_EQ(freed.front(), a);
		}

		sink->run();
		EXPECT_EQ(freed.size(), 2u);
		EXPECT_EQ(freedCount(a), 1u);
		EXPECT_EQ(freedCount(b), 1u);
	}

	TEST(CopyOnWriteResource, SecondStageDefersFirst) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 };
		auto* c = new int { 3 };
		auto* res = new CopyOnWriteResource<int> { Arc<FakeSink> { sink }, a, &freeInt };

		res->stage(b);
		res->stage(c);
		EXPECT_EQ(sink->list.size(), 1u);
		sink->run();
		EXPECT_EQ(freed, std::vector<int*> { b });

		EXPECT_TRUE(res->publish());
		EXPECT_EQ(res->peek(), c);
		delete res;
		sink->run();
		EXPECT_EQ(freedCount(a), 1u);
		EXPECT_EQ(freedCount(b), 1u);
		EXPECT_EQ(freedCount(c), 1u);
	}

	TEST(CopyOnWriteResource, DestroyWithStagedValueUnregisters) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 }; {
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, a, &freeInt };
			res.stage(b);
			EXPECT_EQ(sink->list.size(), 1u);
		}

		EXPECT_EQ(sink->unstagedCalls, 1u);
		EXPECT_TRUE(sink->list.empty());
		sink->run();
		EXPECT_EQ(freed.size(), 2u);
		EXPECT_EQ(freedCount(a), 1u);
		EXPECT_EQ(freedCount(b), 1u);
	}

	TEST(CopyOnWriteResource, DetachHandsValueOverWithoutFreeing) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 };
		CopyOnWriteResource<int> dst { Arc<FakeSink> { sink }, a, &freeInt };
		{
			CopyOnWriteResource<int> src { Arc<FakeSink> { sink }, b, &freeInt };
			EXPECT_EQ(src.detach(), b);
			EXPECT_EQ(src.peek(), nullptr);
			dst.stage(b);
		}

		sink->run();
		EXPECT_TRUE(freed.empty());
		EXPECT_TRUE(dst.publish());
		EXPECT_EQ(dst.peek(), b);
		sink->run();
		EXPECT_EQ(freedCount(a), 1u);
		EXPECT_EQ(freedCount(b), 0u);
	}

	TEST(CopyOnWriteResource, PublishSkipsWhileGuardHeld) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 };
		{
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, a, &freeInt };
			res.stage(b); {
				auto guard = res.acquire(ResourceUsageFlag::eRead);
				EXPECT_FALSE(res.publish());
				EXPECT_EQ(res.peek(), a);
			}

			EXPECT_TRUE(res.publish());
			EXPECT_EQ(res.peek(), b);
			sink->run();
			EXPECT_EQ(freedCount(a), 1u);
		}

		sink->run();
		EXPECT_EQ(freedCount(a), 1u);
		EXPECT_EQ(freedCount(b), 1u);
	}

	// Stagers and an eWrite guard holder race the publishing tick thread; every value is freed exactly once.
	TEST(CopyOnWriteResource, StressStageAndGuardUnderPublish) {
		struct LockedSink final :
			RetireSink {
			std::mutex mtx;
			std::vector<std::move_only_function<void()>> items;

			void defer(mref<std::move_only_function<void()>> item_) override {
				std::scoped_lock lock { mtx };
				items.push_back(std::move(item_));
			}

			void staged(nmpt<CopyOnWriteBase>) override {}

			void unstaged(nmpt<CopyOnWriteBase>) override {}
		};

		constexpr size_t stagers = 4uz;
		constexpr size_t perStager = 2'000uz;

		freed.clear();
		auto sink = make_smr<LockedSink>();
		{
			CopyOnWriteResource<int> res { Arc<LockedSink> { sink }, new int { -1 }, &freeInt };
			std::atomic<bool> done { false };

			std::thread tick {
				[&] {
					while (not done.load()) {
						std::ignore = res.publish();
					}
					while (not res.publish()) {}
				}
			};
			std::thread holder {
				[&] {
					while (not done.load()) {
						auto guard = res.acquire(ResourceUsageFlag::eWrite);
					}
				}
			};

			std::vector<std::thread> threads {};
			for (size_t t = 0uz; t < stagers; ++t) {
				threads.emplace_back(
					[&, t] {
						for (size_t i = 0uz; i < perStager; ++i) {
							res.stage(new int { static_cast<int>(t * perStager + i) });
						}
					}
				);
			}
			for (auto& thread : threads) {
				thread.join();
			}
			done.store(true);
			tick.join();
			holder.join();
		}

		for (auto& item : sink->items) {
			item();
		}
		EXPECT_EQ(freed.size(), stagers * perStager + 1uz);
		std::ranges::sort(freed);
		EXPECT_EQ(std::ranges::adjacent_find(freed), freed.end());
	}

	TEST(CopyOnWriteResource, BorrowedValueIsNotFreed) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		int a = 1;
		int b = 2; {
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, &a, nullptr };
			res.stage(&b);
			res.publish();
		}
		sink->run();
		EXPECT_TRUE(freed.empty());
	}

	TEST(CopyOnWriteResource, AcquireReadsPublished) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		auto* a = new int { 1 };
		auto* b = new int { 2 };
		{
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, a, &freeInt };
			res.stage(b);
			EXPECT_TRUE(res.isLoaded()); {
				auto guard = res.acquire(ResourceUsageFlag::eRead);
				EXPECT_EQ(*static_cast<const int*>(guard.imm().get()), 1);
			}

			EXPECT_TRUE(res.publish()); {
				auto guard = res.acquire(ResourceUsageFlag::eRead);
				EXPECT_EQ(*static_cast<const int*>(guard.imm().get()), 2);
			}
		}

		sink->run();
		EXPECT_EQ(freed.size(), 2u);
		EXPECT_EQ(freedCount(a), 1u);
		EXPECT_EQ(freedCount(b), 1u);
	}

	TEST(CopyOnWriteResource, VersionCountsPublishes) {
		freed.clear();
		auto sink = make_smr<FakeSink>();
		{
			CopyOnWriteResource<int> res { Arc<FakeSink> { sink }, new int { 1 }, &freeInt };
			EXPECT_EQ(res.version(), 0uLL);

			EXPECT_TRUE(res.publish());
			EXPECT_EQ(res.version(), 0uLL) << "nothing staged, nothing published";

			res.stage(new int { 2 });
			EXPECT_EQ(res.version(), 0uLL) << "staged values are invisible";
			EXPECT_TRUE(res.publish());
			EXPECT_EQ(res.version(), 1uLL);
			EXPECT_TRUE(res.publish());
			EXPECT_EQ(res.version(), 1uLL);
		}
		sink->run();
	}
}
