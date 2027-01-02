#include "pch.h"

/**/

#include <cstdio>
#include <cstdlib>

#include "TestCompScheduler.hpp"
#include "TestSchedulerEngine.hpp"

import Engine.Common;
import Engine.Scheduler;

using namespace hg::engine::scheduler;
using namespace hg;

namespace SchedulerModule {
	struct KeyK;
}

namespace hg::engine::scheduler::graph {
	template <>
	struct access_resource<SchedulerModule::KeyK> : std::true_type {};
}

namespace SchedulerModule {
	namespace {
		void withComposite(std::function<void(ref<CompositePipeline>)>&& callback_, const u32 workers_ = 1uL) {
			auto engine = make_uptr<test::TestSchedulerEngine>(workers_);
			engine->preInit();
			engine->init();
			engine->postInit();
			engine->start();

			auto* const scheduler = static_cast<ptr<hg::engine::TestCompScheduler>>(std::addressof(*engine::Scheduler::get()));
			CompositePipeline composite { scheduler->testGetSchedule() };

			callback_(composite);

			engine->stop();
			engine->shutdown();
			engine->exit();
		}

		// Runs fn_ on the calling thread; aborts the run instead of hanging when it takes longer than 2 s.
		void withWatchdog(std::function<void()>&& fn_) {
			std::atomic_bool finished { false };
			std::thread watchdog {
				[&finished] {
					const auto until = std::chrono::steady_clock::now() + std::chrono::seconds { 2 };
					while (not finished.load()) {
						if (std::chrono::steady_clock::now() > until) {
							std::fputs("watchdog: timed out after 2 s", stderr);
							std::abort();
						}
						std::this_thread::sleep_for(std::chrono::milliseconds { 1 });
					}
				}
			};
			fn_();
			finished.store(true);
			watchdog.join();
		}

		class TestStage final :
			public PipelineStage {
		public:
			TestStage(
				const string_view name_,
				const graph::StageDecl decl_,
				std::function<void()> body_ = {},
				const ptr<const StagePipeline> pipeline_ = nullptr
			) :
				PipelineStage(AssocKey<StageIdentifier>::from(string { name_ }), pipeline_),
				_name(name_),
				_decl(decl_),
				_body(std::move(body_)) {
				// the decl views the owned name, so callers may pass temporaries
				_decl.name = _name;
			}

			~TestStage() noexcept override = default;

			std::function<void()> onDispatch {};

		private:
			string _name;
			graph::StageDecl _decl;
			std::function<void()> _body;

		public:
			void staticDispatch(cref<StaticStageDispatcher>) override {}

			void dynamicDispatch(cref<DynamicStageDispatcher> dispatcher_) override {
				if (onDispatch) {
					onDispatch();
				}
				if (_body) {
					// requests a lane the slot must override
					dispatcher_.enqueue(task::make_task([this] { _body(); }, Lane::eBackground));
				}
			}

			[[nodiscard]] graph::StageDecl decl() const noexcept override { return _decl; }
		};

		[[nodiscard]] uptr<PipelineStage> makeStage(const string_view name_, const ptr<const StagePipeline> pipeline_ = nullptr) {
			return make_uptr<TestStage>(name_, graph::StageDecl {}, std::function<void()> {}, pipeline_);
		}

		class TestPipeline final :
			public StagePipeline {
		public:
			explicit TestPipeline(const string_view name_) :
				StagePipeline(AssocKey<string>::from(string { name_ })) {}

			~TestPipeline() override = default;

			void mount(ref<StageRegister> register_) override {
				for (const auto& name : stageNames) {
					stageRefs.emplace_back(
						register_.registerStage(makeStage(name, this))
					);
				}
				for (auto& stage : stages) {
					stageNames.push_back(stage->stageIdentifier().value);
					stageRefs.emplace_back(register_.registerStage(std::move(stage)));
				}
				stages.clear();
			}

			void dismount(ref<StageRegister> register_) override {
				for (auto& stage : stageRefs) {
					if (stage == None) {
						continue;
					}

					register_.removeStage(std::exchange(stage, None).value());
				}
			}

			Vector<Opt<ref<const Stage>>> stageRefs {};
			Vector<string> stageNames {};
			Vector<uptr<PipelineStage>> stages {};
		};

		constexpr string_view nameA = "::test::A";
		constexpr string_view nameB = "::test::B";
		constexpr string_view nameC = "::test::C";
		constexpr string_view nameD = "::test::D";
		constexpr string_view nameE = "::test::E";
		constexpr string_view nameS = "::test::S";

		constexpr std::array<string_view, 1> afterA { nameA };
		constexpr std::array<string_view, 1> afterB { nameB };
		constexpr std::array<string_view, 1> afterE { nameE };
		constexpr std::array<string_view, 2> afterBC { nameB, nameC };

		struct DiamondBodies {
			std::function<void()> a;
			std::function<void()> b;
			std::function<void()> c;
			std::function<void()> d;
		};

		// A -> {B, C} -> D
		void addDiamond(ref<CompositePipeline> composite_, DiamondBodies bodies_) {
			auto pipeline = make_uptr<TestPipeline>("::test::diamond");
			pipeline->stages.push_back(make_uptr<TestStage>(nameA, graph::StageDecl {}, std::move(bodies_.a)));
			pipeline->stages.push_back(make_uptr<TestStage>(nameB, graph::StageDecl { .after = afterA }, std::move(bodies_.b)));
			pipeline->stages.push_back(make_uptr<TestStage>(nameC, graph::StageDecl { .after = afterA }, std::move(bodies_.c)));
			pipeline->stages.push_back(make_uptr<TestStage>(nameD, graph::StageDecl { .after = afterBC }, std::move(bodies_.d)));
			(void)composite_.addPipeline(std::move(pipeline));
		}

		struct OrderLog {
			concurrent::SpinMutex mtx;
			Vector<string> entries;

			void push(const string_view entry_) {
				concurrent::SpinLock lck { mtx };
				entries.emplace_back(entry_);
			}
		};

		[[nodiscard]] s64 indexOf(ref<const Vector<string>> entries_, const string_view entry_) {
			const auto where = std::ranges::find(entries_, entry_);
			return where == entries_.end() ? -1LL : static_cast<s64>(where - entries_.begin());
		}
	}

	TEST(CompositePipelineTest, SetupAndDestroyEmpty) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				composite_.setup();
				composite_.destroy();
			}
		);
	}

	TEST(CompositePipelineTest, RegisteredStageIsQueryable) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				EXPECT_FALSE(composite_.getStage("::test::a").has_value());

				const auto stage = composite_.registerStage(makeStage("::test::a"));

				ASSERT_TRUE(stage.has_value());
				EXPECT_EQ(stage->getIdentifier(), "::test::a");
				EXPECT_TRUE(composite_.getStage("::test::a").has_value());
				EXPECT_FALSE(composite_.getStage("::test::other").has_value());
			}
		);
	}

	TEST(CompositePipelineTest, DuplicateRegistrationSharesStage) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				const auto first = composite_.registerStage(makeStage("::test::a"));
				const auto second = composite_.registerStage(makeStage("::test::a"));

				ASSERT_TRUE(first.has_value());
				ASSERT_TRUE(second.has_value());
				EXPECT_EQ(std::addressof(first.value()), std::addressof(second.value()));
			}
		);
	}

	TEST(CompositePipelineTest, StageIsReferenceCounted) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				auto stage = composite_.registerStage(makeStage("::test::a"));
				(void)composite_.registerStage(makeStage("::test::a"));

				composite_.removeStage(stage.value());
				EXPECT_TRUE(composite_.getStage("::test::a").has_value());

				composite_.removeStage(stage.value());
				EXPECT_FALSE(composite_.getStage("::test::a").has_value());
			}
		);
	}

	TEST(CompositePipelineTest, RemoveUnknownStageIsDeath) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				const auto& pseudoStage = *static_cast<ptr<Stage>>(nullptr);
				EXPECT_DEATH(composite_.removeStage(pseudoStage), "");
			}
		);
	}

	TEST(CompositePipelineTest, PipelineStagesMountOnSetup) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				auto pipeline = make_uptr<TestPipeline>("::test::pipeline");
				pipeline->stageNames = { "::test::p::begin", "::test::p::end" };
				const auto* const raw = pipeline.get();

				const auto added = composite_.addPipeline(std::move(pipeline));
				EXPECT_EQ(added, raw);
				EXPECT_FALSE(composite_.getStage("::test::p::begin").has_value());

				composite_.setup();

				EXPECT_TRUE(composite_.getStage("::test::p::begin").has_value());
				EXPECT_TRUE(composite_.getStage("::test::p::end").has_value());
				composite_.destroy();
			}
		);
	}

	TEST(CompositePipelineTest, DestroyDismountsPipelineStages) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				auto pipeline = make_uptr<TestPipeline>("::test::pipeline");
				pipeline->stageNames = { "::test::p::only" };
				(void)composite_.addPipeline(std::move(pipeline));
				composite_.setup();
				ASSERT_TRUE(composite_.getStage("::test::p::only").has_value());

				composite_.destroy();

				EXPECT_FALSE(composite_.getStage("::test::p::only").has_value());
			}
		);
	}

	TEST(CompositePipelineTest, RemovedPipelineIsNotMounted) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				auto pipeline = make_uptr<TestPipeline>("::test::pipeline");
				pipeline->stageNames = { "::test::p::only" };
				const auto added = composite_.addPipeline(std::move(pipeline));

				composite_.removePipeline(const_cast<ptr<StagePipeline>>(added));
				composite_.setup();

				EXPECT_FALSE(composite_.getStage("::test::p::only").has_value());
				composite_.destroy();
			}
		);
	}

	TEST(CompositePipelineTest, SharedStageAcrossPipelinesSurvivesOneDismount) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				auto a = make_uptr<TestPipeline>("::test::a");
				a->stageNames = { "::test::shared" };
				auto b = make_uptr<TestPipeline>("::test::b");
				b->stageNames = { "::test::shared" };
				(void)composite_.addPipeline(std::move(a));
				const auto bPtr = composite_.addPipeline(std::move(b));
				composite_.setup();

				const_cast<ptr<StagePipeline>>(bPtr)->dismount(composite_);

				EXPECT_TRUE(composite_.getStage("::test::shared").has_value());
				composite_.destroy();
				EXPECT_FALSE(composite_.getStage("::test::shared").has_value());
			}
		);
	}

	TEST(CompositePipelineTest, MergedStageUnionsDeclarations) {
		Schedule schedule {};
		schedule.setup(4uL, LanePolicyConfig {});
		CompositePipeline composite { &schedule };

		auto first = make_uptr<TestPipeline>("::test::first");
		first->stages.push_back(make_uptr<TestStage>(nameE, graph::StageDecl {}));
		first->stages.push_back(make_uptr<TestStage>(nameS, graph::StageDecl {}));
		auto second = make_uptr<TestPipeline>("::test::second");
		second->stages.push_back(make_uptr<TestStage>(nameS, graph::StageDecl { .after = afterE }));
		(void)composite.addPipeline(std::move(first));
		(void)composite.addPipeline(std::move(second));

		composite.setup();

		const auto& graph = composite.graph();
		ASSERT_EQ(graph.nodes.size(), 2uLL);
		const auto merged = std::ranges::find(graph.nodes, string { nameS }, &graph::Graph::Node::name);
		ASSERT_NE(merged, graph.nodes.end());
		EXPECT_EQ(merged->predecessors, 1u);
		composite.destroy();
	}

	TEST(CompositePipelineTest, MergedStageWritesConflict) {
		const graph::AccessKey writesK[] { graph::AccessKey::of<KeyK>() };
		constexpr string_view nameR = "::test::R";

		Schedule schedule {};
		schedule.setup(4uL, LanePolicyConfig {});
		CompositePipeline composite { &schedule };

		// only the second S registration writes K; the merged S must carry it and conflict with the unordered reader R
		auto first = make_uptr<TestPipeline>("::test::first");
		first->stages.push_back(make_uptr<TestStage>(nameS, graph::StageDecl {}));
		first->stages.push_back(make_uptr<TestStage>(nameR, graph::StageDecl { .reads = writesK }));
		auto second = make_uptr<TestPipeline>("::test::second");
		second->stages.push_back(make_uptr<TestStage>(nameS, graph::StageDecl { .writes = writesK }));
		(void)composite.addPipeline(std::move(first));
		(void)composite.addPipeline(std::move(second));

		EXPECT_DEATH(composite.setup(), "");
	}

	TEST(CompositePipelineTest, MergedStageWithTwoGroupsDies) {
		Schedule schedule {};
		schedule.setup(4uL, LanePolicyConfig {});
		CompositePipeline composite { &schedule };

		auto first = make_uptr<TestPipeline>("::test::first");
		first->stages.push_back(make_uptr<TestStage>(nameS, graph::StageDecl {}));
		auto second = make_uptr<TestPipeline>("::test::second");
		second->stages.push_back(make_uptr<TestStage>(nameS, graph::StageDecl { .cacheGroup = CacheGroup::eSecond }));
		(void)composite.addPipeline(std::move(first));
		(void)composite.addPipeline(std::move(second));

		EXPECT_DEATH(composite.setup(), "");
	}

	TEST(CompositePipelineTest, StageRunsInItsDeclaredGroup) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic<CacheGroup> seenA { CacheGroup::eInherit };
				std::atomic<CacheGroup> seenB { CacheGroup::eInherit };
				std::atomic<CacheGroup> seenPushed { CacheGroup::eInherit };
				std::atomic<CacheGroup> seenC { CacheGroup::eInherit };
				std::atomic_bool pushed { false };
				Signal done {};

				const auto running = [] { return resolveCacheGroup(CacheGroup::eInherit); };

				auto pipeline = make_uptr<TestPipeline>("::test::groups");
				pipeline->stages.push_back(
					make_uptr<TestStage>(
						nameA,
						graph::StageDecl {},
						[&] {
							seenA.store(running());
							if (not pushed.exchange(true)) {
								const auto stage = composite_.getStage(string { nameB });
								composite_.pushTask(
									std::addressof(*stage), task::make_task([&] { seenPushed.store(running()); })
								);
							}
						}
					)
				);
				pipeline->stages.push_back(
					make_uptr<TestStage>(
						nameB,
						graph::StageDecl { .after = afterA, .cacheGroup = CacheGroup::eSecond },
						[&] { seenB.store(running()); }
					)
				);
				// B's completion starts C, which must not inherit B's group
				pipeline->stages.push_back(
					make_uptr<TestStage>(
						nameC,
						graph::StageDecl { .after = afterB },
						[&] {
							seenC.store(running());
							if (not done.isSet()) { done.set(); }
						}
					)
				);
				(void)composite_.addPipeline(std::move(pipeline));
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_EQ(seenA.load(), CacheGroup::eFirst);
				EXPECT_EQ(seenB.load(), CacheGroup::eSecond);
				EXPECT_EQ(seenPushed.load(), CacheGroup::eSecond);
				EXPECT_EQ(seenC.load(), CacheGroup::eFirst);
			}
		);
	}

	TEST(CompositePipelineTest, CompletedTaskDoesNotPassItsGroupOn) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic<CacheGroup> seenB { CacheGroup::eInherit };
				std::atomic_bool dispatchedOnFiber { false };
				std::atomic_bool staleTask { false };
				Signal done {};

				auto pipeline = make_uptr<TestPipeline>("::test::inherit");
				pipeline->stages.push_back(
					make_uptr<TestStage>(nameA, graph::StageDecl { .cacheGroup = CacheGroup::eSecond }, [] {})
				);
				auto second = make_uptr<TestStage>(
					nameB,
					graph::StageDecl { .after = afterA, .cacheGroup = CacheGroup::eInherit },
					[&] {
						if (not done.isSet()) {
							seenB.store(resolveCacheGroup(CacheGroup::eInherit));
							done.set();
						}
					}
				);
				// runs on the fiber which just completed and disposed the task of A
				second->onDispatch = [&] {
					if (const auto* const self = fiber::self::current(); self != nullptr) {
						dispatchedOnFiber.store(true);
						if (self->task != nullptr) {
							staleTask.store(true);
						}
					}
				};
				pipeline->stages.push_back(std::move(second));
				(void)composite_.addPipeline(std::move(pipeline));
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_TRUE(dispatchedOnFiber.load());
				EXPECT_FALSE(staleTask.load());
				EXPECT_EQ(seenB.load(), CacheGroup::eFirst);
			}
		);
	}

	TEST(CompositePipelineTest, DiamondRunsBothBranches) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				OrderLog log {};
				Signal cStarted {};
				Signal done {};
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [] {},
						.b = [&] {
							log.push("B-start");
							// yields the fiber; only returns once C ran beside B
							cStarted.wait();
							log.push("B-end");
						},
						.c = [&] {
							log.push("C-start");
							if (not cStarted.isSet()) { cStarted.set(); }
						},
						.d = [&] { if (not done.isSet()) { done.set(); } }
					}
				);
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				const auto bStart = indexOf(log.entries, "B-start");
				const auto cStart = indexOf(log.entries, "C-start");
				const auto bEnd = indexOf(log.entries, "B-end");
				// B and C may start in either order once more than one worker pops
				ASSERT_GE(bStart, 0LL);
				ASSERT_GE(cStart, 0LL);
				EXPECT_LT(cStart, bEnd);
			}
		);
	}

	TEST(CompositePipelineTest, DiamondRunsOnTwoWorkers) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic_bool bStarted { false };
				std::atomic_bool cStarted { false };
				Signal done {};
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [] {},
						// B and C spin on each other without parking, so both must be on a thread at once
						.b = [&] {
							bStarted.store(true);
							while (not cStarted.load()) { std::this_thread::yield(); }
						},
						.c = [&] {
							cStarted.store(true);
							while (not bStarted.load()) { std::this_thread::yield(); }
						},
						.d = [&] { if (not done.isSet()) { done.set(); } }
					}
				);
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_TRUE(bStarted.load());
				EXPECT_TRUE(cStarted.load());
			},
			2uL
		);
	}

	TEST(CompositePipelineTest, FanOutStressOnFourWorkers) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				constexpr u32 fanOut = 8uL;
				constexpr u32 targetFrames = 2000uL;

				std::array<string, fanOut> names {};
				std::array<string_view, fanOut> views {};
				for (u32 i = 0; i < fanOut; ++i) {
					names[i] = std::format("::test::B{}", i + 1uL);
					views[i] = names[i];
				}

				std::atomic<u32> fanCount { 0uL };
				std::atomic<u32> frames { 0uL };
				std::atomic<u32> mismatches { 0uL };
				Signal done {};

				// A -> {B1 ... B8} -> D
				auto pipeline = make_uptr<TestPipeline>("::test::fanout");
				pipeline->stages.push_back(make_uptr<TestStage>(nameA, graph::StageDecl {}, [] {}));
				for (const auto& name : names) {
					pipeline->stages.push_back(
						make_uptr<TestStage>(name, graph::StageDecl { .after = afterA }, [&] { fanCount.fetch_add(1uL); })
					);
				}
				pipeline->stages.push_back(
					make_uptr<TestStage>(
						nameD,
						graph::StageDecl { .after = views },
						[&] {
							const auto frame = frames.fetch_add(1uL) + 1uL;
							if (fanCount.load() != fanOut * frame) { mismatches.fetch_add(1uL); }
							if (frame == targetFrames) { done.set(); }
						}
					)
				);
				(void)composite_.addPipeline(std::move(pipeline));
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_GE(frames.load(), targetFrames);
				EXPECT_EQ(fanCount.load(), fanOut * frames.load());
				EXPECT_EQ(mismatches.load(), 0uL);
			},
			4uL
		);
	}

	TEST(CompositePipelineTest, SerialModeRunsInOrder) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				OrderLog log {};
				Signal done {};
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [&] { log.push(nameA); },
						.b = [&] { log.push(nameB); },
						.c = [&] { log.push(nameC); },
						.d = [&] {
							log.push(nameD);
							if (not done.isSet()) { done.set(); }
						}
					}
				);
				composite_.setup();
				composite_.setMaxInFlight(1uL);

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				const auto& graph = composite_.graph();
				ASSERT_EQ(graph.order.size(), 4uLL);
				ASSERT_GE(log.entries.size(), 4uLL);
				for (u64 i = 0; i < 4uLL; ++i) {
					EXPECT_EQ(log.entries[i], graph.nodes[graph.order[i]].name);
				}
			}
		);
	}

	TEST(CompositePipelineTest, EmptyStageRunsSuccessors) {
		Schedule schedule {};
		schedule.setup(4uL, LanePolicyConfig {});
		CompositePipeline composite { &schedule };

		std::atomic_bool ranA { false };
		std::atomic_bool ranD { false };
		auto pipeline = make_uptr<TestPipeline>("::test::empty");
		pipeline->stages.push_back(
			make_uptr<TestStage>(nameA, graph::StageDecl {}, [&] { ranA.store(true); })
		);
		pipeline->stages.push_back(make_uptr<TestStage>(nameE, graph::StageDecl { .after = afterA }));
		pipeline->stages.push_back(
			make_uptr<TestStage>(nameD, graph::StageDecl { .after = afterE }, [&] { ranD.store(true); })
		);
		(void)composite.addPipeline(std::move(pipeline));
		composite.setup();

		const auto runOne = [&schedule] {
			non_owning_rptr<const task::TaskDelegate> task = nullptr;
			Lane lane {};
			ASSERT_TRUE(schedule.pop(Schedule::time_point {}, task, lane));
			task->delegate();
		};

		withWatchdog(
			[&] {
				composite.start();
				runOne();
				EXPECT_TRUE(ranA.load());
				// E has no task: its dummy must be queued and complete through the slot
				runOne();
				EXPECT_FALSE(ranD.load());

				std::thread stopper { [&composite] { composite.stop(); } };
				while (not composite.isStopping()) { std::this_thread::yield(); }
				runOne();
				stopper.join();
			}
		);

		EXPECT_TRUE(ranD.load());
		composite.destroy();
	}

	TEST(CompositePipelineTest, TwoFramesRunEveryStageTwice) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::array<std::atomic<u32>, 4> counts {};
				Signal done {};
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [&] { counts[0].fetch_add(1); },
						.b = [&] { counts[1].fetch_add(1); },
						.c = [&] { counts[2].fetch_add(1); },
						.d = [&] {
							if (counts[3].fetch_add(1) + 1uL == 2uL) { done.set(); }
						}
					}
				);
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				const auto frames = counts[3].load();
				EXPECT_GE(frames, 2uL);
				EXPECT_EQ(counts[0].load(), frames);
				EXPECT_EQ(counts[1].load(), frames);
				EXPECT_EQ(counts[2].load(), frames);
			}
		);
	}

	TEST(CompositePipelineTest, StopReturnsAfterInFlightFrame) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				Signal release {};
				std::atomic<u32> ranD { 0uL };
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [&] { release.wait(); },
						.b = [] {},
						.c = [] {},
						.d = [&] { ranD.fetch_add(1); }
					}
				);
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						std::thread stopper { [&composite_] { composite_.stop(); } };
						while (not composite_.isStopping()) { std::this_thread::yield(); }
						release.set();
						stopper.join();
					}
				);
				composite_.destroy();

				EXPECT_EQ(ranD.load(), 1uL);
			}
		);
	}

	TEST(CompositePipelineTest, StopAndRestartTwice) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic<u32> frames { 0uL };
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [] {},
						.b = [] {},
						.c = [] {},
						.d = [&] { frames.fetch_add(1); }
					}
				);
				composite_.setup();

				u32 afterFirst = 0uL;
				withWatchdog(
					[&] {
						for (u32 cycle = 0uL; cycle < 2uL; ++cycle) {
							const auto before = frames.load();
							composite_.start();
							while (frames.load() == before) { std::this_thread::yield(); }
							composite_.stop();
							// the frame end clears _stopping before the release; a stale stoppedBit releases stop() early
							EXPECT_FALSE(composite_.isStopping());

							if (cycle == 0uL) {
								afterFirst = frames.load();
							}
						}
					}
				);
				composite_.destroy();

				EXPECT_GT(frames.load(), afterFirst);
			}
		);
	}

	TEST(CompositePipelineTest, RunBetweenFramesRunsNoStage) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic<u32> started { 0uL };
				std::atomic<u32> ended { 0uL };
				std::atomic<u32> stageRuns { 0uL };
				std::atomic_bool windowDone { false };
				std::atomic_flag firstSeen {};
				std::atomic_flag resumedSeen {};
				Signal firstFrame {};
				Signal resumed {};
				const auto run = [&] { stageRuns.fetch_add(1uL); };
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [&] {
							run();
							started.fetch_add(1uL);
						},
						.b = run,
						.c = run,
						.d = [&] {
							run();
							ended.fetch_add(1uL);
							if (not firstSeen.test_and_set()) { firstFrame.set(); }
							if (windowDone.load() && not resumedSeen.test_and_set()) { resumed.set(); }
						}
					}
				);
				composite_.setup();

				u32 inFn = 0uL;
				withWatchdog(
					[&] {
						composite_.start();
						firstFrame.wait();

						Signal posted {};
						auto postedAfterWindow = false;
						Signal closed {};
						exec(
							[&] {
								composite_.runBetweenFrames(
									[&] {
										// no frame is in flight: every started frame has ended
										EXPECT_EQ(started.load(), ended.load());
										inFn = ended.load();
										const auto before = stageRuns.load();

										// workers are alive meanwhile: a general-lane task completes, yet no stage ran
										Signal hopped {};
										exec(
											[&] {
												const auto stage = composite_.getStage(string { nameA });
												composite_.pushTask(std::addressof(*stage), task::make_task([&] {
													postedAfterWindow = windowDone.load();
													posted.set();
												}));
												hopped.set();
											}
										);
										hopped.wait();
										EXPECT_EQ(stageRuns.load(), before);
										windowDone.store(true);
									}
								);
								closed.set();
							}
						);
						closed.wait();

						// frames resume after the window
						resumed.wait();
						posted.wait();
						EXPECT_TRUE(postedAfterWindow);
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_GT(ended.load(), inFn);
			}
		);
	}

	TEST(CompositePipelineTest, StopAfterRunBetweenFramesStops) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic<u32> frames { 0uL };
				std::atomic_flag firstSeen {};
				Signal firstFrame {};
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [] {},
						.b = [] {},
						.c = [] {},
						.d = [&] {
							frames.fetch_add(1uL);
							if (not firstSeen.test_and_set()) { firstFrame.set(); }
						}
					}
				);
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						firstFrame.wait();
						composite_.runBetweenFrames([] {});
						composite_.stop();
						EXPECT_FALSE(composite_.isStopping());

						// no frame runs once stop() returned; checked before destroy, after a general-lane hop
						const auto stopped = frames.load();
						Signal hopped {};
						exec([&hopped] { hopped.set(); });
						hopped.wait();
						EXPECT_EQ(frames.load(), stopped);
					}
				);
				composite_.destroy();
			}
		);
	}

	TEST(CompositePipelineTest, StagePostFromWindowDies) {
		#if defined(NDEBUG)
		GTEST_SKIP() << "assertd is a no-op in release";
		#endif

		const auto postFromWindow = [] {
			withComposite(
				[](ref<CompositePipeline> composite_) {
					addDiamond(composite_, DiamondBodies { .a = [] {}, .b = [] {}, .c = [] {}, .d = [] {} });
					composite_.setup();

					withWatchdog(
						[&] {
							composite_.start();

							Signal windowDone {};
							exec(
								[&] {
									composite_.runBetweenFrames(
										[&] {
											const auto stage = composite_.getStage(string { nameA });
											composite_.pushTask(std::addressof(*stage), task::make_task([] {}));
										}
									);
									windowDone.set();
								}
							);
							windowDone.wait();
							composite_.stop();
						}
					);
					composite_.destroy();
				}
			);
		};
		EXPECT_DEATH(postFromWindow(), "");
	}

	TEST(CompositePipelineTest, ExecOnStageRunsNextFrame) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				std::atomic<u32> frame { 0uL };
				std::atomic<u32> seen { 0uL };
				std::atomic_bool pushed { false };
				Signal done {};
				addDiamond(
					composite_,
					DiamondBodies {
						.a = [&] { frame.fetch_add(1); },
						.b = [&] {
							if (pushed.exchange(true)) {
								return;
							}
							const auto stage = composite_.getStage(string { nameB });
							composite_.pushTask(
								std::addressof(stage.value()),
								task::make_task(
									[&] {
										seen.store(frame.load());
										done.set();
									}
								)
							);
						},
						.c = [] {},
						.d = [] {}
					}
				);
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_EQ(seen.load(), 2uL);
			}
		);
	}

	TEST(CompositePipelineTest, DynamicTaskOnWriterNeverOverlapsReader) {
		withComposite(
			[](ref<CompositePipeline> composite_) {
				const graph::AccessKey probeK[] { graph::AccessKey::of<KeyK>() };
				constexpr string_view nameW = "::test::W";
				constexpr string_view nameR = "::test::R";
				constexpr std::array<string_view, 1> afterW { nameW };

				std::atomic<u32> inReader { 0uL };
				std::atomic<u32> inWriter { 0uL };
				std::atomic<u32> observed { 0uL };
				std::atomic<u32> observedWriter { 0uL };
				std::atomic_bool dynamicDone { false };
				std::atomic_bool pushed { false };
				Signal done {};

				auto pipeline = make_uptr<TestPipeline>("::test::exclusion");
				// a dynamic task runs within W's slot and inherits its ordering against R (see MergedStageWritesConflict)
				// empty static body, mirrors the teardown stage
				pipeline->stages.push_back(make_uptr<TestStage>(nameW, graph::StageDecl { .writes = probeK }, [] {}));
				pipeline->stages.push_back(
					make_uptr<TestStage>(
						nameR,
						// explicit edge: conflicting keys without one are rejected by the graph builder
						graph::StageDecl { .after = afterW, .reads = probeK },
						[&] {
							inReader.fetch_add(1);
							const auto seenWriter = inWriter.load();
							if (seenWriter > observedWriter.load()) { observedWriter.store(seenWriter); }
							if (not pushed.exchange(true)) {
								const auto stage = composite_.getStage(string { nameW });
								composite_.pushTask(
									std::addressof(stage.value()),
									task::make_task(
										[&] {
											inWriter.fetch_add(1);
											const auto seenReader = inReader.load();
											if (seenReader > observed.load()) { observed.store(seenReader); }
											const auto wUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds { 1 };
											while (std::chrono::steady_clock::now() < wUntil) { std::this_thread::yield(); }
											inWriter.fetch_sub(1);
											dynamicDone.store(true);
										}
									)
								);
							}
							const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds { 1 };
							while (std::chrono::steady_clock::now() < until) { std::this_thread::yield(); }
							inReader.fetch_sub(1);
							// finish only once an R run followed the dynamic task, so its entry check ran
							if (dynamicDone.load() && not done.isSet()) { done.set(); }
						}
					)
				);
				(void)composite_.addPipeline(std::move(pipeline));
				composite_.setup();

				withWatchdog(
					[&] {
						composite_.start();
						done.wait();
						composite_.stop();
					}
				);
				composite_.destroy();

				EXPECT_EQ(observed.load(), 0uL);
				EXPECT_EQ(observedWriter.load(), 0uL);
			}
		);
	}

	TEST(CompositePipelineTest, EnqueueStampsFrameLane) {
		Schedule schedule {};
		schedule.setup(4uL, LanePolicyConfig {});
		CompositePipeline composite { &schedule };

		auto pipeline = make_uptr<TestPipeline>("::test::lane");
		pipeline->stages.push_back(make_uptr<TestStage>(nameA, graph::StageDecl {}, [] {}));
		(void)composite.addPipeline(std::move(pipeline));
		composite.setup();
		composite.start();

		non_owning_rptr<const task::TaskDelegate> task = nullptr;
		Lane lane {};
		ASSERT_TRUE(schedule.pop(Schedule::time_point {}, task, lane));
		EXPECT_EQ(task->lane(), Lane::eFrame);
		EXPECT_EQ(task->cacheGroup, CacheGroup::eFirst);
		EXPECT_FALSE(schedule.pop(Schedule::time_point {}, task, lane));
	}
}
