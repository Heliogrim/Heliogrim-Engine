#include <gtest/gtest.h>

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import Engine.Memory;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using enum NodeKind;

		/** Connects `eInput`, one node per kind and `eOutput` in a row; the ids include both ends. */
		std::vector<NodeId> chain(ref<Graph> graph_, std::initializer_list<NodeKind> kinds_);

		std::vector<NodeKind> kinds(std::span<const NodeKind> order_);

		std::vector<u32> sources(ref<const CompiledGraph> compiled_);

		CompileError errorOf(ref<const Graph> graph_);

		u32 latencyOf(ref<memory::PagePool> pool_, ref<const Graph> graph_, ref<const CompileOptions> options_ = {});
	}

	TEST(Compiler, ReordersConstChainIntoOneSpectralSection) {
		const auto expectOneSection = [](
			std::initializer_list<NodeKind> chain_,
			ref<const std::vector<NodeKind>> unordered_,
			ref<const std::vector<NodeKind>> expected_
		) {
			auto pool = memory::PagePool { memory::Tag::eAudio };
			auto graph = Graph {};
			chain(graph, chain_);

			const auto reordered = compile(pool, graph);
			const auto original = compile(pool, graph, { .reorder = false });
			ASSERT_TRUE(reordered && original);

			EXPECT_EQ(kinds(reordered->order()), expected_);
			EXPECT_EQ(kinds(reordered->originalOrder()), unordered_);
			EXPECT_EQ(latencyOf(pool, graph), 768u);

			EXPECT_EQ(kinds(original->order()), unordered_);
			EXPECT_EQ(kinds(original->originalOrder()), unordered_);
			EXPECT_EQ(latencyOf(pool, graph, { .reorder = false }), 1536u);
		};

		expectOneSection(
			{ eLowPass, eSpectralEq, eLowPass, eSpectralEq },
			{ eInput, eLowPass, eAnalysis, eSpectralEq, eSynthesis, eLowPass, eAnalysis, eSpectralEq, eSynthesis, eOutput },
			{ eInput, eLowPass, eLowPass, eAnalysis, eSpectralEq, eSpectralEq, eSynthesis, eOutput }
		);
		expectOneSection(
			{ eSpectralEq, eParametricEq, eSpectralEq },
			{ eInput, eAnalysis, eSpectralEq, eSynthesis, eParametricEq, eAnalysis, eSpectralEq, eSynthesis, eOutput },
			{ eInput, eParametricEq, eAnalysis, eSpectralEq, eSpectralEq, eSynthesis, eOutput }
		);
		expectOneSection(
			{ eSpectralEq, eConvolutionEq, eSpectralEq },
			{ eInput, eAnalysis, eSpectralEq, eSynthesis, eConvolutionEq, eAnalysis, eSpectralEq, eSynthesis, eOutput },
			{ eInput, eConvolutionEq, eAnalysis, eSpectralEq, eSpectralEq, eSynthesis, eOutput }
		);
	}

	TEST(Compiler, MovedFromGraphOutlivesItsTarget) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		chain(graph, { eLowPass, eSpectralEq });

		const auto rendered = [&pool](mref<CompiledGraph> compiled_) {
			const auto format = BlockFormat { .sampleRate = 48000u, .blockSize = 256u, .channels = 1u };
			const auto finalized = finalize(pool, make_sptr<const CompiledGraph>(std::move(compiled_)), format);
			auto voice = VoiceState { pool, finalized };

			const auto input = std::vector<f32>(4uz * format.blockSize, .5F);
			auto output = std::vector<f32>(input.size());
			for (auto at = 0uz; at < input.size(); at += format.blockSize) {
				render(
					finalized,
					voice,
					std::span { input }.subspan(at, format.blockSize),
					std::span { output }.subspan(at, format.blockSize)
				);
			}
			return output;
		};

		auto fresh = compile(pool, graph);
		auto source = compile(pool, graph);
		ASSERT_TRUE(fresh && source);

		{
			auto target = std::move(*source);
			EXPECT_EQ(kinds(target.order()), kinds(fresh->order()));
			EXPECT_EQ(sources(target), sources(*fresh));
			const auto expected = rendered(std::move(*fresh));
			EXPECT_EQ(rendered(std::move(target)), expected);
		}

		// Overwrites the page the target gave back, the source must not read it again
		auto reuse = memory::Arena<AudioDomain> { pool };
		const auto bytes = memory::PagePool::payload / 2uz;
		std::memset(reuse.allocate(bytes, 1uz), 0xFF, bytes);
	}

	TEST(Compiler, LiveAndBypassableNodesAreBarriers) {
		enum class Barrier { eNone, eLive, eBypassable };

		auto pool = memory::PagePool { memory::Tag::eAudio };
		for (const auto barrier : { Barrier::eNone, Barrier::eLive, Barrier::eBypassable }) {
			auto graph = Graph {};
			const auto ids = chain(graph, { eLowPass, eSpectralEq, eGain, eLowPass, eSpectralEq });
			if (barrier == Barrier::eLive) {
				graph.set(ids[3], 0u, { .value = -6.F, .mode = ParameterMode::eLive });

			} else if (barrier == Barrier::eBypassable) {
				graph.setBypassable(ids[3], true);
			}

			const auto compiled = compile(pool, graph);
			ASSERT_TRUE(compiled);

			// Without a barrier the gain moves ahead of the first EQ, which shows the case can tell
			if (barrier == Barrier::eNone) {
				EXPECT_EQ(sources(*compiled), (std::vector { 0u, 1u, 3u, 4u, 2u, 5u, 6u }));
				EXPECT_EQ(latencyOf(pool, graph), 768u);

			} else {
				EXPECT_EQ(sources(*compiled), (std::vector { 0u, 1u, 2u, 3u, 4u, 5u, 6u }));
				EXPECT_EQ(kinds(compiled->order()), kinds(compiled->originalOrder()));
				EXPECT_EQ(latencyOf(pool, graph), 1536u);
			}
		}
	}

	TEST(Compiler, DoesNotReorderAcrossAMix) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto source = graph.add(eSine);
		const auto low = graph.add(eLowPass);
		const auto eq = graph.add(eSpectralEq);
		const auto output = graph.add(eOutput);
		graph.connect(source, low);
		graph.connect(source, eq);
		graph.connect(low, output);
		graph.connect(eq, output);

		const auto compiled = compile(pool, graph);
		ASSERT_TRUE(compiled);

		EXPECT_EQ(kinds(compiled->order()), (std::vector { eSine, eLowPass, eAnalysis, eSpectralEq, eSynthesis, eOutput }));
		EXPECT_EQ(kinds(compiled->order()), kinds(compiled->originalOrder()));
		EXPECT_EQ(std::ranges::count(compiled->commands(), Command::Op::eMixAdd, &Command::op), 2);
		EXPECT_EQ(latencyOf(pool, graph), 768u);
	}

	TEST(Compiler, ReadersShareOneConversionAndUnreachedNodesAreDropped) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto source = graph.add(eSine);
		const auto first = graph.add(eSpectralEq);
		const auto second = graph.add(eSpectralEq);
		const auto output = graph.add(eOutput);
		graph.connect(source, first);
		graph.connect(source, second);
		graph.connect(first, output);
		graph.connect(second, output);
		graph.connect(source, graph.add(eGain));

		const auto compiled = compile(pool, graph);
		ASSERT_TRUE(compiled);

		const auto order = compiled->order();
		EXPECT_EQ(std::ranges::count(order, eAnalysis), 1);
		EXPECT_EQ(std::ranges::count(order, eSynthesis), 2);
		EXPECT_EQ(std::ranges::count(order, eGain), 0);
	}

	TEST(Compiler, BuffersHoldWhatEveryNodeReads) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto input = graph.add(eInput);
		const auto left = graph.add(eGain);
		const auto right = graph.add(eGain);
		const auto merge = graph.add(eGain);
		const auto output = graph.add(eOutput);
		graph.connect(input, left);
		graph.connect(input, right);
		graph.connect(left, merge);
		graph.connect(right, merge);
		graph.connect(merge, output);
		graph.connect(input, output);
		graph.set(right, 0u, { .value = -6.F });

		const auto compiled = compile(pool, graph);
		ASSERT_TRUE(compiled);

		// Replays the commands on the node ids instead of samples
		auto buffers = std::vector<std::multiset<u32>>(compiled->bufferCount());
		auto read = std::map<u32, std::multiset<u32>> {};
		for (const auto& command : compiled->commands()) {
			const auto node = compiled->nodes()[command.node].source.value;
			if (command.op == Command::Op::eClear) {
				buffers.at(command.out).clear();

			} else if (command.op == Command::Op::eMixAdd) {
				buffers.at(command.out).insert(buffers.at(command.in).begin(), buffers.at(command.in).end());

			} else {
				read[node] = buffers.at(command.in);
				buffers.at(command.out) = { node };
			}
		}

		EXPECT_EQ(read[input.value], std::multiset<u32> {});
		EXPECT_EQ(read[left.value], std::multiset<u32> { input.value });
		EXPECT_EQ(read[right.value], std::multiset<u32> { input.value });
		EXPECT_EQ(read[merge.value], (std::multiset<u32> { left.value, right.value }));
		EXPECT_EQ(read[output.value], (std::multiset<u32> { input.value, merge.value }));
	}

	TEST(Compiler, ReplayedChainAndSharedAnalysisReadTheirProducers) {
		auto pool = memory::PagePool { memory::Tag::eAudio };

		// Every node index a processed node reads, from the commands
		const auto replay = [](ref<const CompiledGraph> compiled_) {
			auto buffers = std::vector<std::multiset<u32>>(compiled_.bufferCount());
			auto read = std::vector<std::multiset<u32>>(compiled_.nodes().size());
			for (const auto& command : compiled_.commands()) {
				if (command.op == Command::Op::eClear) {
					buffers.at(command.out).clear();

				} else if (command.op == Command::Op::eMixAdd) {
					buffers.at(command.out).insert(buffers.at(command.in).begin(), buffers.at(command.in).end());

				} else {
					read.at(command.node) = buffers.at(command.in);
					buffers.at(command.out) = { command.node };
				}
			}
			return read;
		};

		auto row = Graph {};
		chain(row, { eLowPass, eSpectralEq, eLowPass, eSpectralEq });
		const auto reordered = compile(pool, row);
		ASSERT_TRUE(reordered);
		const auto rowReads = replay(*reordered);
		for (auto i = 1u; i < rowReads.size(); ++i) {
			EXPECT_EQ(rowReads[i], std::multiset<u32> { i - 1u }) << i;
		}

		auto shared = Graph {};
		const auto source = shared.add(eSine);
		const auto first = shared.add(eSpectralEq);
		const auto second = shared.add(eSpectralEq);
		const auto output = shared.add(eOutput);
		shared.connect(source, first);
		shared.connect(source, second);
		shared.connect(first, output);
		shared.connect(second, output);
		const auto compiled = compile(pool, shared);
		ASSERT_TRUE(compiled);

		const auto order = kinds(compiled->order());
		const auto reads = replay(*compiled);
		const auto analysis = static_cast<u32>(std::ranges::find(order, eAnalysis) - order.begin());
		auto syntheses = std::multiset<u32> {};
		for (auto i = 0u; i < order.size(); ++i) {
			if (order[i] == eSpectralEq) {
				EXPECT_EQ(reads[i], std::multiset<u32> { analysis }) << i;

			} else if (order[i] == eSynthesis) {
				ASSERT_EQ(reads[i].size(), 1uz);
				EXPECT_EQ(order[*reads[i].begin()], eSpectralEq);
				syntheses.insert(i);
			}
		}
		EXPECT_EQ(syntheses.size(), 2uz);
		EXPECT_EQ(reads.back(), syntheses);
	}

	TEST(Compiler, ASecondReaderStopsReorderingAndADroppedOneDoesNot) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		for (const auto read : { false, true }) {
			SCOPED_TRACE(read);
			auto graph = Graph {};
			const auto ids = chain(graph, { eLowPass, eSpectralEq, eLowPass, eSpectralEq });
			graph.connect(ids[3], read ? ids.back() : graph.add(eGain));

			const auto compiled = compile(pool, graph);
			ASSERT_TRUE(compiled);
			EXPECT_EQ(kinds(compiled->order()) == kinds(compiled->originalOrder()), read);
		}
	}

	TEST(Compiler, ARunBehindASpectralSourceStartsSpectral) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = chain(graph, { eSpectralEq, eLowPass, eSpectralEq });
		graph.set(ids[1], 0u, { .value = 3.F, .mode = ParameterMode::eLive });

		const auto compiled = compile(pool, graph);
		ASSERT_TRUE(compiled);

		EXPECT_EQ(kinds(compiled->order()), (std::vector { eInput, eAnalysis, eSpectralEq, eSpectralEq, eSynthesis, eLowPass, eOutput }));
		EXPECT_EQ(latencyOf(pool, graph), 768u);
	}

	TEST(Compiler, CompilesTheLargestNodeCount) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		graph.add(eOutput);
		for (u32 i = 1; i < std::numeric_limits<u16>::max() / 4u; ++i) {
			graph.add(eGain);
		}
		ASSERT_EQ(graph.nodes().size(), 16383uz);

		EXPECT_TRUE(compile(pool, graph).has_value());
	}

	TEST(Compiler, ChainReusesItsBuffer) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		chain(graph, { eGain, eGain, eGain, eGain, eGain, eGain, eGain, eGain, eGain, eGain });

		const auto compiled = compile(pool, graph);
		ASSERT_TRUE(compiled);
		EXPECT_LE(compiled->bufferCount(), 2u);
	}

	TEST(Compiler, CompilingTwiceGivesEqualCommands) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = chain(graph, { eLowPass, eSpectralEq, eLowPass, eSpectralEq });
		graph.connect(graph.add(eSine), ids.back());

		const auto first = compile(pool, graph);
		const auto second = compile(pool, graph);
		ASSERT_TRUE(first && second);

		const auto equal = [](ref<const Command> a_, ref<const Command> b_) {
			return a_.op == b_.op && a_.node == b_.node && a_.in == b_.in && a_.out == b_.out;
		};
		EXPECT_TRUE(std::ranges::equal(first->commands(), second->commands(), equal));
	}

	TEST(Compiler, KeepsParametersOfItsNodes) {
		auto pool = memory::PagePool { memory::Tag::eAudio };
		auto graph = Graph {};
		const auto ids = chain(graph, { eGain });
		graph.set(ids[1], 0u, { .value = -6.F, .mode = ParameterMode::eLive });

		auto first = compile(pool, graph);
		ASSERT_TRUE(first);
		const auto compiled = std::move(*first);

		ASSERT_EQ(compiled.nodes().size(), 3u);
		ASSERT_EQ(compiled.nodes()[1].parameters.size(), 1u);
		EXPECT_EQ(compiled.nodes()[1].parameters[0].value, -6.F);
		EXPECT_EQ(compiled.nodes()[1].parameters[0].mode, ParameterMode::eLive);
	}

	TEST(Compiler, RejectsCycles) {
		auto graph = Graph {};
		const auto ids = chain(graph, { eGain, eGain });
		graph.connect(ids[2], ids[1]);

		EXPECT_EQ(errorOf(graph), CompileError::eCycle);
	}

	TEST(Compiler, RejectsMissingAndMultipleOutputs) {
		auto none = Graph {};
		none.add(eInput);
		EXPECT_EQ(errorOf(none), CompileError::eNoOutput);
		EXPECT_EQ(errorOf(Graph {}), CompileError::eNoOutput);

		auto two = Graph {};
		two.add(eOutput);
		two.add(eOutput);
		EXPECT_EQ(errorOf(two), CompileError::eMultipleOutputs);
	}

	TEST(Compiler, RejectsForeignIdsAndHandAddedConversions) {
		auto foreign = Graph {};
		const auto ids = chain(foreign, {});
		foreign.connect(NodeId { 99u }, ids.back());
		EXPECT_EQ(errorOf(foreign), CompileError::eUnknownNode);

		for (const auto kind : { eAnalysis, eSynthesis }) {
			auto graph = Graph {};
			chain(graph, { kind });
			EXPECT_EQ(errorOf(graph), CompileError::eUnknownNode);
		}
	}

	TEST(Compiler, RejectsInvalidConnections) {
		for (const auto kind : { eInput, eSine }) {
			auto graph = Graph {};
			const auto ids = chain(graph, {});
			graph.connect(ids.front(), graph.add(kind));
			EXPECT_EQ(errorOf(graph), CompileError::eInvalidConnection);
		}

		auto graph = Graph {};
		const auto ids = chain(graph, {});
		graph.connect(ids.back(), graph.add(eGain));
		EXPECT_EQ(errorOf(graph), CompileError::eInvalidConnection);
	}

	TEST(Compiler, RejectsTooManyNodes) {
		auto graph = Graph {};
		for (u32 i = 0; i <= std::numeric_limits<u16>::max() / 4u; ++i) {
			graph.add(eGain);
		}

		EXPECT_EQ(errorOf(graph), CompileError::eTooManyNodes);
	}
}

/**/

namespace hg::test {
	namespace {
		std::vector<NodeId> chain(ref<Graph> graph_, std::initializer_list<NodeKind> kinds_) {
			auto ids = std::vector<NodeId> { graph_.add(eInput) };
			for (const auto kind : kinds_) {
				ids.push_back(graph_.add(kind));
			}
			ids.push_back(graph_.add(eOutput));

			for (auto i = 1uz; i < ids.size(); ++i) {
				graph_.connect(ids[i - 1uz], ids[i]);
			}
			return ids;
		}

		std::vector<NodeKind> kinds(std::span<const NodeKind> order_) {
			return { order_.begin(), order_.end() };
		}

		std::vector<u32> sources(ref<const CompiledGraph> compiled_) {
			auto result = std::vector<u32> {};
			for (const auto& node : compiled_.nodes()) {
				if (node.source != noNode) {
					result.push_back(node.source.value);
				}
			}
			return result;
		}

		CompileError errorOf(ref<const Graph> graph_) {
			auto pool = memory::PagePool { memory::Tag::eAudio };
			const auto compiled = compile(pool, graph_);
			EXPECT_FALSE(compiled.has_value());
			return compiled.has_value() ? CompileError {} : compiled.error();
		}

		u32 latencyOf(ref<memory::PagePool> pool_, ref<const Graph> graph_, ref<const CompileOptions> options_) {
			const auto format = BlockFormat { .sampleRate = 48000u, .blockSize = 256u, .channels = 1u };
			auto compiled = compile(pool_, graph_, options_);
			return finalize(pool_, make_sptr<const CompiledGraph>(std::move(compiled).value()), format).latency();
		}
	}
}
