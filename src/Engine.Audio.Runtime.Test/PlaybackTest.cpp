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

		/** A sine into the kinds into the output; `nodes[0]` is the sine */
		struct Chain {
			sptr<const CompiledGraph> compiled;
			Vector<NodeId> nodes;
		};

		[[nodiscard]] Chain chain(ref<memory::PagePool> pool_, const std::initializer_list<NodeKind> kinds_);

		/** One voice rendered by the DSP alone, what the mixer has to match */
		struct Reference {
		public:
			Reference(ref<memory::PagePool> pool_, sptr<const CompiledGraph> compiled_, ref<const BlockFormat> format_) :
				graph(make_sptr<const FinalizedGraph>(finalize(pool_, std::move(compiled_), format_))),
				voice(pool_, *graph) {}

		public:
			sptr<const FinalizedGraph> graph;
			VoiceState voice;

		public:
			void set(const NodeId node_, const std::span<const f32> values_) {
				apply(*graph, voice, prepare(*graph, node_, values_));
			}

			void set(const NodeId node_, const f32 value_) {
				setParameter(*graph, voice, node_, 0u, value_);
			}

			Vector<f32> render(const u32 blocks_);
		};

		[[nodiscard]] Vector<f32> curveValues(const NodeKind kind_, const f32 gain_);

		enum class EditPoint : u8 {
			eBeforeBegin,
			eAfterBegin,
			eAfterBuild,
			eAfterAttach
		};

		/** Plays, stops and edits at one point around a rebuild and checks what is heard afterwards */
		void expectEditsArrive(const EditPoint point_);

		struct Rig {
		public:
			explicit Rig(
				ref<const PlaybackLimits> limits_ = defaultPlaybackLimits,
				ref<const AudioConfig> config_ = defaultAudioConfig,
				ref<const BlockFormat> format_ = format
			) :
				queues(limits_),
				playback(pool, queues, config_, format_, limits_),
				mixer(queues, format_, limits_) {}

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

			InstanceId play(sptr<const CompiledGraph> compiled_) {
				return playback.play(std::move(compiled_));
			}

			Vector<InstanceId> play(const u32 count_) {
				auto ids = Vector<InstanceId> {};
				for (auto i = 0u; i < count_; ++i) {
					ids.push_back(play());
				}
				return ids;
			}

			Vector<f32> render(const u32 blocks_ = 1u) {
				return OfflineDevice { mixer.format() }.render(mixer, blocks_);
			}

			void renderAt(const AudioClock::time_point outputAt_) {
				auto block = Vector<f32>(static_cast<std::size_t>(mixer.format().channels) * mixer.format().blockSize);
				mixer.render({ .format = mixer.format(), .outputAt = outputAt_ }, block);
			}

			/** One frame of the host, one block and the format switch the device does between two blocks */
			void frame() {
				playback.rebuildForDevice();
				playback.publish();
				static_cast<void>(render());
				mixer.applyPending();
			}

			void changeRate(const u32 sampleRate_) {
				EXPECT_TRUE(playback.requestRate(sampleRate_));
				frame();
			}

			/** Enough frames for every batch to come back */
			void settle() {
				for (auto round = 0u; round < 3u * defaultPlaybackLimits.batches; ++round) {
					frame();
				}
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

	TEST(Playback, CurveMatchesPrepareAndApply) {
		for (const auto kind : { NodeKind::eParametricEq, NodeKind::eConvolutionEq, NodeKind::eSpectralEq }) {
			SCOPED_TRACE(std::to_underlying(kind));
			auto rig = Rig {};
			const auto eq = chain(rig.pool, { kind });
			const auto id = rig.play(eq.compiled);
			auto expected = Reference { rig.pool, eq.compiled, format };
			auto flat = Reference { rig.pool, eq.compiled, format };
			rig.playback.publish();
			EXPECT_EQ(rig.render(2u), expected.render(2u));
			static_cast<void>(flat.render(2u));

			const auto curve = curveValues(kind, 12.F);
			rig.playback.setParameters(id, eq.nodes[1], curve);
			expected.set(eq.nodes[1], curve);
			rig.playback.publish();

			const auto heard = rig.render(32u);
			EXPECT_EQ(heard, expected.render(32u));
			EXPECT_NE(heard, flat.render(32u));
		}
	}

	TEST(Playback, NewestCurveWins) {
		auto rig = Rig {};
		const auto eq = chain(rig.pool, { NodeKind::eParametricEq });
		const auto id = rig.play(eq.compiled);
		auto expected = Reference { rig.pool, eq.compiled, format };
		rig.playback.publish();
		static_cast<void>(rig.render());
		static_cast<void>(expected.render(1u));

		for (auto i = 0u; i < 100u; ++i) {
			rig.playback.setParameters(id, eq.nodes[1], curveValues(NodeKind::eParametricEq, static_cast<f32>(i % 13u)));
		}
		rig.playback.publish();

		auto batch = uptr<CommandBatch> {};
		ASSERT_TRUE(rig.queues.commands.try_pop(batch));
		EXPECT_EQ(batch->curves.size(), 1u);
		ASSERT_TRUE(rig.queues.commands.try_push(std::move(batch)));

		expected.set(eq.nodes[1], curveValues(NodeKind::eParametricEq, 99u % 13u));
		EXPECT_EQ(rig.render(8u), expected.render(8u));
	}

	TEST(Playback, CurveChangeNeitherAllocatesNorFrees) {
		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE";
		#else
		auto rig = Rig {};
		const auto eq = chain(rig.pool, { NodeKind::eParametricEq });
		const auto id = rig.play(eq.compiled);
		rig.playback.publish();
		static_cast<void>(rig.render());
		rig.playback.publish();

		rig.playback.setParameters(id, eq.nodes[1], curveValues(NodeKind::eParametricEq, 6.F));
		rig.playback.publish();

		auto block = std::array<f32, format.blockSize> {};
		const auto before = memory::gate::thisThread();
		rig.mixer.render({ .format = format }, block);
		const auto after = memory::gate::thisThread();

		EXPECT_EQ(after.totalAllocs, before.totalAllocs);
		EXPECT_EQ(after.totalFrees, before.totalFrees);
		#endif
	}

	TEST(Playback, ApplyPendingNeitherAllocatesNorFrees) {
		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE";
		#else
		auto rig = Rig {};
		const auto kept = rig.play();
		const auto stopped = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());

		EXPECT_TRUE(rig.playback.requestRate(96000u));
		rig.playback.rebuildForDevice();
		rig.playback.stop(stopped);
		const auto played = rig.play();
		rig.playback.publish();

		// Twice the block size of before
		auto block = std::array<f32, 2u * format.blockSize> {};
		auto old = std::array<f32, format.blockSize> {};
		const auto before = memory::gate::thisThread();
		rig.mixer.render({ .format = format }, old);
		rig.mixer.applyPending();
		rig.mixer.render({ .format = rig.mixer.format() }, block);
		const auto after = memory::gate::thisThread();

		EXPECT_EQ(after.totalAllocs, before.totalAllocs);
		EXPECT_EQ(after.totalFrees, before.totalFrees);
		EXPECT_EQ(rig.mixer.format().sampleRate, 96000u);
		EXPECT_TRUE(rig.mixer.position(kept).has_value());
		EXPECT_TRUE(rig.mixer.position(played).has_value());
		EXPECT_FALSE(rig.mixer.position(stopped).has_value());
		#endif
	}

	TEST(Playback, RateChangeKeepsTheInstance) {
		auto rig = Rig {};
		const auto quiet = chain(rig.pool, { NodeKind::eGain });
		const auto id = rig.play(quiet.compiled);
		rig.playback.setParameter(id, quiet.nodes[1], 0u, -6.F);
		rig.playback.publish();

		const auto expectSine = [&](const u32 sampleRate_) {
			SCOPED_TRACE(sampleRate_);
			const auto blockSize = rig.mixer.format().blockSize;
			ASSERT_EQ(rig.mixer.format().sampleRate, sampleRate_);
			const auto heard = rig.render(sampleRate_ / (2u * blockSize));
			const auto settled = std::span { heard }.subspan(8u * blockSize);
			EXPECT_NEAR(zeroCrossingFrequency(settled, sampleRate_), frequency, .5);
			// -12 dB of the sine and -6 dB of the gain
			EXPECT_NEAR(std::ranges::max(settled), std::pow(10.F, -18.F / 20.F), 1e-3F);
		};

		expectSine(48000u);
		for (const auto sampleRate : { 96000u, 44100u }) {
			const auto block = static_cast<f64>(rig.mixer.format().blockSize) / rig.mixer.format().sampleRate;
			const auto before = rig.mixer.position(id);
			rig.changeRate(sampleRate);
			const auto after = rig.mixer.position(id);
			ASSERT_TRUE(before && after);
			EXPECT_NEAR(*after, *before, block + 1e-9);
			expectSine(sampleRate);
		}
	}

	TEST(Playback, RateChangeWaitsForApplyPending) {
		auto rig = Rig {};
		static_cast<void>(rig.play());
		rig.playback.publish();
		static_cast<void>(rig.render());

		EXPECT_TRUE(rig.playback.requestRate(96000u));
		rig.playback.rebuildForDevice();
		rig.playback.publish();
		for (auto i = 0u; i < 2u; ++i) {
			const auto heard = rig.render();
			EXPECT_EQ(heard.size(), format.blockSize);
			EXPECT_FALSE(silent(heard));
			EXPECT_EQ(rig.mixer.format().sampleRate, 48000u);
			ASSERT_TRUE(rig.mixer.pendingFormat().has_value());
			EXPECT_EQ(rig.mixer.pendingFormat()->sampleRate, 96000u);
		}

		rig.mixer.applyPending();
		EXPECT_EQ(rig.mixer.format().sampleRate, 96000u);
		EXPECT_FALSE(rig.mixer.pendingFormat().has_value());
		const auto heard = rig.render();
		EXPECT_EQ(heard.size(), 2u * format.blockSize);
		EXPECT_FALSE(silent(heard));
	}

	TEST(Playback, StftSizeFollowsTheConfig) {
		auto config = defaultAudioConfig;
		config.stftSize = 4096u;
		auto rig = Rig { defaultPlaybackLimits, config, config.format(48000u, 1u) };
		const auto eq = chain(rig.pool, { NodeKind::eSpectralEq });
		static_cast<void>(rig.play(eq.compiled));
		rig.playback.publish();
		static_cast<void>(rig.render());
		EXPECT_EQ(rig.mixer.format().stftSize, 4096u);

		rig.changeRate(96000u);
		EXPECT_EQ(rig.mixer.format().stftSize, 8192u);
		static_cast<void>(rig.render());

		rig.changeRate(44100u);
		EXPECT_EQ(rig.mixer.format().stftSize, 4096u);
		static_cast<void>(rig.render());
	}

	TEST(Playback, EditsBeforeTheRebuildArrive) {
		expectEditsArrive(EditPoint::eBeforeBegin);
	}

	TEST(Playback, EditsInsideTheRebuildArrive) {
		for (const auto point : { EditPoint::eAfterBegin, EditPoint::eAfterBuild }) {
			SCOPED_TRACE(std::to_underlying(point));
			expectEditsArrive(point);
		}
	}

	TEST(Playback, EditsAfterTheRebuildArrive) {
		expectEditsArrive(EditPoint::eAfterAttach);
	}

	TEST(Playback, FormatBatchHasALatency) {
		auto rig = Rig {};
		static_cast<void>(rig.play());
		EXPECT_TRUE(rig.playback.requestRate(96000u));
		rig.playback.rebuildForDevice();
		rig.playback.publish();
		static_cast<void>(rig.render());
		rig.mixer.applyPending();
		rig.renderAt(AudioClock::now());
		rig.playback.publish();

		EXPECT_GT(rig.playback.stats().callToOutput.count(), 0);
	}

	TEST(Playback, SecondRateBeforePublishWins) {
		auto rig = Rig {};
		const auto sent = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());
		const auto unsent = rig.play();

		EXPECT_FALSE(rig.playback.requestRate(0u));
		EXPECT_TRUE(rig.playback.requestRate(96000u));
		rig.playback.rebuildForDevice();
		EXPECT_TRUE(rig.playback.requestRate(44100u));
		rig.playback.rebuildForDevice();
		rig.playback.publish();

		auto batch = uptr<CommandBatch> {};
		ASSERT_TRUE(rig.queues.commands.try_pop(batch));
		ASSERT_TRUE(batch->format.has_value());
		EXPECT_EQ(batch->format->sampleRate, 44100u);
		EXPECT_EQ(batch->replaces.size(), 1u);
		EXPECT_EQ(batch->plays.size(), 1u);
		ASSERT_TRUE(rig.queues.commands.try_push(std::move(batch)));

		static_cast<void>(rig.render());
		rig.mixer.applyPending();
		EXPECT_EQ(rig.mixer.format().sampleRate, 44100u);
		EXPECT_FALSE(silent(rig.render()));
		EXPECT_TRUE(rig.mixer.position(sent).has_value());
		EXPECT_TRUE(rig.mixer.position(unsent).has_value());
	}

	TEST(Playback, ReusedBatchCarriesNoFormat) {
		auto rig = Rig {};
		static_cast<void>(rig.play());
		rig.playback.publish();
		static_cast<void>(rig.render());
		rig.changeRate(96000u);

		for (auto round = 0u; round < 3u * defaultPlaybackLimits.batches; ++round) {
			rig.playback.publish();
			static_cast<void>(rig.render());
			ASSERT_FALSE(rig.mixer.pendingFormat().has_value());
		}
		EXPECT_EQ(rig.mixer.format().sampleRate, 96000u);
	}

	TEST(Playback, StopInsideTheRebuildKeepsTheLatencySample) {
		auto rig = Rig {};
		const auto stopped = rig.play();
		static_cast<void>(rig.play());

		ASSERT_TRUE(rig.playback.requestRate(96000u));
		auto rebuild = rig.playback.beginRebuild();
		ASSERT_TRUE(rebuild.has_value());
		rig.playback.stop(stopped);
		rig.playback.build(*rebuild);
		rig.playback.attach(std::move(*rebuild));
		rig.playback.publish();

		const auto outputAt = AudioClock::now() + std::chrono::milliseconds { 10 };
		rig.renderAt(outputAt);
		rig.mixer.applyPending();
		rig.renderAt(outputAt);
		rig.playback.publish();
		EXPECT_GT(rig.playback.stats().callToOutput.count(), 0);
	}

	TEST(Playback, ReplaceOfAnUnknownIdComesBackUnused) {
		auto rig = Rig {};
		const auto playing = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());
		const auto unknown = rig.play();
		rig.playback.publish();

		auto batch = uptr<CommandBatch> {};
		ASSERT_TRUE(rig.queues.commands.try_pop(batch));
		ASSERT_EQ(batch->plays.size(), 1u);
		batch->replaces.push_back({ .id = unknown, .voice = std::move(batch->plays.front()) });
		batch->plays.clear();
		const auto* const voice = batch->replaces.front().voice.get();
		ASSERT_TRUE(rig.queues.commands.try_push(std::move(batch)));
		static_cast<void>(rig.render());

		while (rig.queues.returns.try_pop(batch) && batch->replaces.empty()) {}
		ASSERT_TRUE(batch != nullptr);
		ASSERT_EQ(batch->replaces.size(), 1u);
		EXPECT_EQ(batch->replaces.front().voice.get(), voice);
		EXPECT_TRUE(rig.mixer.position(playing).has_value());
		EXPECT_FALSE(rig.mixer.position(unknown).has_value());
	}

	TEST(Playback, RateChangeWaitsForAFreeBatch) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());
		for (auto i = 0u; i < defaultPlaybackLimits.batches; ++i) {
			rig.playback.setParameter(id, rig.graph.sine, 0u, 500.F);
			rig.playback.publish();
		}

		ASSERT_TRUE(rig.playback.requestRate(96000u));
		rig.playback.rebuildForDevice();
		rig.playback.publish();
		EXPECT_EQ(rig.playback.stats().batchesDeferred, 1u);
		static_cast<void>(rig.render());
		EXPECT_FALSE(rig.mixer.pendingFormat().has_value());

		rig.playback.publish();
		static_cast<void>(rig.render());
		ASSERT_TRUE(rig.mixer.pendingFormat().has_value());
		rig.mixer.applyPending();
		EXPECT_EQ(rig.mixer.format().sampleRate, 96000u);
		EXPECT_FALSE(silent(rig.render()));
		EXPECT_TRUE(rig.mixer.position(id).has_value());
	}

	TEST(Playback, EveryWaitingFormatNeedsItsOwnApply) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());

		for (const auto rate : { 96000u, 44100u }) {
			ASSERT_TRUE(rig.playback.requestRate(rate));
			rig.playback.rebuildForDevice();
			rig.playback.publish();
		}

		for (const auto rate : { 96000u, 44100u }) {
			static_cast<void>(rig.render());
			ASSERT_TRUE(rig.mixer.pendingFormat().has_value());
			EXPECT_EQ(rig.mixer.pendingFormat()->sampleRate, rate);
			rig.mixer.applyPending();
			EXPECT_EQ(rig.mixer.format().sampleRate, rate);
		}
		EXPECT_FALSE(rig.mixer.pendingFormat().has_value());
		EXPECT_FALSE(silent(rig.render()));
		EXPECT_TRUE(rig.mixer.position(id).has_value());
	}

	TEST(Playback, CurvesOfUnknownTargetsAreIgnored) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());

		const auto values = std::array { 1.F };
		rig.playback.setParameters(InstanceId { 999u }, rig.graph.sine, values);
		rig.playback.setParameters(id, static_cast<NodeId>(999u), values);
		rig.playback.publish();

		auto batch = uptr<CommandBatch> {};
		ASSERT_TRUE(rig.queues.commands.try_pop(batch));
		EXPECT_TRUE(batch->curves.empty());
		EXPECT_TRUE(batch->changes.empty());
	}

	TEST(Playback, EditsOfUnknownTargetsAreIgnored) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.playback.publish();
		static_cast<void>(rig.render());

		const auto values = std::array { 1.F };
		rig.playback.setParameters(id, noNode, values);
		rig.playback.setParameter(id, noNode, 0u, 1.F);
		rig.playback.setParameter(id, NodeId { 999u }, 0u, 1.F);
		rig.playback.setParameter(id, rig.graph.sine, 999u, 1.F);
		rig.playback.publish();

		auto batch = uptr<CommandBatch> {};
		while (rig.queues.commands.try_pop(batch)) {
			EXPECT_TRUE(batch->curves.empty());
			EXPECT_TRUE(batch->changes.empty());
		}
	}

	TEST(Playback, CurvesRaceRateChanges) {
		constexpr auto curves = 1000u;

		auto rig = Rig {};
		const auto eq = chain(rig.pool, { NodeKind::eParametricEq });
		const auto id = rig.play(eq.compiled);
		rig.playback.publish();

		{
			auto start = std::latch { 2 };
			const auto editor = std::jthread {
				[&] {
					start.arrive_and_wait();
					for (auto i = 0u; i < curves; ++i) {
						const auto gain = i + 1u == curves ? -24.F : static_cast<f32>(i % 13u);
						rig.playback.setParameters(id, eq.nodes[1], curveValues(NodeKind::eParametricEq, gain));
					}
				}
			};

			start.arrive_and_wait();
			for (auto i = 0u; i < 20u; ++i) {
				rig.changeRate(i % 2u == 0u ? 96000u : 48000u);
			}
		}
		rig.settle();

		auto expected = Reference { rig.pool, eq.compiled, rig.mixer.format() };
		expected.set(eq.nodes[1], curveValues(NodeKind::eParametricEq, -24.F));
		const auto level = [&](ref<const Vector<f32>> heard_) {
			return std::ranges::max(std::span { heard_ }.subspan(8u * rig.mixer.format().blockSize));
		};
		const auto wanted = level(expected.render(16u));
		EXPECT_NEAR(level(rig.render(16u)), wanted, .01F * wanted);
	}

	TEST(Playback, PlaysRaceRateChanges) {
		auto rig = Rig {};
		auto live = Vector<InstanceId> {};
		auto stopped = Vector<InstanceId> {};

		{
			auto start = std::latch { 2 };
			auto done = std::atomic { false };
			const auto player = std::jthread {
				[&] {
					start.arrive_and_wait();
					for (auto i = 0u; i < 50u || not done.load(std::memory_order_acquire); ++i) {
						live.push_back(rig.play());
						if (live.size() > 3u) {
							rig.playback.stop(live.front());
							stopped.push_back(live.front());
							live.erase(live.begin());
						}
					}
				}
			};

			start.arrive_and_wait();
			for (auto i = 0u; i < 20u; ++i) {
				rig.changeRate(i % 2u == 0u ? 96000u : 48000u);
			}
			done.store(true, std::memory_order_release);
		}
		rig.settle();

		for (const auto id : live) {
			EXPECT_TRUE(rig.mixer.position(id).has_value());
		}
		for (const auto id : stopped) {
			ASSERT_FALSE(rig.mixer.position(id).has_value());
		}

		// Another rebuild starts all voices at the same phase
		rig.changeRate(96000u);
		{
			const auto one = Reference { rig.pool, rig.graph.compiled, rig.mixer.format() }.render(16u);
			const auto heard = rig.render(16u);
			ASSERT_EQ(heard.size(), one.size());
			for (auto i = 0uz; i < heard.size(); ++i) {
				ASSERT_NEAR(heard[i], static_cast<f32>(live.size()) * one[i], 1e-5F);
			}
		}

		for (const auto id : live) {
			rig.playback.stop(id);
		}
		rig.settle();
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

		Chain chain(ref<memory::PagePool> pool_, const std::initializer_list<NodeKind> kinds_) {
			auto graph = Graph {};
			auto nodes = Vector<NodeId> {};
			nodes.push_back(graph.add(NodeKind::eSine));
			for (const auto kind : kinds_) {
				const auto node = graph.add(kind);
				graph.connect(nodes.back(), node);
				nodes.push_back(node);
			}
			graph.connect(nodes.back(), graph.add(NodeKind::eOutput));
			return {
				.compiled = make_sptr<const CompiledGraph>(std::move(compile(pool_, graph).value())),
				.nodes = std::move(nodes)
			};
		}

		Vector<f32> Reference::render(const u32 blocks_) {
			const auto size = static_cast<std::size_t>(graph->format().channels) * graph->format().blockSize;
			auto samples = Vector<f32>(blocks_ * size);
			for (auto i = 0u; i < blocks_; ++i) {
				dsp::render(*graph, voice, {}, std::span { samples }.subspan(i * size, size));
			}
			return samples;
		}

		Vector<f32> curveValues(const NodeKind kind_, const f32 gain_) {
			if (kind_ != NodeKind::eParametricEq) {
				return Vector<f32>(10u, gain_);
			}

			// Type, frequency, gain and Q of the first band, the others stay off
			auto values = Vector<f32> {};
			values.push_back(static_cast<f32>(std::to_underlying(BandType::eBell)));
			values.push_back(static_cast<f32>(frequency));
			values.push_back(gain_);
			values.push_back(1.414F);
			return values;
		}

		void expectEditsArrive(const EditPoint point_) {
			auto rig = Rig {};
			const auto eq = chain(rig.pool, { NodeKind::eGain, NodeKind::eParametricEq });
			const auto gain = eq.nodes[1];
			const auto bands = eq.nodes[2];
			const auto playCurved = [&] {
				const auto id = rig.play(eq.compiled);
				rig.playback.setParameters(id, bands, curveValues(NodeKind::eParametricEq, 6.F));
				return id;
			};

			const auto kept = playCurved();
			const auto stopped = playCurved();
			rig.playback.publish();
			static_cast<void>(rig.render());
			const auto unsentKept = playCurved();
			const auto unsentStopped = playCurved();

			auto added = InstanceId {};
			const auto editAt = [&](const EditPoint here_) {
				if (here_ != point_) {
					return;
				}

				for (const auto id : { kept, unsentKept }) {
					rig.playback.setParameter(id, gain, 0u, -6.F);
					rig.playback.setParameters(id, bands, curveValues(NodeKind::eParametricEq, -9.F));
				}
				rig.playback.stop(stopped);
				rig.playback.stop(unsentStopped);
				added = rig.play(eq.compiled);
			};

			editAt(EditPoint::eBeforeBegin);
			ASSERT_TRUE(rig.playback.requestRate(96000u));
			auto rebuild = rig.playback.beginRebuild();
			ASSERT_TRUE(rebuild.has_value());
			editAt(EditPoint::eAfterBegin);
			rig.playback.build(*rebuild);
			editAt(EditPoint::eAfterBuild);
			rig.playback.attach(std::move(*rebuild));
			rebuild.reset();
			editAt(EditPoint::eAfterAttach);

			rig.playback.publish();
			static_cast<void>(rig.render());
			ASSERT_TRUE(rig.mixer.pendingFormat().has_value());
			rig.mixer.applyPending();

			{
				auto edited = Reference { rig.pool, eq.compiled, rig.mixer.format() };
				edited.set(gain, -6.F);
				edited.set(bands, curveValues(NodeKind::eParametricEq, -9.F));
				auto plain = Reference { rig.pool, eq.compiled, rig.mixer.format() };

				const auto heard = rig.render(16u);
				const auto twice = edited.render(16u);
				const auto once = plain.render(16u);
				ASSERT_EQ(heard.size(), twice.size());
				for (auto i = 0uz; i < heard.size(); ++i) {
					ASSERT_NEAR(heard[i], 2.F * twice[i] + once[i], 1e-5F);
				}
			}

			EXPECT_FALSE(rig.mixer.position(stopped).has_value());
			EXPECT_FALSE(rig.mixer.position(unsentStopped).has_value());

			for (const auto id : { kept, unsentKept, added }) {
				EXPECT_TRUE(rig.mixer.position(id).has_value());
				rig.playback.stop(id);
			}
			rig.settle();
			EXPECT_EQ(eq.compiled.use_count(), 1);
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
