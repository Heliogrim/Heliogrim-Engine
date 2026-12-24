#include <gtest/gtest.h>

/**/

import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace hg::test {
	TEST(Graph, AddHandsOutDistinctIds) {
		auto graph = Graph {};
		const auto first = graph.add(NodeKind::eGain);
		const auto second = graph.add(NodeKind::eGain);

		EXPECT_NE(first, second);
		EXPECT_EQ(graph.nodes().size(), 2u);
	}

	TEST(Graph, AddFillsParametersWithInitial) {
		auto graph = Graph {};
		const auto id = graph.add(NodeKind::eLowPass);
		const auto& node = graph.nodes()[id.value];

		EXPECT_EQ(node.kind, NodeKind::eLowPass);
		EXPECT_FALSE(node.bypassable);
		ASSERT_EQ(node.parameters.size(), 2u);
		EXPECT_EQ(node.parameters[0].value, 1000.F);
		EXPECT_EQ(node.parameters[1].value, .7071F);
		EXPECT_EQ(node.parameters[0].mode, ParameterMode::eConst);
	}

	TEST(Graph, SetClampsToRangeAndReplacesNaN) {
		auto graph = Graph {};
		const auto id = graph.add(NodeKind::eGain);
		const auto value = [&] { return graph.nodes()[id.value].parameters[0].value; };

		graph.set(id, 0u, { .value = 100.F, .mode = ParameterMode::eLive });
		EXPECT_EQ(value(), 24.F);
		EXPECT_EQ(graph.nodes()[id.value].parameters[0].mode, ParameterMode::eLive);

		graph.set(id, 0u, { .value = -std::numeric_limits<f32>::infinity() });
		EXPECT_EQ(value(), -96.F);

		graph.set(id, 0u, { .value = std::numeric_limits<f32>::quiet_NaN() });
		EXPECT_EQ(value(), 0.F);
	}

	TEST(Graph, ConnectAndSetBypassableAreReadable) {
		auto graph = Graph {};
		const auto from = graph.add(NodeKind::eInput);
		const auto to = graph.add(NodeKind::eOutput);

		graph.setBypassable(to, true);
		graph.connect(from, to);

		EXPECT_TRUE(graph.nodes()[to.value].bypassable);
		ASSERT_EQ(graph.edges().size(), 1u);
		EXPECT_EQ(graph.edges()[0].from, from);
		EXPECT_EQ(graph.edges()[0].to, to);
		EXPECT_FALSE(graph.hasUnknownNode());
	}

	TEST(Graph, UnknownIdIsRecorded) {
		constexpr auto unknown = NodeId { 7u };

		auto set = Graph {};
		set.set(unknown, 0u, { .value = 1.F });
		EXPECT_TRUE(set.hasUnknownNode());

		auto bypass = Graph {};
		bypass.setBypassable(unknown, true);
		EXPECT_TRUE(bypass.hasUnknownNode());

		auto source = Graph {};
		source.connect(unknown, source.add(NodeKind::eOutput));
		EXPECT_TRUE(source.hasUnknownNode());
		EXPECT_TRUE(source.edges().empty());

		auto target = Graph {};
		target.connect(target.add(NodeKind::eInput), unknown);
		EXPECT_TRUE(target.hasUnknownNode());
		EXPECT_TRUE(target.edges().empty());
	}
}
