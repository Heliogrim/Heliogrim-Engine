#include "pch.h"

/**/

#include <Engine.Common/__macro.hpp>

#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import Editor.Action;
import Editor.Scene.Actions;
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Pedantic.Resource;
import Engine.Scheduler;
import Heliogrim;
import std;

using namespace hg::editor;
using namespace hg;

namespace EditorAction {
	namespace {
		class ClaimAction :
			public DelegateAction {
		public:
			ClaimAction(Vector<ActionClaim> claims_, delegate_type fwd_, delegate_type bwd_) :
				DelegateAction(::hg::move(fwd_), ::hg::move(bwd_)),
				_claims(::hg::move(claims_)) {}

			void claims(ref<Vector<ActionClaim>> out_) const override {
				out_.insert(out_.end(), _claims.begin(), _claims.end());
				if (onClaims) {
					onClaims();
				}
			}

			std::function<void()> onClaims;

		private:
			Vector<ActionClaim> _claims;
		};

		// Applies fail; revoke is counted.
		class FailingAction :
			public DelegateAction {
		public:
			FailingAction(std::atomic_int& revoked_, std::atomic_int& undone_) :
				DelegateAction(delegate_type { [] {} }, delegate_type { [&undone_] { ++undone_; } }),
				_revoked(revoked_) {}

			Result<void, std::runtime_error> apply() override {
				return Unexpected { std::runtime_error { "fail" } };
			}

			Result<void, std::runtime_error> revoke() override {
				++_revoked;
				return Expected<void> {};
			}

		private:
			std::atomic_int& _revoked;
		};

		// Tracks how many bodies are inside at once; `other` counts a body of a group that must never overlap this one.
		struct Overlap {
			std::atomic_int cur { 0 };
			std::atomic_int max { 0 };
			std::atomic_int clash { 0 };
			std::atomic_int* other { nullptr };

			void body() {
				const auto now = ++cur;
				auto seen = max.load();
				while (now > seen && not max.compare_exchange_weak(seen, now)) {}
				for (u32 i = 0; i < 20; ++i) {
					if (other != nullptr && other->load() > 0) {
						++clash;
					}
					::hg::yield();
				}
				--cur;
			}
		};

		/**
		 * Aborts the process if the test does not finish in time: a hung task still holds references into the test's stack, so unwinding is not an option.
		 */
		class Watchdog {
		public:
			Watchdog() :
				_thread(
					[this](std::stop_token stop_) {
						std::unique_lock lck { _mtx };
						_cv.wait_for(lck, stop_, std::chrono::seconds(60), [] { return false; });
						if (not stop_.stop_requested()) {
							std::abort();
						}
					}
				) {}

			~Watchdog() {
				_thread.request_stop();
			}

		private:
			std::mutex _mtx;
			std::condition_variable_any _cv;
			std::jthread _thread;
		};

		[[nodiscard]] Arci<Action> make(Vector<ActionClaim> claims_, std::function<void()> fwd_, std::function<void()> bwd_ = [] {}) {
			return Arci<ClaimAction>::create(::hg::move(claims_), ::hg::move(fwd_), ::hg::move(bwd_)).template into<Action>();
		}

		constexpr auto W = ResourceAccessMode::eReadWrite;
		constexpr auto R = ResourceAccessMode::eRead;

		// Runs every job from its own task and waits for all of them.
		void runJobs(Vector<std::function<void()>> jobs_) {
			Watchdog dog {};
			engine::scheduler::JoinCounter joined { static_cast<u32>(jobs_.size()) };
			for (auto& job : jobs_) {
				engine::scheduler::exec(
					[&joined, job = ::hg::move(job)] {
						job();
						joined.done();
					}
				);
			}
			joined.wait();
		}

		void runAll(ref<ActionManager> mgr_, ref<Vector<Arci<Action>>> actions_) {
			Vector<std::function<void()>> jobs {};
			for (auto& action : actions_) {
				jobs.push_back([&mgr_, action = clone(action)] { mgr_.apply(clone(action)); });
			}
			runJobs(::hg::move(jobs));
		}

		// Both bodies pass only once each saw the other inside.
		struct Rendezvous {
			Signal a {}, b {};

			void meetA() {
				a.set();
				b.wait();
			}

			void meetB() {
				b.set();
				a.wait();
			}
		};

		void withManager(const std::function<void(ref<ActionManager>)>& test_) {
			ActionManager mgr { *engine::Engine::getEngine() };
			mgr.setup();
			test_(mgr);
			mgr.destroy();
		}

		UniquePtr<test::TestSchedulerEngine> runtime {};

		void startRuntime() {
			runtime = make_uptr<test::TestSchedulerEngine>(4u);
			runtime->preInit();
			runtime->init();
			runtime->postInit();
			runtime->start();
		}

		void stopRuntime() {
			runtime->stop();
			runtime->shutdown();
			runtime->exit();
			runtime.reset();
		}
	}

	class ActionClaims :
		public ::testing::Test {
	public:
		static void SetUpTestSuite() { startRuntime(); }

		static void TearDownTestSuite() { stopRuntime(); }
	};

	class ActionClaimsStress :
		public ::testing::TestWithParam<u32> {
	public:
		static void SetUpTestSuite() { startRuntime(); }

		static void TearDownTestSuite() { stopRuntime(); }
	};

	TEST_P(ActionClaimsStress, SameKeyWritersNeverOverlap) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Vector<Arci<Action>> actions {};
				for (u32 i = 0; i < GetParam(); ++i) {
					actions.push_back(make({ { 9, W } }, [&] { o.body(); }));
				}

				runAll(mgr_, actions);
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	TEST_P(ActionClaimsStress, OppositeDeclarationOrderNeverOverlapsOrDeadlocks) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Vector<Arci<Action>> actions {};
				// Every action writes key 31, so they are mutually exclusive; 30/32 only exercise the lock order.
				for (u32 i = 0; i < GetParam(); ++i) {
					actions.push_back(
						make(
							i % 2 == 0 ? Vector<ActionClaim> { { 30, W }, { 31, W }, { 32, R } } : Vector<ActionClaim> { { 32, W }, { 31, W }, { 30, R } },
							[&] { o.body(); }
						)
					);
				}

				runAll(mgr_, actions);
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	INSTANTIATE_TEST_SUITE_P(Counts, ActionClaimsStress, ::testing::Values(2u, 1000u));

	TEST_F(ActionClaims, DisjointWritersOverlap) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Rendezvous meet {};
				std::atomic_bool sawA { false }, sawB { false };
				Vector<Arci<Action>> actions {};
				actions.push_back(make({ { 1, W } }, [&] { meet.meetA(); sawB = true; }));
				actions.push_back(make({ { 2, W } }, [&] { meet.meetB(); sawA = true; }));

				runAll(mgr_, actions);
				EXPECT_TRUE(sawA.load());
				EXPECT_TRUE(sawB.load());
			}
		);
	}

	TEST_F(ActionClaims, ReadersOverlap) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Rendezvous meet {};
				std::atomic_bool sawA { false }, sawB { false };
				Vector<Arci<Action>> readers {};
				readers.push_back(make({ { 3, R } }, [&] { meet.meetA(); sawB = true; }));
				readers.push_back(make({ { 3, R } }, [&] { meet.meetB(); sawA = true; }));

				runAll(mgr_, readers);
				EXPECT_TRUE(sawA.load());
				EXPECT_TRUE(sawB.load());
			}
		);
	}

	TEST_F(ActionClaims, ReaderAndWriterDoNotOverlap) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Vector<Arci<Action>> mixed {};
				mixed.push_back(make({ { 3, R } }, [&] { o.body(); }));
				mixed.push_back(make({ { 3, W } }, [&] { o.body(); }));

				runAll(mgr_, mixed);
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, UndeclaredExcludesDeclared) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap undeclared {};
				Overlap declared {};
				undeclared.other = &declared.cur;
				declared.other = &undeclared.cur;

				Vector<Arci<Action>> actions {};
				actions.push_back(make({}, [&] { undeclared.body(); }));
				actions.push_back(make({ { 4, W } }, [&] { declared.body(); }));
				actions.push_back(make({ { 5, R } }, [&] { declared.body(); }));

				runAll(mgr_, actions);
				EXPECT_EQ(undeclared.max.load(), 1);
				EXPECT_EQ(undeclared.clash.load(), 0);
				EXPECT_EQ(declared.clash.load(), 0);
			}
		);
	}

	TEST_F(ActionClaims, DeclaredGlobalWriteExcludesDisjointWriter) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Vector<Arci<Action>> actions {};
				actions.push_back(make({ { 0, W } }, [&] { o.body(); }));
				actions.push_back(make({ { 5, W } }, [&] { o.body(); }));

				runAll(mgr_, actions);
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, DuplicateKeysMergeWriteWins) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Vector<Arci<Action>> actions {};
				actions.push_back(make({ { 8, R }, { 8, W } }, [&] { o.body(); }));
				actions.push_back(make({ { 8, W }, { 8, R } }, [&] { o.body(); }));

				runAll(mgr_, actions);
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, UndoDoesNotOverlapSameKeyApply) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Signal popped {};
				std::atomic_int claimCalls { 0 };

				auto a = make({ { 7, W } }, [] {}, [&] { o.body(); });
				static_cast<ClaimAction&>(*a).onClaims = [&] { if (++claimCalls == 2) { popped.set(); } };
				ASSERT_TRUE(mgr_.apply(clone(a)).has_value());

				Vector<std::function<void()>> jobs {};
				jobs.push_back([&] { EXPECT_TRUE(mgr_.undo().has_value()); });
				jobs.push_back(
					[&] {
						popped.wait();
						EXPECT_TRUE(mgr_.apply(make({ { 7, W } }, [&] { o.body(); })).has_value());
					}
				);
				runJobs(::hg::move(jobs));
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, ReapplyDoesNotOverlapSameKeyApply) {
		withManager(
			[](ref<ActionManager> mgr_) {
				Overlap o {};
				Signal popped {};
				std::atomic_int claimCalls { 0 };

				auto a = make({ { 7, W } }, [&] { o.body(); });
				static_cast<ClaimAction&>(*a).onClaims = [&] { if (++claimCalls == 3) { popped.set(); } };
				ASSERT_TRUE(mgr_.apply(clone(a)).has_value());
				ASSERT_TRUE(mgr_.undo().has_value());
				o.max = 0;

				Vector<std::function<void()>> jobs {};
				jobs.push_back([&] { EXPECT_TRUE(mgr_.reapply().has_value()); });
				jobs.push_back(
					[&] {
						popped.wait();
						EXPECT_TRUE(mgr_.apply(make({ { 7, W } }, [&] { o.body(); })).has_value());
					}
				);
				runJobs(::hg::move(jobs));
				EXPECT_EQ(o.max.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, UndoAfterFailedApplyDoesNotTouchFailedAction) {
		withManager(
			[](ref<ActionManager> mgr_) {
				std::atomic_int undoneA { 0 }, revoked { 0 }, undoneFailed { 0 };

				ASSERT_TRUE(mgr_.apply(make({}, [] {}, [&] { ++undoneA; })).has_value());
				ASSERT_FALSE(mgr_.apply(Arci<FailingAction>::create(revoked, undoneFailed).template into<Action>()).has_value());
				EXPECT_EQ(revoked.load(), 1);

				ASSERT_TRUE(mgr_.undo().has_value());
				EXPECT_EQ(undoneA.load(), 1);
				EXPECT_EQ(undoneFailed.load(), 0);
				EXPECT_FALSE(mgr_.undo().has_value());
			}
		);
	}

	TEST_F(ActionClaims, RefusedDelegateDoesNotPanic) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto undone = std::atomic_int { 0 };
				auto action = Arci<DelegateAction>::create(
					DelegateAction::fallible_type {
						[]() -> Result<void, std::runtime_error> { return Unexpected { std::runtime_error { "refused" } }; }
					},
					DelegateAction::fallible_type {
						[&undone]() -> Result<void, std::runtime_error> {
							++undone;
							return Expected<void> {};
						}
					}
				);

				const auto result = mgr_.apply(::hg::move(action));
				ASSERT_FALSE(result.has_value());
				EXPECT_STREQ(result.error().what(), "refused");

				EXPECT_FALSE(mgr_.undo().has_value());
				EXPECT_EQ(undone.load(), 0);
			}
		);
	}

	TEST_F(ActionClaims, RefusedUndoStaysInTheLog) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto calls = std::atomic_int { 0 };
				auto action = Arci<DelegateAction>::create(
					DelegateAction::fallible_type { []() -> Result<void, std::runtime_error> { return Expected<void> {}; } },
					DelegateAction::fallible_type {
						[&calls]() -> Result<void, std::runtime_error> {
							if (++calls == 1) {
								return Unexpected { std::runtime_error { "refused" } };
							}

							return Expected<void> {};
						}
					}
				);
				ASSERT_TRUE(mgr_.apply(::hg::move(action)).has_value());

				const auto refused = mgr_.undo();
				ASSERT_FALSE(refused.has_value());
				EXPECT_STREQ(refused.error().what(), "refused");

				EXPECT_TRUE(mgr_.undo().has_value());
				EXPECT_EQ(calls.load(), 2);
			}
		);
	}

	TEST_F(ActionClaims, ApplyAfterDestroyIsRejected) {
		ActionManager mgr { *engine::Engine::getEngine() };
		mgr.setup();
		mgr.destroy();

		EXPECT_FALSE(mgr.apply(make({}, [] {})).has_value());
	}

	TEST_F(ActionClaims, DestroyRacingApplyNeverAbortsAndDrains) {
		for (u32 round = 0; round < 20; ++round) {
			ActionManager mgr { *engine::Engine::getEngine() };
			mgr.setup();

			Watchdog dog {};
			constexpr u32 count = 64u;
			std::atomic_int running { 0 };
			std::atomic_int returned { 0 };
			Signal go {};
			engine::scheduler::JoinCounter joined { count + 1u };

			for (u32 i = 0; i < count; ++i) {
				engine::scheduler::exec(
					[&, i] {
						go.wait();
						auto action = make(
							{ { i % 4u, W } },
							[&] {
								++running;
								std::this_thread::yield();
								--running;
							}
						);
						const auto res = mgr.apply(::hg::move(action));
						(void)res;
						++returned;
						joined.done();
					}
				);
			}
			engine::scheduler::exec(
				[&] {
					go.wait();
					mgr.destroy();
					EXPECT_EQ(running.load(), 0);
					joined.done();
				}
			);

			go.set();
			joined.wait();
			EXPECT_EQ(returned.load(), static_cast<int>(count));
			EXPECT_EQ(running.load(), 0);
		}
	}

	TEST_F(ActionClaims, SaveLevelClaimsLevelAndAssetKey) {
		auto level = Arci<engine::core::Level>::create(generate_level_guid());
		const auto addr = reinterpret_cast<std::uintptr_t>(level.get());
		scene::actions::SaveLevel save { clone(level) };

		Vector<ActionClaim> claims {};
		save.claims(claims);

		ASSERT_EQ(claims.size(), 2uLL);
		EXPECT_EQ(claims[0].key, addr);
		EXPECT_EQ(claims[0].mode, R);
		EXPECT_NE(claims[1].key, addr);
		EXPECT_EQ(claims[1].mode, W);
	}

	TEST_F(ActionClaims, SaveLevelWithoutLevelClaimsNothing) {
		scene::actions::SaveLevel save { nullptr };

		Vector<ActionClaim> claims {};
		save.claims(claims);

		EXPECT_TRUE(claims.empty());
	}

	TEST_F(ActionClaims, ApplyDeferredWithoutModuleDropsAction) {
		withManager(
			[](ref<ActionManager>) {
				Watchdog dog {};
				Signal released {};
				std::atomic_int ran { 0 };
				// The deferred task owns the action; its destruction (dropped or run) is the completion signal.
				std::shared_ptr<void> sentinel { nullptr, [&released](void*) { released.set(); } };
				applyDeferred(make({}, [&ran, sentinel = ::hg::move(sentinel)] { ++ran; }));

				released.wait();
				EXPECT_EQ(ran.load(), 0);
			}
		);
	}

	TEST_F(ActionClaims, ApplyDeferredWithoutModuleReportsFailure) {
		withManager(
			[](ref<ActionManager>) {
				auto dog = Watchdog {};
				auto reported = Signal {};
				auto failed = std::atomic_bool { false };
				applyDeferred(
					make({}, [] {}),
					[&](ref<const Result<void, std::runtime_error>> result_) {
						failed = not result_.has_value();
						reported.set();
					}
				);

				reported.wait();
				EXPECT_TRUE(failed.load());
			}
		);
	}

	TEST_F(ActionClaims, ApplyDeferredWithModuleAppliesAndReportsSuccess) {
		auto dog = Watchdog {};

		auto& modules = engine::Engine::getEngine()->getModules();
		auto module = make_uptr<ActionManager>(*engine::Engine::getEngine());
		module->setup();
		std::ignore = modules.addSubModule(::hg::move(module));

		// Unregisters even when an assertion below returns early.
		const auto cleanup = std::shared_ptr<void> {
			nullptr,
			[&modules](void*) {
				auto registered = modules.getSubModule(ActionDepKey);
				EXPECT_NE(registered, nullptr);
				if (registered != nullptr) {
					EXPECT_TRUE(modules.removeSubModule(registered));
				}
			}
		};

		// Shared state: a timed-out wait leaves the late task writing to it, not to this frame.
		auto reported = std::make_shared<std::promise<void>>();
		auto ran = std::make_shared<std::atomic_int>(0);
		auto succeeded = std::make_shared<std::atomic_bool>(false);
		auto finished = reported->get_future();
		applyDeferred(
			make({}, [ran] { ++*ran; }),
			[reported, succeeded](ref<const Result<void, std::runtime_error>> result_) {
				*succeeded = result_.has_value();
				reported->set_value();
			}
		);
		ASSERT_EQ(finished.wait_for(std::chrono::seconds { 5 }), std::future_status::ready);
		EXPECT_TRUE(succeeded->load());
		EXPECT_EQ(ran->load(), 1);
	}

	TEST_F(ActionClaims, RefusedSaveThroughManagerReturnsError) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto level = Arci<engine::core::Level>::create(LevelGuid { 1u, 2u, 3u, 4uLL });
				level->markUnknownData();

				const auto result = mgr_.apply(Arci<scene::actions::SaveLevel>::create(::hg::move(level)));
				EXPECT_FALSE(result.has_value());
			}
		);
	}

	TEST_F(ActionClaims, FailedSaveAllThroughManagerReturnsError) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto levels = Vector<Arci<engine::core::Level>> {};
				for (const auto tag : { 1u, 2u }) {
					auto level = Arci<engine::core::Level>::create(LevelGuid { tag, 2u, 3u, 4uLL });
					level->markUnknownData();
					levels.emplace_back(::hg::move(level));
				}

				const auto result = mgr_.apply(Arci<scene::actions::SaveAllLevels>::create(::hg::move(levels)));
				EXPECT_FALSE(result.has_value());
			}
		);
	}

	TEST_F(ActionClaims, TryReadRunsWhenFree) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto ran = 0;
				EXPECT_TRUE(mgr_.tryRead(9, [&ran] { ++ran; }));
				EXPECT_EQ(ran, 1);
			}
		);
	}

	TEST_F(ActionClaims, TryReadIsRefusedWhileAnActionWrites) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto ran = std::atomic_int { 0 };
				auto during = std::atomic_bool { true };
				auto actions = Vector<Arci<Action>> {};
				actions.push_back(make({ { 9, W } }, [&] { during = mgr_.tryRead(9, [&ran] { ++ran; }); }));

				runAll(mgr_, actions);
				EXPECT_FALSE(during.load());
				EXPECT_EQ(ran.load(), 0);

				EXPECT_TRUE(mgr_.tryRead(9, [&ran] { ++ran; }));
				EXPECT_EQ(ran.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, TryReadIsRefusedWhileAnUnclaimedActionRuns) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto ran = std::atomic_int { 0 };
				auto during = std::atomic_bool { true };
				auto actions = Vector<Arci<Action>> {};
				actions.push_back(make({}, [&] { during = mgr_.tryRead(9, [&ran] { ++ran; }); }));

				runAll(mgr_, actions);
				EXPECT_FALSE(during.load());
				EXPECT_EQ(ran.load(), 0);
			}
		);
	}

	TEST_F(ActionClaims, TryReadSharesWithAReadingAction) {
		withManager(
			[](ref<ActionManager> mgr_) {
				auto ran = std::atomic_int { 0 };
				auto during = std::atomic_bool { false };
				auto actions = Vector<Arci<Action>> {};
				actions.push_back(make({ { 9, R } }, [&] { during = mgr_.tryRead(9, [&ran] { ++ran; }); }));

				runAll(mgr_, actions);
				EXPECT_TRUE(during.load());
				EXPECT_EQ(ran.load(), 1);
			}
		);
	}

	TEST_F(ActionClaims, TryReadIsRefusedAfterDestroy) {
		withManager(
			[](ref<ActionManager> mgr_) {
				mgr_.destroy();

				auto ran = 0;
				EXPECT_FALSE(mgr_.tryRead(9, [&ran] { ++ran; }));
				EXPECT_EQ(ran, 0);
			}
		);
	}

	TEST_F(ActionClaims, ActionWaitsForARunningRead) {
		withManager(
			[](ref<ActionManager> mgr_) {
				// A claimless action queues on the global key instead of the key of the read.
				for (const auto& claims : { Vector<ActionClaim> { { 9, W } }, Vector<ActionClaim> {} }) {
					auto reading = Signal {};
					auto readDone = std::atomic_bool { false };
					auto bodyRan = std::atomic_bool { false };
					auto ranAfterRead = std::atomic_bool { false };
					auto action = make(
						claims,
						[&] {
							ranAfterRead = readDone.load();
							bodyRan = true;
						}
					);

					const auto read = [&] {
						reading.set();

						// A further read is refused once the action is queued on the key.
						while (not bodyRan.load() && mgr_.tryRead(9, [] {})) {
							::hg::yield();
						}

						// Time for a read which wrongly let the action through to show.
						for (auto turn = 0; turn < 1000 && not bodyRan.load(); ++turn) {
							::hg::yield();
						}

						readDone = true;
					};

					runJobs(
						{
							[&] { EXPECT_TRUE(mgr_.tryRead(9, read)); },
							[&] {
								reading.wait();
								EXPECT_TRUE(mgr_.apply(clone(action)).has_value());
							}
						}
					);
					EXPECT_TRUE(ranAfterRead.load());
				}
			}
		);
	}
}
