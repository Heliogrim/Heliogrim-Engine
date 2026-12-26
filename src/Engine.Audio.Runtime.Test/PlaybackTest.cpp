#include <gtest/gtest.h>

/**/

#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Memory;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

import Engine.Observability;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		constexpr auto format = BlockFormat { .sampleRate = 48000u, .blockSize = 256u, .channels = 1u };

		constexpr auto frequency = 440.;

		struct SineGraph {
			sptr<const CompiledGraph> compiled;
			NodeId sine;
		};

		[[nodiscard]] SineGraph sineGraph(ref<memory::PagePool> pool_);

		[[nodiscard]] u64 metric(const std::string_view name_);

		struct Rig {
			explicit Rig(ref<const PlaybackLimits> limits_ = defaultPlaybackLimits) :
				queues(limits_),
				playback(pool, queues, defaultAudioConfig, format, limits_),
				mixer(queues, format, limits_) {}

		public:
			memory::PagePool pool { memory::Tag::eAudio };
			SineGraph graph = sineGraph(pool);

			CommandQueues queues;
			Playback playback;
			Mixer mixer;

		public:
			InstanceId play() {
				return playback.play(graph.compiled);
			}

			Vector<InstanceId> play(const u32 count_) {
				auto ids = Vector<InstanceId> {};
				for (auto i = 0u; i < count_; ++i) {
					ids.push_back(play());
				}
				return ids;
			}

			Vector<f32> render(const u32 blocks_ = 1u) {
				return OfflineDevice { format }.render(mixer, blocks_);
			}

			void renderAt(const AudioClock::time_point outputAt_) {
				auto block = std::array<f32, format.blockSize> {};
				mixer.render({ .format = format, .outputAt = outputAt_ }, block);
			}
		};

		[[nodiscard]] bool silent(std::span<const f32> signal_) {
			return std::ranges::all_of(signal_, [](const f32 sample_) { return sample_ == 0.F; });
		}
	}

	TEST(Playback, PlayIsHeardFromTheNextBlock) {
		auto rig = Rig {};
		const auto id = rig.play();
		ASSERT_NE(id, InstanceId {});
		EXPECT_TRUE(silent(rig.render()));

		rig.playback.publish();
		EXPECT_FALSE(silent(rig.render()));
	}

	TEST(Playback, StopRampsToSilence) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();
		auto signal = rig.render(3u);

		rig.playback.stop(id);
		rig.playback.publish();
		const auto ramp = rig.render();
		EXPECT_FALSE(silent(ramp));
		EXPECT_EQ(ramp.back(), 0.F);
		const auto after = rig.render();
		EXPECT_TRUE(silent(after));
		EXPECT_FALSE(rig.mixer.position(id).has_value());

		signal.append_range(ramp);
		signal.append_range(after);

		// -12 dB peak sine
		const auto amplitude = std::pow(10., -12. / 20.);
		const auto largest = 2. * amplitude * std::sin(std::numbers::pi * frequency / format.sampleRate) + amplitude / format.blockSize;
		for (auto i = 1uz; i < signal.size(); ++i) {
			ASSERT_LE(std::abs(signal[i] - signal[i - 1uz]), largest) << "frame " << i;
		}
	}

	TEST(Playback, NewestParameterWins) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();
		rig.render();

		for (auto i = 1; i <= 1000; ++i) {
			rig.playback.setParameter(id, rig.graph.sine, 0u, static_cast<f32>(i));
		}
		rig.playback.publish();

		auto batch = uptr<CommandBatch> {};
		ASSERT_TRUE(rig.queues.commands.try_pop(batch));
		ASSERT_EQ(batch->changes.size(), 1uz);
		EXPECT_EQ(batch->changes.front().value, 1000.F);
		EXPECT_TRUE(batch->plays.empty());
		EXPECT_TRUE(batch->stops.empty());
		ASSERT_TRUE(rig.queues.commands.try_push(std::move(batch)));
		rig.render();
	}

	TEST(Playback, EmptyPublishesKeepBatchesFree) {
		auto rig = Rig {};
		for (auto i = 0u; i <= defaultPlaybackLimits.batches; ++i) {
			rig.playback.publish();
		}

		const auto id = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());

		EXPECT_TRUE(rig.mixer.position(id).has_value());
		EXPECT_EQ(rig.playback.stats().batchesDeferred, 0u);
	}

	TEST(Playback, CommandsSurviveAStalledDevice) {
		auto rig = Rig {};
		const auto first = rig.play();
		for (auto i = 0u; i < defaultPlaybackLimits.batches; ++i) {
			rig.playback.setParameter(first, rig.graph.sine, 0u, 500.F);
			rig.playback.publish();
		}

		// Nothing staged, nothing deferred
		rig.playback.publish();
		EXPECT_EQ(rig.playback.stats().batchesDeferred, 0u);

		const auto second = rig.play();
		rig.playback.stop(first);
		const auto deferredBefore = metric("audio.batches_deferred");
		rig.playback.publish();
		EXPECT_EQ(rig.playback.stats().batchesDeferred, 1u);
		EXPECT_EQ(metric("audio.batches_deferred"), deferredBefore + 1u);

		rig.render();
		EXPECT_TRUE(rig.mixer.position(first).has_value());
		EXPECT_FALSE(rig.mixer.position(second).has_value());

		rig.playback.publish();
		rig.render();
		EXPECT_FALSE(rig.mixer.position(first).has_value());
		EXPECT_TRUE(rig.mixer.position(second).has_value());
	}

	TEST(Playback, PlayAndStopBeforePublishSendNothing) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.setParameter(id, rig.graph.sine, 0u, 1000.F);
		rig.playback.stop(id);
		rig.playback.stop(InstanceId { 1234u });
		rig.playback.setParameter(InstanceId { 1234u }, rig.graph.sine, 0u, 1000.F);
		rig.playback.publish();

		rig.renderAt(AudioClock::now());
		rig.playback.publish();
		EXPECT_EQ(rig.playback.stats().latencySamples, 0u);
		EXPECT_TRUE(silent(rig.render()));
	}

	TEST(Playback, LimitGivesAnEmptyHandle) {
		auto rig = Rig {};
		for (const auto id : rig.play(defaultPlaybackLimits.voices)) {
			EXPECT_NE(id, InstanceId {});
		}
		EXPECT_EQ(rig.play(), InstanceId {});

		auto other = Rig {};
		auto first = Vector<InstanceId> {};
		auto second = Vector<InstanceId> {};
		{
			const auto a = std::jthread { [&] { first = other.play(defaultPlaybackLimits.voices); } };
			const auto b = std::jthread { [&] { second = other.play(defaultPlaybackLimits.voices); } };
		}

		first.append_range(second);
		std::erase(first, InstanceId {});
		std::ranges::sort(first);
		EXPECT_EQ(first.size(), defaultPlaybackLimits.voices);
		EXPECT_EQ(std::ranges::adjacent_find(first), first.end());
	}

	TEST(Playback, StopMakesRoomInTheSameFrame) {
		auto rig = Rig {};
		const auto ids = rig.play(defaultPlaybackLimits.voices);
		rig.playback.publish();
		rig.render();

		rig.playback.stop(ids.front());
		const auto id = rig.play();
		ASSERT_NE(id, InstanceId {});
		rig.playback.publish();
		rig.render();

		EXPECT_FALSE(rig.mixer.position(ids.front()).has_value());
		EXPECT_TRUE(rig.mixer.position(id).has_value());
	}

	TEST(Playback, StopAllAndPlayAllOverTwoBatches) {
		auto rig = Rig {};
		const auto original = rig.play(defaultPlaybackLimits.voices);
		rig.playback.publish();
		rig.render();

		for (const auto id : original) {
			rig.playback.stop(id);
		}
		const auto dropped = rig.play(defaultPlaybackLimits.voices);
		rig.playback.publish();

		for (const auto id : dropped) {
			rig.playback.stop(id);
		}
		const auto last = rig.play(defaultPlaybackLimits.voices);
		rig.playback.publish();
		rig.render();

		for (auto i = 0uz; i < last.size(); ++i) {
			EXPECT_FALSE(rig.mixer.position(original[i]).has_value());
			EXPECT_FALSE(rig.mixer.position(dropped[i]).has_value());
			EXPECT_TRUE(rig.mixer.position(last[i]).has_value());
		}
	}

	TEST(Playback, PositionCountsBlocks) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();

		constexpr auto blocks = 100u;
		rig.render(blocks);

		ASSERT_TRUE(rig.mixer.position(id).has_value());
		EXPECT_NEAR(*rig.mixer.position(id), f64 { blocks } * format.blockSize / format.sampleRate, 1e-12);
	}

	TEST(Playback, LatencyCountsFromTheFirstCall) {
		constexpr auto limits = PlaybackLimits { .voices = 4u, .batches = 2u };
		auto rig = Rig { limits };
		const auto id = rig.play();
		rig.playback.publish();
		rig.renderAt({});
		rig.playback.publish();
		EXPECT_EQ(rig.playback.stats().latencySamples, 0u);

		auto samples = u64 { 0u };
		// Past the first rounds every batch is a reused one
		for (auto round = 0u; round < 3u * limits.batches; ++round) {
			const auto deferred = round % 2u != 0u;
			SCOPED_TRACE(round);

			// Takes what is still waiting, so that the next batch is the one with the commands
			rig.renderAt({});
			if (deferred) {
				for (auto i = 0u; i < limits.batches; ++i) {
					rig.playback.setParameter(id, rig.graph.sine, 0u, 500.F);
					rig.playback.publish();
				}

			} else {
				rig.playback.publish();
				rig.renderAt({});
			}

			const auto before = AudioClock::now();
			rig.playback.setParameter(id, rig.graph.sine, 0u, 500.F);
			const auto after = AudioClock::now();
			rig.playback.setParameter(id, rig.graph.sine, 0u, 600.F);

			if (deferred) {
				const auto count = rig.playback.stats().batchesDeferred;
				rig.playback.publish();
				ASSERT_EQ(rig.playback.stats().batchesDeferred, count + 1u);
				rig.renderAt({});
			}
			const auto beforeSend = AudioClock::now();
			rig.playback.publish();
			const auto afterSend = AudioClock::now();

			const auto outputAt = AudioClock::now() + std::chrono::milliseconds { 10 };
			rig.renderAt(outputAt);
			rig.playback.publish();

			const auto stats = rig.playback.stats();
			ASSERT_EQ(stats.latencySamples, ++samples);
			EXPECT_GE(stats.callToOutput, outputAt - after);
			EXPECT_LE(stats.callToOutput, outputAt - before);
			EXPECT_GE(stats.sealToOutput, outputAt - afterSend);
			EXPECT_LE(stats.sealToOutput, outputAt - beforeSend);
			EXPECT_LE(stats.sealToOutput, stats.callToOutput);
			EXPECT_EQ(metric("audio.latency_ns"), static_cast<u64>(stats.callToOutput.count()));

			// An empty batch
			rig.renderAt(outputAt + std::chrono::seconds { 1 });
			rig.playback.publish();

			// Commands, but no known output time
			rig.playback.setParameter(id, rig.graph.sine, 0u, 700.F);
			rig.playback.publish();
			rig.renderAt({});
			rig.playback.publish();

			EXPECT_EQ(rig.playback.stats().latencySamples, samples);
			EXPECT_EQ(rig.playback.stats().callToOutput, stats.callToOutput);
			EXPECT_EQ(rig.playback.stats().sealToOutput, stats.sealToOutput);
			EXPECT_EQ(metric("audio.latency_ns"), static_cast<u64>(stats.callToOutput.count()));
		}
	}

	TEST(Playback, EveryBlockTimeComesBackOnce) {
		for (const auto batches : { 1u, 2u }) {
			SCOPED_TRACE(batches);
			auto rig = Rig {};

			constexpr auto blocks = 50u;
			auto count = 0u;
			const auto publish = [&] {
				rig.playback.publish();
				count += rig.playback.stats().timings.count;
			};

			for (auto i = 0u; i < blocks; ++i) {
				for (auto batch = 0u; batch < batches; ++batch) {
					publish();
				}
				rig.render();
			}
			publish();
			EXPECT_EQ(count, blocks);

			rig.playback.publish();
			EXPECT_EQ(rig.playback.stats().timings.count, 0u);
		}

		auto rig = Rig {};
		rig.render(BlockTimings::capacity + 6u);
		rig.playback.publish();
		rig.render();
		rig.playback.publish();

		const auto timings = rig.playback.stats().timings;
		ASSERT_EQ(timings.count, BlockTimings::capacity);
		EXPECT_EQ(metric("audio.block_ns_worst"), std::ranges::max(timings.nanoseconds));

		auto full = BlockTimings {};
		for (auto i = 0u; i < BlockTimings::capacity; ++i) {
			full.add(i);
		}
		full.add(1000u);
		full.add(5u);
		EXPECT_EQ(full.count, BlockTimings::capacity);
		EXPECT_EQ(full.nanoseconds.back(), 1000u);
	}

	TEST(Playback, DestructionFreesEverything) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		const auto graph = sineGraph(pool);
		{
			auto queues = CommandQueues { defaultPlaybackLimits };
			auto playback = Playback { pool, queues, defaultAudioConfig, format, defaultPlaybackLimits };
			auto mixer = Mixer { queues, format, defaultPlaybackLimits };
			auto device = OfflineDevice { format };

			const auto first = playback.play(graph.compiled);
			[[maybe_unused]] const auto playing = playback.play(graph.compiled);
			playback.publish();
			static_cast<void>(device.render(mixer, 1u));

			playback.stop(first);
			playback.publish();
			static_cast<void>(playback.play(graph.compiled));
			playback.publish();

			// Renders the stop alone, so that its batch returns with the retired voice
			auto stopping = uptr<CommandBatch> {};
			auto waiting = uptr<CommandBatch> {};
			ASSERT_TRUE(queues.commands.try_pop(stopping));
			ASSERT_TRUE(queues.commands.try_pop(waiting));
			ASSERT_TRUE(queues.commands.try_push(std::move(stopping)));
			static_cast<void>(device.render(mixer, 1u));
			ASSERT_TRUE(queues.commands.try_push(std::move(waiting)));
			static_cast<void>(playback.play(graph.compiled));

			EXPECT_FALSE(queues.commands.empty());
			EXPECT_FALSE(queues.returns.empty());
			EXPECT_GT(graph.compiled.use_count(), 1);
		}
		EXPECT_EQ(graph.compiled.use_count(), 1);
	}

	TEST(Playback, RenderNeitherAllocatesNorFrees) {
		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE";
		#else
		auto rig = Rig {};
		const auto changed = rig.play();
		const auto stopped = rig.play();
		rig.playback.publish();
		rig.render();
		rig.playback.publish();

		const auto played = rig.play();
		rig.playback.setParameter(changed, rig.graph.sine, 0u, 1000.F);
		rig.playback.stop(stopped);
		rig.playback.publish();

		// Stopped before it ever rendered, both batches still waiting
		const auto unheard = rig.play();
		rig.playback.publish();
		rig.playback.stop(unheard);
		rig.playback.publish();

		auto block = std::array<f32, format.blockSize> {};
		const auto before = memory::gate::thisThread();
		rig.mixer.render({ .format = format }, block);
		const auto after = memory::gate::thisThread();

		EXPECT_EQ(after.totalAllocs, before.totalAllocs);
		EXPECT_EQ(after.totalFrees, before.totalFrees);
		EXPECT_TRUE(rig.mixer.position(played).has_value());
		EXPECT_FALSE(rig.mixer.position(stopped).has_value());
		EXPECT_FALSE(rig.mixer.position(unheard).has_value());
		#endif
	}

	TEST(Playback, ProducerAndDeviceRunTogether) {
		constexpr auto limits = PlaybackLimits { .voices = 8u, .batches = 4u };
		constexpr auto publishes = 10000u;

		auto rig = Rig { limits };
		auto live = Vector<InstanceId> {};
		auto played = Vector<InstanceId> {};
		auto done = std::atomic { false };

		{
			const auto device = std::jthread {
				[&] {
					while (not done.load(std::memory_order_acquire)) {
						rig.renderAt(AudioClock::now());
					}
				}
			};
			const auto producer = std::jthread {
				[&] {
					for (auto i = 0u; i < publishes; ++i) {
						if (const auto id = rig.play(); id != InstanceId {}) {
							live.push_back(id);
							played.push_back(id);
						}

						rig.playback.setParameter(live[i % live.size()], rig.graph.sine, 0u, static_cast<f32>(100u + i % 1000u));

						// Alternates between voices that were sent and voices that are still staged
						if (i % 3u != 0u) {
							const auto at = i % 3u == 1u ? live.begin() : live.end() - 1;
							rig.playback.stop(*at);
							live.erase(at);
						}

						rig.playback.publish();
					}
					done.store(true, std::memory_order_release);
				}
			};
		}

		for (const auto id : live) {
			rig.playback.stop(id);
		}
		for (auto round = 0u; round < 3u * limits.batches; ++round) {
			rig.playback.publish();
			rig.render();
		}

		for (const auto id : played) {
			ASSERT_FALSE(rig.mixer.position(id).has_value());
		}
		// Every voice and record holds the graph; a second retirement asserts in the mixer
		EXPECT_EQ(rig.graph.compiled.use_count(), 1);
	}

	/**/

	namespace {
		SineGraph sineGraph(ref<memory::PagePool> pool_) {
			auto graph = Graph {};
			const auto sine = graph.add(NodeKind::eSine);
			graph.connect(sine, graph.add(NodeKind::eOutput));
			return { .compiled = make_sptr<const CompiledGraph>(std::move(compile(pool_, graph).value())), .sine = sine };
		}

		u64 metric(const std::string_view name_) {
			for (auto at = engine::obs::firstMetric(); at != nullptr; at = at->next.load()) {
				if (name_ == at->name) {
					return at->read(*at);
				}
			}
			return 0u;
		}
	}
}
