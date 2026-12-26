#include <csignal>
#include <gtest/gtest.h>

/**/

#include "NodeRun.hpp"
#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import Engine.Memory;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using enum NodeKind;

		constexpr auto mono48k = BlockFormat { .sampleRate = 48000u, .blockSize = 256u, .channels = 1u };

		/** Connects one node per kind in a row. */
		std::vector<NodeId> row(ref<Graph> graph_, std::initializer_list<NodeKind> kinds_);

		FinalizedGraph build(
			ref<memory::PagePool> pool_,
			ref<const Graph> graph_,
			ref<const BlockFormat> format_,
			ref<const CompileOptions> options_ = {}
		);

		/** Mono; whole blocks until `count_` samples exist. An empty `in_` is silence. */
		std::vector<f32> play(
			ref<const FinalizedGraph> graph_,
			ref<VoiceState> voice_,
			const std::size_t count_,
			std::span<const f32> in_ = {}
		);

		using BandGains = std::array<f32, 10>;

		/**
		 * Difference in dB relative to the signal between the chain `filter, spectralEq, filter, spectralEq` rendered with and
		 * without reordering. The parameters of each filter are set from index 0 on.
		 */
		f64 reorderDifferenceDb(
			const u32 rate_,
			const NodeKind filter_,
			std::span<const f32> firstFilter_,
			std::span<const f32> secondFilter_,
			ref<const BandGains> first_,
			ref<const BandGains> second_,
			ptr<std::vector<f32>> reordered_ = nullptr
		);

		/** `reorderDifferenceDb` with low passes at 1 and 4 kHz as the filters. */
		f64 reorderDifferenceDb(const u32 rate_, ref<const BandGains> first_, ref<const BandGains> second_);

		/** Sets the node to one bell per octave with gains of up to 3 dB. */
		void setBells(ref<Graph> graph_, const NodeId node_);
	}

	TEST(Executor, ReorderedChainMatchesOriginalForModerateCurves) {
		constexpr auto first = BandGains { 3.F, 2.F, 0.F, -2.F, -3.F, 0.F, 2.F, 4.F, 2.F, 0.F };
		constexpr auto second = BandGains { 0.F, -3.F, -6.F, -3.F, 0.F, 3.F, 3.F, 0.F, -3.F, -6.F };

		const auto firstBells = octaveBellValues({ 3.F, -3.F, 3.F, -3.F, 3.F, -3.F, 3.F, -3.F, 3.F, -3.F });
		const auto secondBells = octaveBellValues({ -3.F, -3.F, 0.F, 3.F, 3.F, 0.F, -3.F, -3.F, 0.F, 3.F });
		constexpr auto firstOfBells = BandGains { 3.F, 2.F, 0.F, -2.F, -3.F, 0.F, 2.F, 3.F, 2.F, 0.F };
		constexpr auto secondOfBells = BandGains { 0.F, -3.F, -3.F, -3.F, 0.F, 3.F, 3.F, 0.F, -3.F, -3.F };

		for (const auto rate : { 44100u, 48000u, 96000u }) {
			const std::pair<ptr<const char>, f64> rows[] {
				{ "low passes", reorderDifferenceDb(rate, first, second) },
				{ "parametric EQs", reorderDifferenceDb(rate, eParametricEq, firstBells, secondBells, firstOfBells, secondOfBells) },
				{ "convolution EQs", reorderDifferenceDb(rate, eConvolutionEq, second, first, first, second) }
			};
			for (const auto& [filters, difference] : rows) {
				std::cout << "reorder difference, moderate curves, " << filters << ", " << rate << " Hz: " << difference << " dB\n";
				EXPECT_LT(difference, -40.) << filters << " " << rate;
			}
		}
	}

	TEST(Executor, ConvolutionEqCurvesChangeTheReorderedChain) {
		constexpr auto first = BandGains { 3.F, 2.F, 0.F, -2.F, -3.F, 0.F, 2.F, 4.F, 2.F, 0.F };
		constexpr auto second = BandGains { 0.F, -3.F, -6.F, -3.F, 0.F, 3.F, 3.F, 0.F, -3.F, -6.F };

		for (const auto rate : rates) {
			auto output = std::vector<f32> {};
			auto flat = std::vector<f32> {};
			reorderDifferenceDb(rate, eConvolutionEq, second, first, first, second, &output);
			reorderDifferenceDb(rate, eConvolutionEq, BandGains {}, BandGains {}, first, second, &flat);

			const auto effect = levelDb(output, 0uz) - levelDb(flat, 0uz);
			auto apart = output;
			for (auto i = 0uz; i < apart.size(); ++i) {
				apart[i] -= flat[i];
			}
			const auto change = levelDb(apart, 0uz) - levelDb(flat, 0uz);
			std::cout << "convolution EQs against flat ones, " << rate << " Hz: difference " << change
				<< " dB, level " << effect << " dB\n";
			EXPECT_GT(change, -10.) << rate;
		}
	}

	/** Recorded only, steep curves are expected above the bound. */
	TEST(Executor, ReorderDifferenceForSteepCurves) {
		constexpr auto first = BandGains { 12.F, -12.F, 12.F, -12.F, 12.F, -12.F, 12.F, -12.F, 12.F, -12.F };
		constexpr auto second = BandGains { -12.F, 12.F, -12.F, 12.F, -12.F, 12.F, -12.F, 12.F, -12.F, 12.F };

		for (const auto rate : { 44100u, 48000u, 96000u }) {
			const auto difference = reorderDifferenceDb(rate, first, second);
			std::cout << "reorder difference, steep curves, " << rate << " Hz: " << difference << " dB\n";
			EXPECT_TRUE(std::isfinite(difference)) << rate;
		}
	}

	TEST(Executor, InterleavedVoicesMatchEachVoiceAlone) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eLowPass, eSpectralEq, eOutput });
		graph.set(ids[2], 5u, { .value = 12.F });
		const auto finalized = build(pool, graph, mono48k);

		const auto size = std::size_t { mono48k.blockSize };
		const auto first = noise(16uz * size);
		const auto second = sine(16uz * size, 700., 48000.);

		auto a = VoiceState { pool, finalized };
		auto b = VoiceState { pool, finalized };
		auto outA = std::vector<f32>(first.size());
		auto outB = std::vector<f32>(second.size());
		for (auto at = 0uz; at < first.size(); at += size) {
			render(finalized, a, std::span { first }.subspan(at, size), std::span { outA }.subspan(at, size));
			render(finalized, b, std::span { second }.subspan(at, size), std::span { outB }.subspan(at, size));
		}

		auto aloneA = VoiceState { pool, finalized };
		auto aloneB = VoiceState { pool, finalized };
		EXPECT_EQ(outA, play(finalized, aloneA, first.size(), first));
		EXPECT_EQ(outB, play(finalized, aloneB, second.size(), second));
	}

	TEST(Executor, ChannelsKeepTheirOwnContent) {
		for (const auto channels : { 2u, 8u }) {
			SCOPED_TRACE(channels);
			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			row(graph, { eInput, eLowPass, eSpectralEq, eOutput });
			auto format = mono48k;
			format.channels = channels;
			const auto finalized = build(pool, graph, format);
			const auto mono = build(pool, graph, mono48k);

			const auto size = std::size_t { format.blockSize };
			const auto input = noise(channels * 8uz * size);
			auto output = std::vector<f32>(input.size());
			auto voice = VoiceState { pool, finalized };
			for (auto at = 0uz; at < input.size(); at += channels * size) {
				render(finalized, voice, std::span { input }.subspan(at, channels * size), std::span { output }.subspan(at, channels * size));
			}

			for (auto channel = 0uz; channel < channels; ++channel) {
				auto in = std::vector<f32> {};
				auto out = std::vector<f32> {};
				for (auto at = channel * size; at < input.size(); at += channels * size) {
					in.append_range(std::span { input }.subspan(at, size));
					out.append_range(std::span { output }.subspan(at, size));
				}
				auto alone = VoiceState { pool, mono };
				EXPECT_EQ(out, play(mono, alone, in.size(), in)) << "channel " << channel;
			}
		}
	}

	TEST(Executor, SetParameterOnADroppedNodeChangesNothing) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eOutput });
		const auto dropped = graph.add(eGain);
		graph.connect(ids[0], dropped);
		const auto finalized = build(pool, graph, mono48k);

		auto touched = VoiceState { pool, finalized };
		auto untouched = VoiceState { pool, finalized };
		setParameter(finalized, touched, dropped, 0u, -96.F);

		EXPECT_EQ(play(finalized, touched, 4800uz), play(finalized, untouched, 4800uz));
	}

	TEST(Executor, TwoSourcesMixIntoASpectralNode) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		const auto renderSines = [&](std::initializer_list<f32> frequencies_) {
			auto graph = Graph {};
			const auto eq = graph.add(eSpectralEq);
			graph.connect(eq, graph.add(eOutput));
			graph.set(eq, 5u, { .value = 6.F });
			for (const auto frequency : frequencies_) {
				const auto source = graph.add(eSine);
				graph.set(source, 0u, { .value = frequency });
				graph.connect(source, eq);
			}

			const auto finalized = build(pool, graph, mono48k);
			auto voice = VoiceState { pool, finalized };
			return play(finalized, voice, 9600uz);
		};

		const auto both = renderSines({ 440.F, 10000.F });
		const auto low = renderSines({ 440.F });
		const auto high = renderSines({ 10000.F });
		ASSERT_EQ(both.size(), low.size());
		for (auto i = 0uz; i < both.size(); ++i) {
			ASSERT_NEAR(both[i], low[i] + high[i], 1e-4F) << i;
		}
	}

	TEST(Executor, LatencyFollowsTheStftSize) {
		struct Case {
			BlockFormat format;
			u32 latency;
		};

		for (const auto& [format, latency] : {
				Case { { 48000u, 256u, 1u, 1024u }, 768u },
				Case { { 48000u, 256u, 1u, 4096u }, 3840u },
				Case { { 96000u, 512u, 1u, 8192u }, 7680u }
			}) {
			SCOPED_TRACE(latency);
			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			row(graph, { eInput, eSpectralEq, eOutput });
			const auto finalized = build(pool, graph, format);
			EXPECT_EQ(finalized.latency(), latency);

			auto voice = VoiceState { pool, finalized };
			auto in = std::vector<f32>(latency + 2uz * format.stftSize);
			in[0] = 1.F;
			const auto out = play(finalized, voice, in.size(), in);

			const auto peak = std::ranges::max_element(out, {}, [](const f32 value_) { return std::abs(value_); });
			EXPECT_EQ(static_cast<std::size_t>(peak - out.begin()), latency);
			EXPECT_NEAR(*peak, 1.F, 1e-5F);
		}
	}

	TEST(Executor, FinalizedGraphExposesItsLayout) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		row(graph, { eInput, eLowPass, eOutput });
		const auto finalized = build(pool, graph, mono48k);

		const auto slots = finalized.slots();
		ASSERT_EQ(slots.size(), finalized.compiled().nodes().size());
		for (const auto& slot : slots) {
			EXPECT_EQ(slot.constants % FinalizedGraph::alignment, 0uz);
			EXPECT_EQ(slot.state % FinalizedGraph::alignment, 0uz);
			EXPECT_LE(slot.state + slot.stateBytes, finalized.stateBytes());
		}

		ASSERT_EQ(finalized.parameters().size(), 2uz);
		EXPECT_EQ(finalized.parameters()[slots[1].parameters], nodeInfo(eLowPass).parameters[0].initial);
		EXPECT_GE(finalized.constants().size(), slots[1].constants + nodeInfo(eLowPass).constantBytes(mono48k));
		EXPECT_GT(finalized.stateBytes(), 0uz);

		// The FFT the graph owns is usable
		auto in = std::vector<f32>(minStftSize);
		auto bins = std::vector<std::complex<f32>>(stftBins(mono48k));
		in[0] = 1.F;
		finalized.transforms().stft.forward(in, bins);
		EXPECT_NEAR(bins[stftBins(mono48k) - 1u].real(), 1.F, 1e-5F);
	}

	TEST(Executor, VoicesKeepTheirOwnParameters) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eOutput });
		const auto finalized = build(pool, graph, mono48k);

		auto low = VoiceState { pool, finalized };
		auto high = VoiceState { pool, finalized };
		setParameter(finalized, low, ids[0], 0u, 300.F);
		setParameter(finalized, high, ids[0], 0u, 3000.F);

		const auto lowOut = play(finalized, low, 48000uz);
		const auto highOut = play(finalized, high, 48000uz);

		EXPECT_NEAR(zeroCrossingFrequency(lowOut, 48000.), 300., 0.5);
		EXPECT_NEAR(zeroCrossingFrequency(highOut, 48000.), 3000., 0.5);
	}

	TEST(Executor, FanOutMixesBothBranches) {
		// The sine starts at -12 dB peak; a second branch at -96 dB adds nothing, an equal one doubles it
		const auto single = -12. + 20. * std::log10(1. / std::numbers::sqrt2);
		for (const auto& [gain, expected] : { std::pair { -96.F, single }, std::pair { 0.F, single + 20. * std::log10(2.) } }) {
			SCOPED_TRACE(gain);
			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			const auto source = graph.add(eSine);
			const auto first = graph.add(eGain);
			const auto second = graph.add(eGain);
			const auto output = graph.add(eOutput);
			graph.connect(source, first);
			graph.connect(source, second);
			graph.connect(first, output);
			graph.connect(second, output);
			graph.set(second, 0u, { .value = gain });

			const auto finalized = build(pool, graph, mono48k);
			auto voice = VoiceState { pool, finalized };
			const auto out = play(finalized, voice, 48000uz);

			EXPECT_NEAR(levelDb(out, 1024uz), expected, 0.1);
		}
	}

	TEST(Executor, ConstEditChangesOutputWithoutRecompile) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eGain, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };

		const auto before = levelDb(play(finalized, voice, 24000uz), 1024uz);
		setParameter(finalized, voice, ids[1], 0u, -6.F);
		const auto after = levelDb(play(finalized, voice, 24000uz), 1024uz);

		EXPECT_NEAR(after - before, -6., 0.1);
	}

	TEST(Executor, SecondParameterKeepsTheFirst) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };

		setParameter(finalized, voice, ids[0], 0u, 1000.F);
		setParameter(finalized, voice, ids[0], 1u, -20.F);
		// Ignored: unknown node, unknown parameter
		setParameter(finalized, voice, NodeId { 99u }, 0u, 1.F);
		setParameter(finalized, voice, noNode, 0u, 1.F);
		setParameter(finalized, voice, ids[0], 99u, 1.F);

		const auto out = play(finalized, voice, 48000uz);
		EXPECT_NEAR(zeroCrossingFrequency(std::span { out }.subspan(1024uz), 48000.), 1000., 0.5);
		EXPECT_NEAR(levelDb(out, 1024uz), -20. + 20. * std::log10(1. / std::numbers::sqrt2), 0.1);
	}

	TEST(Executor, NonFiniteParametersKeepTheOutputFinite) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eLowPass, eSpectralEq, eGain, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };

		constexpr auto nan = std::numeric_limits<f32>::quiet_NaN();
		constexpr auto inf = std::numeric_limits<f32>::infinity();
		for (const auto value : { nan, inf, -inf }) {
			for (const auto id : ids) {
				// The EQ is a prepared kind
				if (id == ids[2]) {
					apply(finalized, voice, prepare(finalized, id, std::array { value, value }));
					continue;
				}

				setParameter(finalized, voice, id, 0u, value);
				setParameter(finalized, voice, id, 1u, value);
			}
			EXPECT_TRUE(allFinite(play(finalized, voice, 4096uz))) << value;
		}
	}

	TEST(Executor, RenderDoesNotAllocate) {
		for (ref<const BlockFormat> format : { mono48k, BlockFormat { 48000u, 256u, 2u, 4096u } }) {
			SCOPED_TRACE(format.channels);

			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			const auto ids = row(graph, { eInput, eLowPass, eSpectralEq, eParametricEq, eConvolutionEq, eGain, eOutput });
			setBells(graph, ids[3]);
			const auto finalized = build(pool, graph, format);
			auto voice = VoiceState { pool, finalized };

			const auto input = noise(std::size_t { format.blockSize } * format.channels);
			auto output = std::vector<f32>(input.size());
			const auto pages = pool.outstandingPages();

			#if defined(HG_ALLOC_GATE)
			const auto allocations = memory::gate::thisThread().totalAllocs;
			#endif

			for (auto i = 0; i < 1000; ++i) {
				render(finalized, voice, input, output);
			}

			#if defined(HG_ALLOC_GATE)
			EXPECT_EQ(memory::gate::thisThread().totalAllocs, allocations);
			#endif
			EXPECT_EQ(pool.outstandingPages(), pages);
		}

		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE; the page count was checked";
		#endif
	}

	TEST(Executor, AppliedUpdateMatchesSetParameter) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eLowPass, eGain, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto set = VoiceState { pool, finalized };
		auto applied = VoiceState { pool, finalized };

		setParameter(finalized, set, ids[1], 0u, 4000.F);
		setParameter(finalized, set, ids[1], 1u, 2.F);
		setParameter(finalized, set, ids[2], 0u, -6.F);
		apply(finalized, applied, prepare(finalized, ids[1], std::array { 4000.F, 2.F }));
		apply(finalized, applied, prepare(finalized, ids[2], std::array { -6.F }));

		const auto input = noise(4096uz);
		EXPECT_EQ(play(finalized, applied, input.size(), input), play(finalized, set, input.size(), input));
	}

	TEST(Executor, AppliedValuesStayForLaterSetParameter) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eOutput });
		graph.set(ids[0], 1u, { .value = -20.F });
		const auto finalized = build(pool, graph, mono48k);
		auto set = VoiceState { pool, finalized };
		auto applied = VoiceState { pool, finalized };

		// The missing gain stays at -20 dB, then the applied frequency survives the gain edit
		setParameter(finalized, set, ids[0], 0u, 1000.F);
		apply(finalized, applied, prepare(finalized, ids[0], std::array { 1000.F }));
		EXPECT_EQ(play(finalized, applied, 4096uz), play(finalized, set, 4096uz));

		setParameter(finalized, set, ids[0], 1u, -6.F);
		setParameter(finalized, applied, ids[0], 1u, -6.F);
		EXPECT_EQ(play(finalized, applied, 4096uz), play(finalized, set, 4096uz));

		// Values beyond the parameters of the node are ignored, the others are sanitized
		setParameter(finalized, set, ids[0], 0u, 90000.F);
		setParameter(finalized, set, ids[0], 1u, std::numeric_limits<f32>::quiet_NaN());
		apply(finalized, applied, prepare(finalized, ids[0], std::array { 90000.F, std::numeric_limits<f32>::quiet_NaN(), 1.F }));
		EXPECT_EQ(play(finalized, applied, 4096uz), play(finalized, set, 4096uz));
	}

	TEST(Executor, LastUpdateBeforeABlockWins) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eLowPass, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto both = VoiceState { pool, finalized };
		auto last = VoiceState { pool, finalized };

		const auto first = prepare(finalized, ids[1], std::array { 200.F, 4.F });
		const auto second = prepare(finalized, ids[1], std::array { 5000.F });
		apply(finalized, both, first);
		apply(finalized, both, second);
		apply(finalized, last, second);

		const auto input = noise(mono48k.blockSize);
		EXPECT_EQ(play(finalized, both, input.size(), input), play(finalized, last, input.size(), input));
	}

	TEST(Executor, UpdateAssignedToAMovedFromOneApplies) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eLowPass, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto assigned = VoiceState { pool, finalized };
		auto direct = VoiceState { pool, finalized };

		auto update = prepare(finalized, ids[1], std::array { 200.F, 4.F });
		const auto taken = std::move(update);
		update = prepare(finalized, ids[1], std::array { 5000.F });
		apply(finalized, assigned, update);
		apply(finalized, direct, prepare(finalized, ids[1], std::array { 5000.F }));

		const auto input = noise(4096uz);
		EXPECT_EQ(play(finalized, assigned, input.size(), input), play(finalized, direct, input.size(), input));
	}

	TEST(Executor, UpdateOfADroppedNodeChangesNothing) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eSine, eOutput });
		const auto dropped = graph.add(eGain);
		graph.connect(ids[0], dropped);
		const auto finalized = build(pool, graph, mono48k);

		auto touched = VoiceState { pool, finalized };
		auto untouched = VoiceState { pool, finalized };
		apply(finalized, touched, prepare(finalized, dropped, std::array { -96.F }));
		apply(finalized, touched, prepare(finalized, NodeId { 99u }, std::array { -96.F }));
		apply(finalized, touched, prepare(finalized, noNode, std::array { -96.F }));

		EXPECT_EQ(play(finalized, touched, 4800uz), play(finalized, untouched, 4800uz));
	}

	TEST(Executor, ApplyDoesNotAllocate) {
		for (ref<const BlockFormat> format : { mono48k, BlockFormat { 48000u, 256u, 2u, 4096u } }) {
			SCOPED_TRACE(format.channels);

			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			const auto ids = row(graph, { eInput, eLowPass, eSpectralEq, eParametricEq, eConvolutionEq, eGain, eOutput });
			setBells(graph, ids[3]);
			const auto finalized = build(pool, graph, format);
			auto voice = VoiceState { pool, finalized };
			const auto update = prepare(finalized, ids[1], std::array { 2000.F });
			const auto mask = prepare(finalized, ids[2], std::array { 6.F, 4.F, 2.F, 0.F, -2.F, -4.F, -2.F, 0.F, 3.F, 6.F });
			const auto bands = prepare(finalized, ids[3], std::array { 1.F, 100.F, 6.F });
			const auto curve = prepare(finalized, ids[4], std::array { -6.F, -4.F, -2.F, 0.F, 2.F, 4.F, 2.F, 0.F, -3.F, -6.F });

			const auto input = noise(std::size_t { format.blockSize } * format.channels);
			auto output = std::vector<f32>(input.size());
			const auto pages = pool.outstandingPages();

			#if defined(HG_ALLOC_GATE)
			const auto allocations = memory::gate::thisThread().totalAllocs;
			#endif

			for (auto i = 0; i < 1000; ++i) {
				if (i % 10 == 0) {
					apply(finalized, voice, update);
					apply(finalized, voice, mask);
					apply(finalized, voice, bands);
					apply(finalized, voice, curve);
				}
				render(finalized, voice, input, output);
			}

			#if defined(HG_ALLOC_GATE)
			EXPECT_EQ(memory::gate::thisThread().totalAllocs, allocations);
			#endif
			EXPECT_EQ(pool.outstandingPages(), pages);
		}

		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE; the page count was checked";
		#endif
	}

	TEST(Executor, SilentTailHasNoSubnormals) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eLowPass, eOutput });
		graph.set(ids[1], 0u, { .value = 10.F });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };

		auto impulse = std::vector<f32>(mono48k.blockSize, 0.F);
		impulse[0] = 1.F;

		// No guard here: render flushes on its own
		const auto out = play(finalized, voice, 60uz * mono48k.sampleRate, impulse);
		EXPECT_TRUE(
			std::ranges::all_of(
				out,
				[](const f32 sample_) {
					const auto kind = std::fpclassify(sample_);
					return kind == FP_ZERO || kind == FP_NORMAL;
				}
			)
		);

		// render restored the mode it found
		volatile auto smallest = std::numeric_limits<f32>::min();
		const volatile auto half = smallest * 0.5F;
		EXPECT_NE(half, 0.F);
	}

	TEST(ExecutorDeathTest, RejectsBuffersOfTheWrongSize) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		row(graph, { eInput, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };
		const auto input = std::vector<f32>(mono48k.blockSize);
		const auto wrongInput = std::vector<f32>(mono48k.blockSize - 1uz);
		auto output = std::vector<f32>(mono48k.blockSize);
		auto wrongOutput = std::vector<f32>(mono48k.blockSize - 1uz);

		EXPECT_DEATH(render(finalized, voice, input, wrongOutput), "");
		EXPECT_DEATH(render(finalized, voice, wrongInput, output), "");
	}

	TEST(ExecutorDeathTest, RejectsVoiceOfAnotherGraphOrFormat) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eGain, eOutput });
		auto compiled = compile(pool, graph);
		const auto shared = make_sptr<const CompiledGraph>(std::move(compiled.value()));
		const auto otherFormat = BlockFormat { .sampleRate = 44100u, .blockSize = 256u, .channels = 1u };
		const auto finalized = finalize(pool, shared, mono48k);
		const auto otherRate = finalize(pool, shared, otherFormat);
		const auto otherGraph = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };
		auto output = std::vector<f32>(mono48k.blockSize);

		EXPECT_DEATH(render(otherGraph, voice, {}, output), "");
		EXPECT_DEATH(render(otherRate, voice, {}, output), "");
		EXPECT_DEATH(setParameter(otherGraph, voice, ids[1], 0u, 0.F), "");
		EXPECT_DEATH(setParameter(otherRate, voice, ids[1], 0u, 0.F), "");
	}

	TEST(ExecutorDeathTest, RejectsUpdateOfAnotherGraphOrFormat) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eGain, eOutput });
		auto compiled = compile(pool, graph);
		const auto shared = make_sptr<const CompiledGraph>(std::move(compiled.value()));
		const auto otherFormat = BlockFormat { .sampleRate = 44100u, .blockSize = 256u, .channels = 1u };
		const auto finalized = finalize(pool, shared, mono48k);
		const auto otherRate = finalize(pool, shared, otherFormat);
		const auto otherGraph = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };
		const auto foreign = prepare(otherGraph, ids[1], {});
		const auto resampled = prepare(otherRate, ids[1], {});

		// The update does not fit
		EXPECT_DEATH(apply(finalized, voice, foreign), "");
		EXPECT_DEATH(apply(finalized, voice, resampled), "");
		// The voice does not fit
		EXPECT_DEATH(apply(otherGraph, voice, foreign), "");
		EXPECT_DEATH(apply(otherRate, voice, resampled), "");
	}

	TEST(ExecutorDeathTest, SetParameterRejectsPreparedKinds) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = row(graph, { eInput, eParametricEq, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };

		EXPECT_DEATH(setParameter(finalized, voice, ids[1], 0u, 1.F), "");
	}

	TEST(Executor, FilterRecoversFromANonFiniteBlock) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		row(graph, { eInput, eLowPass, eOutput });
		const auto finalized = build(pool, graph, mono48k);
		auto voice = VoiceState { pool, finalized };
		const auto bad = std::vector<f32>(mono48k.blockSize, std::numeric_limits<f32>::quiet_NaN());
		auto output = std::vector<f32>(mono48k.blockSize);
		render(finalized, voice, bad, output);

		EXPECT_TRUE(allFinite(play(finalized, voice, 4096uz, noise(4096uz))));
	}

	TEST(ExecutorDeathTest, FinalizeRejectsNoGraphAndInvalidFormats) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		row(graph, { eInput, eOutput });
		auto compiled = compile(pool, graph);
		const auto shared = make_sptr<const CompiledGraph>(std::move(compiled.value()));
		const auto invalid = BlockFormat { .sampleRate = 48000u, .blockSize = 300u, .channels = 1u };
		const auto oversized = BlockFormat { .sampleRate = 48000u, .blockSize = 4352u, .channels = 1u };

		// Without its check the null case still dies, by access violation; only an abort counts
		#if defined(_WIN32)
		const auto aborted = testing::ExitedWithCode(3);
		#else
		const auto aborted = testing::KilledBySignal(SIGABRT);
		#endif
		EXPECT_EXIT(std::ignore = finalize(pool, nullptr, mono48k), aborted, "");
		EXPECT_DEATH(std::ignore = finalize(pool, shared, invalid), "");
		EXPECT_DEATH(std::ignore = finalize(pool, shared, oversized), "");
	}
}

/**/

namespace hg::test {
	namespace {
		std::vector<NodeId> row(ref<Graph> graph_, std::initializer_list<NodeKind> kinds_) {
			auto ids = std::vector<NodeId> {};
			for (const auto kind : kinds_) {
				ids.push_back(graph_.add(kind));
			}

			for (auto i = 1uz; i < ids.size(); ++i) {
				graph_.connect(ids[i - 1uz], ids[i]);
			}
			return ids;
		}

		FinalizedGraph build(
			ref<memory::PagePool> pool_,
			ref<const Graph> graph_,
			ref<const BlockFormat> format_,
			ref<const CompileOptions> options_
		) {
			auto compiled = compile(pool_, graph_, options_);
			return finalize(pool_, make_sptr<const CompiledGraph>(std::move(compiled.value())), format_);
		}

		std::vector<f32> play(
			ref<const FinalizedGraph> graph_,
			ref<VoiceState> voice_,
			const std::size_t count_,
			std::span<const f32> in_
		) {
			const auto size = std::size_t { graph_.format().blockSize };
			auto result = std::vector<f32>((count_ + size - 1uz) / size * size);
			auto block = std::vector<f32>(size);

			for (auto at = 0uz; at < result.size(); at += size) {
				if (in_.empty()) {
					render(graph_, voice_, {}, std::span { result }.subspan(at, size));
					continue;
				}

				std::ranges::fill(block, 0.F);
				if (at < in_.size()) {
					std::ranges::copy(in_.subspan(at, std::min(size, in_.size() - at)), block.begin());
				}
				render(graph_, voice_, block, std::span { result }.subspan(at, size));
			}
			return result;
		}

		f64 reorderDifferenceDb(const u32 rate_, ref<const BandGains> first_, ref<const BandGains> second_) {
			constexpr f32 low[] { 1000.F };
			constexpr f32 high[] { 4000.F };
			return reorderDifferenceDb(rate_, eLowPass, low, high, first_, second_);
		}

		void setBells(ref<Graph> graph_, const NodeId node_) {
			const auto values = octaveBellValues({ 3.F, -3.F, 3.F, -3.F, 3.F, -3.F, 3.F, -3.F, 3.F, -3.F });
			for (auto i = 0u; i < values.size(); ++i) {
				graph_.set(node_, i, { .value = values[i] });
			}
		}

		f64 reorderDifferenceDb(
			const u32 rate_,
			const NodeKind filter_,
			std::span<const f32> firstFilter_,
			std::span<const f32> secondFilter_,
			ref<const BandGains> first_,
			ref<const BandGains> second_,
			ptr<std::vector<f32>> reordered_
		) {
			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			const auto ids = row(graph, { eInput, filter_, eSpectralEq, filter_, eSpectralEq, eOutput });

			for (auto i = 0u; i < firstFilter_.size(); ++i) {
				graph.set(ids[1], i, { .value = firstFilter_[i] });
			}
			for (auto i = 0u; i < secondFilter_.size(); ++i) {
				graph.set(ids[3], i, { .value = secondFilter_[i] });
			}
			for (auto band = 0u; band < first_.size(); ++band) {
				graph.set(ids[2], band, { .value = first_[band] });
				graph.set(ids[4], band, { .value = second_[band] });
			}

			const auto format = BlockFormat { .sampleRate = rate_, .blockSize = defaultBlockSize(rate_), .channels = 1u };
			const auto reordered = compile(pool, graph);
			const auto original = compile(pool, graph, { .reorder = false });
			EXPECT_NE(std::vector(reordered->order().begin(), reordered->order().end()), std::vector(original->order().begin(), original->order().end()));

			const auto input = noise(2uz * rate_);
			auto latency = std::array<std::size_t, 2> {};
			auto output = std::array<std::vector<f32>, 2> {};
			for (auto i = 0uz; i < 2uz; ++i) {
				const auto finalized = build(pool, graph, format, { .reorder = i == 0uz });
				auto voice = VoiceState { pool, finalized };
				latency[i] = finalized.latency();
				output[i] = play(finalized, voice, input.size() + latency[i], input);
			}

			if (reordered_ != nullptr) {
				reordered_->assign(output[0].begin() + latency[0] + minStftSize, output[0].begin() + latency[0] + input.size());
			}

			auto difference = 0.;
			auto signal = 0.;
			// The first window is still filling up
			for (auto i = std::size_t { minStftSize }; i < input.size(); ++i) {
				const auto a = static_cast<f64>(output[0][i + latency[0]]);
				const auto b = static_cast<f64>(output[1][i + latency[1]]);
				difference += (a - b) * (a - b);
				signal += b * b;
			}
			return 10. * std::log10(difference / signal);
		}
	}
}
