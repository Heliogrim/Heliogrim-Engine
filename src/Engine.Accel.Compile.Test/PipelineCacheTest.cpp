#include "pch.h"

/**/

#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Async;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Logging;
import Engine.Scheduler;
import std;

using namespace hg::engine::accel;
using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

namespace {
	class FakePipeline final :
		public AccelerationPipeline {
	public:
		explicit FakePipeline(smr<const AccelerationEffect> effect_) :
			AccelerationPipeline(std::move(effect_)) {}
	};

	/** Counts creates; `gate` (when set) blocks every create until opened. */
	class FakeBackend final :
		public PipelineBackend {
	public:
		std::atomic<u32> creates { 0uL };
		std::atomic<u32> running { 0uL };
		std::atomic<u32> highWater { 0uL };
		std::atomic<u32> finished { 0uL };
		std::atomic<bool> gate { true };
		std::atomic<bool> fail { false };
		/** Fails only graphics creates. */
		std::atomic<bool> failGraphics { false };
		std::atomic<bool> throws { false };
		std::atomic<bool> failKey { false };
		std::atomic<u32> keyCalls { 0uL };
		std::atomic<PipelineKind> lastKeyKind { PipelineKind::eGraphics };
		std::atomic<PipelineKind> lastCreateKind { PipelineKind::eGraphics };

		/** Fills `capture` on a miss; counts requests that came with a stored artifact. */
		std::atomic<bool> capturing { false };
		std::atomic<u32> hits { 0uL };
		/** Reports a driver cache hit through the request's feedback. */
		std::atomic<bool> driverHit { false };
		/** Writes `feedbackMicros` into the feedback whenever set; `valid` follows `feedbackValid` alone. */
		std::atomic<u64> feedbackMicros { 0uLL };
		std::atomic<bool> feedbackValid { false };
		/** Treats a stored artifact as unusable: full compile, capture filled. */
		std::atomic<bool> rejectHit { false };
		/** The word a capture stores, and the first stage word of the last hit handed to `create`. */
		std::atomic<u32> captureWord { 1uL };
		std::atomic<u32> lastHitWord { 0uL };
		/** Blocks every `shaderKeyOf` until opened; a request that keys inline would never return while it is closed. */
		std::atomic<bool> keyGate { true };
		/** The material hash of the last `create`, 0 without one. */
		std::atomic<u64> lastMaterial { 0uLL };

		/** The lane each effect's create ran on, by effect name. */
		std::mutex laneLock;
		DenseMap<std::string, scheduler::Lane> lanes;

	public:
		[[nodiscard]] smr<const AccelerationPipeline> create(ref<const BackendRequest> request_) override {
			++creates;
			lastCreateKind = request_.kind;
			lastMaterial = request_.material.has_value() ? request_.material->set->hash() : 0uLL;

			if (const auto* const fiber = scheduler::fiber::self::current(); fiber != nullptr && fiber->task != nullptr) {
				auto guard = std::lock_guard<std::mutex> { laneLock };
				lanes[request_.effect->getName()] = fiber->task->lane();
			}

			const auto now = ++running;
			auto seen = highWater.load();
			while (now > seen && not highWater.compare_exchange_weak(seen, now)) {}
			while (not gate.load()) {
				std::this_thread::yield();
			}

			--running;
			++finished;

			if (driverHit.load() && request_.feedback != nullptr) {
				request_.feedback->valid = true;
				request_.feedback->driverCacheHit = true;
			}

			if (request_.feedback != nullptr) {
				if (feedbackMicros.load() != 0uLL) {
					request_.feedback->micros = feedbackMicros.load();
				}

				if (feedbackValid.load()) {
					request_.feedback->valid = true;
				}
			}

			if (throws.load()) {
				throw std::runtime_error { "backend failure" };
			}

			if (fail.load() || (failGraphics.load() && request_.kind == PipelineKind::eGraphics)) {
				return nullptr;
			}

			if (request_.hit != nullptr && not rejectHit.load()) {
				++hits;
				if (not request_.hit->stages.empty() && not request_.hit->stages.front().empty()) {
					lastHitWord = request_.hit->stages.front().front();
				}

			} else if (capturing.load() && request_.capture != nullptr) {
				request_.capture->stages.push_back(Vector<u32> { captureWord.load() });
				request_.capture->flags.push_back(StageFlagBits::eVertex);
			}

			return make_smr<FakePipeline>(request_.effect);
		}

		[[nodiscard]] Opt<lang::ir::PipelineKey> shaderKeyOf(ref<const BackendRequest> request_) override {
			++keyCalls;
			lastKeyKind = request_.kind;
			while (not keyGate.load()) {
				std::this_thread::yield();
			}

			if (failKey.load()) {
				return None;
			}

			auto key = lang::ir::PipelineKey {};
			key.follows = std::hash<std::string> {}(request_.effect->getName());
			if (request_.material.has_value()) {
				key.follows ^= request_.material->set->hash();
			}
			return SomeVal<lang::ir::PipelineKey>(std::move(key));
		}
	};

	[[nodiscard]] smr<const AccelerationEffect> effectOf(string name_) {
		return make_smr<AccelerationEffect>(Guid {}, std::move(name_), Vector<smr<Stage>> {});
	}

	[[nodiscard]] PassPipelineDesc descOf(smr<const AccelerationEffect> effect_, const u8 samples_ = 1u) {
		return PassPipelineDesc { .effect = std::move(effect_), .state = FixedState { .samples = samples_ } };
	}

	[[nodiscard]] MaterialFunctionSetRef materialOf(ptr<const char> name_) {
		auto mod = make_smr<lang::ir::Module>();
		mod->name = name_;
		return MaterialFunctionSetRef { make_smr<const MaterialFunctionSet>(std::move(mod)) };
	}

	using Cache = PipelineCache;

	template <typename Fn_>
	void withScheduler(Fn_&& fn_) {
		SchedulerModule::structuredRuntimeTest(
			4uL,
			[&](nmpt<Scheduler> scheduler_) { fn_(*scheduler_); }
		);
	}

	void waitFor(const FnRef<bool()> done_) {
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (not done_() && std::chrono::steady_clock::now() < until) {
			std::this_thread::yield();
		}

		ASSERT_TRUE(done_());
	}

	class FixedPolicy final :
		public VariantPolicy {
	public:
		Admission answer;
		u32 asked = 0uL;

	public:
		[[nodiscard]] Admission admit(ref<const PipelineStateKey>, ref<const VariantStats>) override {
			++asked;
			return answer;
		}
	};
}

namespace AccelCompile {
	/** The engine owns the logger lifecycle; hand the gate's logger back afterwards for later tests. */
	class PipelineCache :
		public ::testing::Test {
	public:
		void SetUp() override {
			Logger::destroy();
		}

		void TearDown() override {
			Logger::destroy();
			Logger::setup();
		}
	};

	TEST_F(PipelineCache, ComputeKindReachesBackendOnPrewarmAndVisible) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			auto a = descOf(effectOf("a"));
			a.kind = PipelineKind::eCompute;
			const auto handleA = cache.request(a, Urgency::ePrewarm);
			waitFor([&] { return backend.finished.load() == 1uL; });
			EXPECT_EQ(backend.lastKeyKind.load(), PipelineKind::eCompute);
			EXPECT_EQ(backend.lastCreateKind.load(), PipelineKind::eCompute);

			backend.lastKeyKind = PipelineKind::eGraphics;
			backend.lastCreateKind = PipelineKind::eGraphics;
			auto b = descOf(effectOf("b"));
			b.kind = PipelineKind::eCompute;
			const auto handleB = cache.request(b, Urgency::eVisible);
			waitFor([&] { return cache.resolve(handleB) != nullptr; });
			EXPECT_EQ(backend.lastKeyKind.load(), PipelineKind::eCompute);
			EXPECT_EQ(backend.lastCreateKind.load(), PipelineKind::eCompute);

			EXPECT_EQ(cache.request(a, Urgency::eVisible), handleA);
			EXPECT_EQ(backend.creates.load(), 2uL);
		});
	}

	TEST_F(PipelineCache, WorkGraphRequestFailsAndIsNotRetried) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			auto desc = descOf(effectOf("wg"));
			desc.kind = PipelineKind::eWorkGraph;
			const auto first = cache.request(desc, Urgency::eVisible);
			const auto second = cache.request(desc, Urgency::eVisible);
			EXPECT_EQ(first, second);
			EXPECT_EQ(cache.resolve(first), nullptr);
			EXPECT_EQ(backend.keyCalls.load(), 0uL);
			EXPECT_EQ(backend.creates.load(), 0uL);
			EXPECT_EQ(cache.counters().failures, 1uL);
		});
	}

	TEST_F(PipelineCache, WorkGraphPrewarmFailsOnceAndIsNotRetried) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			auto desc = descOf(effectOf("wg"));
			desc.kind = PipelineKind::eWorkGraph;
			const auto first = cache.request(desc, Urgency::ePrewarm);
			const auto second = cache.request(desc, Urgency::ePrewarm);
			EXPECT_EQ(first, second);
			EXPECT_EQ(cache.resolve(first), nullptr);
			/* the work-graph path never reaches the backend at all, not even once */
			EXPECT_EQ(backend.keyCalls.load(), 0uL);
			EXPECT_EQ(backend.creates.load(), 0uL);
			EXPECT_EQ(cache.counters().failures, 1uL);
		});
	}

	TEST_F(PipelineCache, WrongKindOnlyFailsItsOwnEntry) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.failGraphics = true;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			const auto asGraphics = descOf(effectOf("a"));
			const auto graphics = cache.request(asGraphics, Urgency::ePrewarm);
			waitFor([&] { return backend.finished.load() == 1uL; });

			auto asCompute = asGraphics;
			asCompute.kind = PipelineKind::eCompute;
			const auto compute = cache.request(asCompute, Urgency::ePrewarm);
			EXPECT_NE(graphics, compute);
			waitFor([&] { return cache.resolve(compute) != nullptr; });
			EXPECT_EQ(cache.resolve(graphics), nullptr);
		});
	}

	TEST_F(PipelineCache, RequestNeverCompilesInline) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			const auto handle = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			EXPECT_EQ(cache.resolve(handle), nullptr);

			backend.gate = true;
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, SameDescSharesEntry) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto effect = effectOf("a");

			const auto first = cache.request(descOf(effect), Urgency::ePrewarm);
			const auto second = cache.request(descOf(effect), Urgency::ePrewarm);
			EXPECT_EQ(first, second);
			EXPECT_NE(first, cache.request(descOf(effect, 4u), Urgency::ePrewarm));

			waitFor([&] { return backend.finished.load() == 2uL; });
			EXPECT_EQ(cache.counters().hitsT0, 1uLL);
		});
	}

	TEST_F(PipelineCache, FeaturesShareEntryUntilTheShaderKeyDiffers) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto effect = effectOf("a");

			auto featured = descOf(effect);
			featured.specialisation.features.push_back(engine::render::graph::feature("shadows"));
			EXPECT_EQ(cache.request(descOf(effect), Urgency::ePrewarm), cache.request(featured, Urgency::ePrewarm));

			waitFor([&] { return backend.finished.load() == 1uL; });
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, ParallelRequestsShareEntry) {
		// stress test; a model check of the request path is a follow-up
		for (auto round = 0uL; round < 50uL; ++round) {
			withScheduler([](ref<Scheduler> scheduler_) {
				auto backend = FakeBackend {};
				auto artifacts = ArtifactStore {};
				auto cache = Cache { scheduler_, backend, artifacts };
				const auto effect = effectOf("a");
				auto done = std::atomic<u32> { 0uL };
				std::array<std::atomic<u32>, 8> seen {};

				for (auto idx = 0uz; idx < seen.size(); ++idx) {
					scheduler_.exec(scheduler::task::make_task([&, idx] {
						seen[idx] = cache.request(descOf(effect), Urgency::eVisible).index;
						++done;
					}));
				}

				waitFor([&] { return done.load() == seen.size(); });

				for (const auto& index : seen) {
					EXPECT_EQ(index.load(), seen[0].load());
				}

				waitFor([&] { return cache.resolve(PipelineHandle { seen[0].load() }) != nullptr; });
				EXPECT_EQ(backend.creates.load(), 1uL);
			});
		}
	}

	TEST_F(PipelineCache, InflightCapHolds) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, nullptr, 2uL };

			for (auto idx = 0u; idx < 5u; ++idx) {
				std::ignore = cache.request(descOf(effectOf("a"), static_cast<u8>(1u << idx)), Urgency::ePrewarm);
			}

			waitFor([&] { return backend.running.load() == 2uL; });
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			EXPECT_EQ(backend.running.load(), 2uL);

			backend.gate = true;
			waitFor([&] { return backend.finished.load() == 5uL; });
			EXPECT_EQ(backend.highWater.load(), 2uL);
		});
	}

	TEST_F(PipelineCache, FallbackServedUntilReady) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			const auto base = cache.request(descOf(effectOf("base")), Urgency::eVisible);
			waitFor([&] { return cache.resolve(base) != nullptr; });
			const auto basePipeline = cache.resolve(base);

			backend.gate = false;
			auto desc = descOf(effectOf("variant"));
			desc.fallback = base;
			const auto variant = cache.request(desc, Urgency::eVisible);
			EXPECT_EQ(cache.resolve(variant), basePipeline);

			backend.gate = true;
			waitFor([&] { return cache.resolve(variant) != basePipeline; });
			EXPECT_NE(cache.resolve(variant), nullptr);
		});
	}

	TEST_F(PipelineCache, FailedServesFallbackAndNeverRetries) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			const auto base = cache.request(descOf(effectOf("base")), Urgency::eVisible);
			waitFor([&] { return cache.resolve(base) != nullptr; });

			backend.fail = true;
			auto desc = descOf(effectOf("broken"));
			desc.fallback = base;
			const auto broken = cache.request(desc, Urgency::eVisible);
			waitFor([&] { return backend.finished.load() == 2uL && cache.counters().failures == 1uLL; });

			EXPECT_EQ(cache.resolve(broken), cache.resolve(base));
			EXPECT_EQ(cache.request(desc, Urgency::eVisible), broken);
			EXPECT_EQ(cache.request(desc, Urgency::eVisible), broken);
			EXPECT_EQ(backend.creates.load(), 2uL);
			EXPECT_EQ(cache.counters().failures, 1uLL);
		});
	}

	TEST_F(PipelineCache, ThrowingBackendFailsEntryAndReleasesSlot) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			backend.throws = true;
			const auto broken = cache.request(descOf(effectOf("broken")), Urgency::eVisible);
			waitFor([&] { return cache.counters().failures == 1uLL; });
			EXPECT_EQ(cache.resolve(broken), nullptr);

			backend.throws = false;
			const auto next = cache.request(descOf(effectOf("next")), Urgency::eVisible);
			waitFor([&] { return cache.resolve(next) != nullptr; });
			// leaving the scope destructs the cache; it hangs when the failed run leaked its slot
		});
	}

	TEST_F(PipelineCache, FallbackOnlyPolicyNeverCompiles) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto policy = FixedPolicy {};
			policy.answer.admit = Admit::eFallbackOnly;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, &policy };

			const auto handle = cache.request(descOf(effectOf("a")), Urgency::ePrewarm);
			EXPECT_EQ(cache.request(descOf(effectOf("a")), Urgency::ePrewarm), handle);
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(20));

			EXPECT_EQ(backend.creates.load(), 0uL);
			EXPECT_EQ(policy.asked, 1uL);
			EXPECT_EQ(cache.resolve(handle), nullptr);
		});
	}

	TEST_F(PipelineCache, AliasSharesPipeline) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto policy = FixedPolicy {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, &policy };
			const auto effect = effectOf("a");

			const auto base = cache.request(descOf(effect, 1u), Urgency::ePrewarm);

			auto target = PipelineStateKey {};
			target.shaders = *backend.shaderKeyOf(BackendRequest { .effect = effect, .state = descOf(effect, 1u).state });
			target.state = descOf(effect, 1u).state;
			policy.answer = Admission { .admit = Admit::eAlias, .alias = target };
			const auto aliased = cache.request(descOf(effect, 2u), Urgency::ePrewarm);

			EXPECT_EQ(aliased, base);
			waitFor([&] { return cache.resolve(base) != nullptr; });
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, AliasToMissingKeyCompilesOwnKey) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto policy = FixedPolicy {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, &policy };
			const auto effect = effectOf("a");

			auto missing = PipelineStateKey {};
			missing.shaders.follows = 42uLL;
			policy.answer = Admission { .admit = Admit::eAlias, .alias = missing };

			const auto handle = cache.request(descOf(effect, 1u), Urgency::ePrewarm);
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_EQ(backend.creates.load(), 1uL);

			// no entry exists for the alias key: a second desc gets its own entry rather than the alias
			const auto other = cache.request(descOf(effect, 2u), Urgency::ePrewarm);
			EXPECT_NE(other, handle);
			waitFor([&] { return backend.finished.load() == 2uL; });
			EXPECT_EQ(backend.creates.load(), 2uL);
		});
	}

	TEST_F(PipelineCache, HitSkipsShaderKey) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto effect = effectOf("a");

			const auto first = cache.request(descOf(effect), Urgency::ePrewarm);
			EXPECT_EQ(cache.request(descOf(effect), Urgency::ePrewarm), first);
			EXPECT_EQ(backend.keyCalls.load(), 1uL);
			waitFor([&] { return backend.finished.load() == 1uL; });
		});
	}

	TEST_F(PipelineCache, KeyFailureIsStoredAndNeverRetried) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.failKey = true;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto effect = effectOf("a");

			const auto first = cache.request(descOf(effect), Urgency::ePrewarm);
			EXPECT_EQ(cache.request(descOf(effect), Urgency::ePrewarm), first);
			EXPECT_EQ(backend.keyCalls.load(), 1uL);
			EXPECT_EQ(cache.resolve(first), nullptr);
			EXPECT_EQ(cache.counters().failures, 1uLL);
			EXPECT_EQ(backend.creates.load(), 0uL);
		});
	}

	TEST_F(PipelineCache, QueuedVisibleRunsOnInteractiveAfterPrewarm) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, nullptr, 1uL };

			std::ignore = cache.request(descOf(effectOf("p")), Urgency::ePrewarm);
			std::ignore = cache.request(descOf(effectOf("v")), Urgency::eVisible);
			waitFor([&] { return backend.running.load() == 1uL; });

			backend.gate = true;
			waitFor([&] { return backend.finished.load() == 2uL; });

			auto guard = std::lock_guard<std::mutex> { backend.laneLock };
			EXPECT_EQ(backend.lanes["p"], scheduler::Lane::eBackground);
			EXPECT_EQ(backend.lanes["v"], scheduler::Lane::eInteractive);
		});
	}

	TEST_F(PipelineCache, CompileWaitsForTheAttachedLoad) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			auto loaded = Promise<void> {};
			cache.attachLoad(loaded.future());
			// a failing assertion must not leave the cache dtor waiting on the load
			auto resolved = false;
			const auto resolveOnce = [&] {
				if (not resolved) {
					resolved = true;
					loaded.resolve();
				}
			};

			struct Guard {
				std::function<void()> fn;
				~Guard() { fn(); }
			} guard { resolveOnce };

			const auto handle = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
			EXPECT_EQ(backend.creates.load(), 0uL);

			resolveOnce();
			auto result = hg::await(cache.await(handle));
			ASSERT_TRUE(result.has_value());
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, BrokenLoadStartsCold) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			{
				auto loaded = Promise<void> {};
				cache.attachLoad(loaded.future());
			}

			const auto handle = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			auto result = hg::await(cache.await(handle));
			ASSERT_TRUE(result.has_value());
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, AwaitCompletesAtPublish) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			const auto handle = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			auto future = cache.await(handle);
			EXPECT_FALSE(future.isReady());

			backend.gate = true;
			auto result = hg::await(std::move(future));
			ASSERT_TRUE(result.has_value());
			EXPECT_NE(result.value(), nullptr);
		});
	}

	TEST_F(PipelineCache, DestroyWaitsForInflight) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			auto destroyed = std::atomic<bool> { false };
			auto artifacts = ArtifactStore {};
			auto cache = make_uptr<Cache>(scheduler_, backend, artifacts, nullptr, 1uL);

			std::ignore = cache->request(descOf(effectOf("a"), 1u), Urgency::eVisible);
			std::ignore = cache->request(descOf(effectOf("a"), 2u), Urgency::eVisible);
			waitFor([&] { return backend.running.load() == 1uL; });

			std::thread closer { [&] {
				cache.reset();
				destroyed = true;
			} };
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(30));
			EXPECT_FALSE(destroyed.load());

			backend.gate = true;
			closer.join();
			EXPECT_TRUE(destroyed.load());
			// the queued second entry is dropped, never created
			EXPECT_EQ(backend.creates.load(), 1uL);
			EXPECT_EQ(backend.running.load(), 0uL);
		});
	}

	TEST_F(PipelineCache, VisiblePreKeyMissIsKeyedOffTheCallingThread) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			backend.keyGate = false;
			// returns at once although keying is blocked, so it did not key inline
			const auto handle = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			EXPECT_EQ(backend.creates.load(), 0uL);
			backend.keyGate = true;

			auto result = hg::await(cache.await(handle));
			ASSERT_TRUE(result.has_value());
			EXPECT_NE(*result, nullptr);
			EXPECT_EQ(backend.keyCalls.load(), 1uL);
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, DeferredVisibleRequestForwardsToEqualKey) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto effect = effectOf("a");
			const auto twin = effectOf("a");

			backend.gate = false;
			const auto first = cache.request(descOf(effect), Urgency::ePrewarm);
			waitFor([&] { return backend.running.load() == 1uL; });
			// another effect object with the same shader key: a pre-key miss that is forwarded once keyed, while the target still compiles
			const auto second = cache.request(descOf(twin), Urgency::eVisible);
			EXPECT_NE(first, second);
			waitFor([&] { return backend.keyCalls.load() == 2uL; });

			auto future = cache.await(second);
			backend.gate = true;
			auto result = hg::await(std::move(future));
			ASSERT_TRUE(result.has_value());
			EXPECT_NE(*result, nullptr);
			EXPECT_EQ(*result, cache.resolve(first));
			EXPECT_EQ(cache.resolve(second), cache.resolve(first));
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, DeferredVisibleKeyFailureResolvesNullAndIsNotRetried) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.failKey = true;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto effect = effectOf("a");

			const auto handle = cache.request(descOf(effect), Urgency::eVisible);
			auto result = hg::await(cache.await(handle));
			ASSERT_TRUE(result.has_value());
			EXPECT_EQ(*result, nullptr);
			EXPECT_EQ(cache.counters().failures, 1uLL);

			EXPECT_EQ(cache.request(descOf(effect), Urgency::eVisible), handle);
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			EXPECT_EQ(backend.keyCalls.load(), 1uL);
			EXPECT_EQ(cache.counters().failures, 1uLL);
			EXPECT_EQ(backend.creates.load(), 0uL);
		});
	}

	TEST_F(PipelineCache, DeferredVisibleFallbackOnlyIsIndexed) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto policy = FixedPolicy {};
			policy.answer.admit = Admit::eFallbackOnly;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, &policy };

			const auto first = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			std::ignore = hg::await(cache.await(first));

			// another effect object with the same shader key: forwarded through the index, so the policy is not asked again
			const auto second = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			std::ignore = hg::await(cache.await(second));

			EXPECT_EQ(backend.keyCalls.load(), 2uL);
			EXPECT_EQ(policy.asked, 1uL);
			EXPECT_EQ(backend.creates.load(), 0uL);
			EXPECT_EQ(cache.resolve(second), nullptr);
		});
	}

	TEST_F(PipelineCache, DeferredVisibleAliasResolvesToTarget) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto policy = FixedPolicy {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts, &policy };
			const auto effect = effectOf("a");

			const auto base = cache.request(descOf(effect, 1u), Urgency::ePrewarm);
			auto baseResult = hg::await(cache.await(base));
			ASSERT_TRUE(baseResult.has_value());

			auto target = PipelineStateKey {};
			target.shaders = *backend.shaderKeyOf(BackendRequest { .effect = effect, .state = descOf(effect, 1u).state });
			target.state = descOf(effect, 1u).state;
			policy.answer = Admission { .admit = Admit::eAlias, .alias = target };

			const auto aliased = cache.request(descOf(effect, 2u), Urgency::eVisible);
			auto result = hg::await(cache.await(aliased));
			ASSERT_TRUE(result.has_value());
			EXPECT_NE(*result, nullptr);
			EXPECT_EQ(*result, *baseResult);
			EXPECT_EQ(cache.resolve(aliased), cache.resolve(base));
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, DeferredVisibleForwardsToReadyTarget) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };

			const auto first = cache.request(descOf(effectOf("a")), Urgency::ePrewarm);
			auto firstResult = hg::await(cache.await(first));
			ASSERT_TRUE(firstResult.has_value());
			ASSERT_NE(*firstResult, nullptr);

			const auto second = cache.request(descOf(effectOf("a")), Urgency::eVisible);
			EXPECT_NE(first, second);
			auto result = hg::await(cache.await(second));
			ASSERT_TRUE(result.has_value());
			EXPECT_EQ(*result, *firstResult);
			EXPECT_EQ(cache.resolve(second), cache.resolve(first));
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, DestroyDropsDeferredVisibleBehindBlockedCreate) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			auto destroyed = std::atomic<bool> { false };
			auto artifacts = ArtifactStore {};
			auto cache = make_uptr<Cache>(scheduler_, backend, artifacts, nullptr, 1uL);

			std::ignore = cache->request(descOf(effectOf("a")), Urgency::ePrewarm);
			waitFor([&] { return backend.running.load() == 1uL; });
			const auto queued = cache->request(descOf(effectOf("b")), Urgency::eVisible);
			// keyed only once it is taken, which the saturated cache defers
			auto future = cache->await(queued);
			EXPECT_EQ(backend.keyCalls.load(), 1uL);

			std::thread closer { [&] {
				cache.reset();
				destroyed = true;
			} };
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(30));
			EXPECT_FALSE(destroyed.load());

			backend.gate = true;
			closer.join();
			EXPECT_TRUE(destroyed.load());

			// Broken or a result, but it completes
			std::ignore = hg::await(std::move(future));
			EXPECT_EQ(backend.creates.load(), 1uL);
		});
	}

	TEST_F(PipelineCache, SecondCacheOverStoreHitsT1a) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto artifacts = ArtifactStore {};
			const auto effect = effectOf("a");
			{
				auto backend = FakeBackend {};
				backend.capturing = true;
				auto cache = Cache { scheduler_, backend, artifacts };
				const auto handle = cache.request(descOf(effect), Urgency::ePrewarm);
				waitFor([&] { return cache.resolve(handle) != nullptr; });
				EXPECT_EQ(backend.hits.load(), 0uL);
				EXPECT_EQ(cache.counters().hitsT1a, 0uLL);
			}

			EXPECT_EQ(artifacts.size(), 1uz);

			auto backend = FakeBackend {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto handle = cache.request(descOf(effect), Urgency::ePrewarm);
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_EQ(backend.hits.load(), 1uL);
			EXPECT_EQ(cache.counters().hitsT1a, 1uLL);
		});
	}

	TEST_F(PipelineCache, CountersTrackDriverHitFullCompileAndTimeToVariant) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.driverHit = true;
			backend.gate = false;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto handle = cache.request(descOf(effectOf("a")), Urgency::ePrewarm);
			const auto start = std::chrono::steady_clock::now();
			// shortcut: a sleep bounds the negative check, no hook says "not yet resolved"; replace once the cache exposes one
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			const auto held = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
			backend.gate = true;
			waitFor([&] { return cache.resolve(handle) != nullptr; });

			const auto counters = cache.counters();
			EXPECT_EQ(counters.driverCreates, 1uLL);
			EXPECT_EQ(counters.fullCompiles, 1uLL);
			EXPECT_EQ(counters.hitsT1a, 0uLL);
			EXPECT_EQ(counters.hitsT1bDriver, 1uLL);
			EXPECT_GE(counters.timeToVariantMicrosMax, static_cast<u64>(held.count()));
			EXPECT_EQ(counters.timeToVariantMicrosSum, counters.timeToVariantMicrosMax);
		});
	}

	TEST_F(PipelineCache, ValidFeedbackReplacesWallClockCreateMicros) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.feedbackMicros = 7uLL;
			backend.feedbackValid = true;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto handle = cache.request(descOf(effectOf("a")), Urgency::ePrewarm);
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_EQ(cache.counters().driverCreateMicrosMax, 7uLL);
		});
	}

	TEST_F(PipelineCache, InvalidFeedbackKeepsWallClockCreateMicros) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			backend.gate = false;
			backend.feedbackMicros = 7uLL;
			backend.feedbackValid = false;
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto handle = cache.request(descOf(effectOf("a")), Urgency::ePrewarm);
			// the cache's clock runs once the worker picked the job up, so the sleep starts inside the create, not at `request`
			waitFor([&] { return backend.creates.load() == 1uL; });
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			backend.gate = true;
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_GE(cache.counters().driverCreateMicrosMax, 20000uLL);
		});
	}

	TEST_F(PipelineCache, NoDriverHitFeedbackLeavesT1bUncounted) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto backend = FakeBackend {};
			auto artifacts = ArtifactStore {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto handle = cache.request(descOf(effectOf("a")), Urgency::ePrewarm);
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_EQ(cache.counters().hitsT1bDriver, 0uLL);
		});
	}

	TEST_F(PipelineCache, UnusableStoredArtifactIsReplacedByCapture) {
		withScheduler([](ref<Scheduler> scheduler_) {
			auto artifacts = ArtifactStore {};
			const auto effect = effectOf("a");
			{
				auto backend = FakeBackend {};
				backend.capturing = true;
				auto cache = Cache { scheduler_, backend, artifacts };
				const auto handle = cache.request(descOf(effect), Urgency::ePrewarm);
				waitFor([&] { return cache.resolve(handle) != nullptr; });
			}

			{
				auto backend = FakeBackend {};
				backend.capturing = true;
				backend.rejectHit = true;
				backend.captureWord = 2uL;
				auto cache = Cache { scheduler_, backend, artifacts };
				const auto handle = cache.request(descOf(effect), Urgency::ePrewarm);
				waitFor([&] { return cache.resolve(handle) != nullptr; });
				const auto counters = cache.counters();
				EXPECT_EQ(counters.hitsT1a, 0uLL);
				EXPECT_EQ(counters.fullCompiles, 1uLL);
				EXPECT_EQ(artifacts.size(), 1uz);
			}

			auto backend = FakeBackend {};
			auto cache = Cache { scheduler_, backend, artifacts };
			const auto handle = cache.request(descOf(effect), Urgency::ePrewarm);
			waitFor([&] { return cache.resolve(handle) != nullptr; });
			EXPECT_EQ(backend.hits.load(), 1uL);
			EXPECT_EQ(backend.lastHitWord.load(), 2uL);
		});
	}

	TEST_F(PipelineCache, CreateReceivesTheMaterial) {
		withScheduler([](ref<Scheduler> scheduler_) {
			for (const auto urgency : { Urgency::ePrewarm, Urgency::eVisible }) {
				auto backend = FakeBackend {};
				auto artifacts = ArtifactStore {};
				auto cache = Cache { scheduler_, backend, artifacts };

				auto desc = descOf(effectOf("a"));
				desc.material = materialOf("red");
				const auto handle = cache.request(desc, urgency);
				waitFor([&] { return cache.resolve(handle) != nullptr; });
				EXPECT_EQ(backend.lastMaterial.load(), desc.material->set->hash());
			}
		});
	}

	TEST_F(PipelineCache, MaterialsDoNotShareAPipeline) {
		withScheduler([](ref<Scheduler> scheduler_) {
			for (const auto urgency : { Urgency::ePrewarm, Urgency::eVisible }) {
				auto backend = FakeBackend {};
				auto artifacts = ArtifactStore {};
				auto cache = Cache { scheduler_, backend, artifacts };

				const auto effect = effectOf("a");
				auto red = descOf(effect);
				red.material = materialOf("red");
				auto blue = descOf(effect);
				blue.material = materialOf("blue");

				const auto handleRed = cache.request(red, urgency);
				const auto handleBlue = cache.request(blue, urgency);
				waitFor([&] { return cache.resolve(handleRed) != nullptr && cache.resolve(handleBlue) != nullptr; });
				EXPECT_NE(cache.resolve(handleRed), cache.resolve(handleBlue));
			}
		});
	}

	TEST_F(PipelineCache, EqualMaterialsShareAnEntry) {
		withScheduler([](ref<Scheduler> scheduler_) {
			for (const auto urgency : { Urgency::ePrewarm, Urgency::eVisible }) {
				auto backend = FakeBackend {};
				auto artifacts = ArtifactStore {};
				auto cache = Cache { scheduler_, backend, artifacts };

				const auto effect = effectOf("a");
				auto first = descOf(effect);
				first.material = materialOf("red");
				auto second = descOf(effect);
				second.material = materialOf("red");

				const auto handle = cache.request(first, urgency);
				EXPECT_EQ(cache.request(second, urgency), handle);
				waitFor([&] { return cache.resolve(handle) != nullptr; });
				EXPECT_EQ(backend.creates.load(), 1uL);
			}
		});
	}

	TEST_F(PipelineCache, NoMaterialKeepsItsEntry) {
		withScheduler([](ref<Scheduler> scheduler_) {
			for (const auto urgency : { Urgency::ePrewarm, Urgency::eVisible }) {
				auto backend = FakeBackend {};
				auto artifacts = ArtifactStore {};
				auto cache = Cache { scheduler_, backend, artifacts };

				const auto effect = effectOf("a");
				auto material = descOf(effect);
				material.material = materialOf("red");

				const auto none = cache.request(descOf(effect), urgency);
				const auto other = cache.request(material, urgency);
				EXPECT_EQ(cache.request(descOf(effect), urgency), none);
				EXPECT_NE(other, none);
				waitFor([&] { return cache.resolve(none) != nullptr && cache.resolve(other) != nullptr; });
			}
		});
	}
}
