#include "pch.h"

/**/

#include <Engine.Reflow.Uikit/Organism/Dock/DockTree.hpp>

import Engine.Common;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace hg::test {
	namespace {
		PanelId pid(String key_);

		ref<const DockStack> stackAt(ref<const DockTree> tree_, const u64 id_);

		ref<const DockSplit> splitAt(ref<const DockTree> tree_, const u64 id_);

		Vector<DockNode> sample();
	}

	TEST(DockTree, InsertActivates) {
		auto tree = DockTree {};
		tree.insertIntoStack(tree.root(), pid("A"), None);
		tree.insertIntoStack(tree.root(), pid("B"), SomeVal(0u));
		const auto& st = stackAt(tree, tree.root());
		ASSERT_EQ(st.panels.size(), 2u);
		EXPECT_EQ(st.panels[0], pid("B"));
		EXPECT_EQ(st.active, 0u);
	}

	TEST(DockTree, RemoveActivatesRightThenLeft) {
		auto tree = DockTree {};
		for (const auto* k : { "A", "B", "C" }) {
			tree.insertIntoStack(tree.root(), pid(k), None);
		}
		tree.activate(pid("B"));
		auto next = tree.remove(pid("B"));
		ASSERT_TRUE(next.has_value());
		EXPECT_EQ(*next, pid("C"));
		next = tree.remove(pid("C"));
		ASSERT_TRUE(next.has_value());
		EXPECT_EQ(*next, pid("A"));
	}

	TEST(DockTree, RemoveLastPanelCollapsesSplit) {
		auto tree = DockTree {};
		const auto a = tree.root();
		tree.insertIntoStack(a, pid("A"), None);
		tree.dock(a, DockSide::eLeft, pid("B"));
		ASSERT_TRUE(std::holds_alternative<DockSplit>(*tree.node(tree.root())));
		const auto next = tree.remove(pid("B"));
		ASSERT_TRUE(next.has_value());
		EXPECT_EQ(*next, pid("A"));
		EXPECT_EQ(tree.root(), a);
		EXPECT_EQ(tree.nodes().size(), 1u);
	}

	TEST(DockTree, RemoveLastPanelKeepsRootStack) {
		auto tree = DockTree {};
		tree.insertIntoStack(tree.root(), pid("A"), None);
		EXPECT_FALSE(tree.remove(pid("A")).has_value());
		ASSERT_NE(tree.node(tree.root()), nullptr);
		EXPECT_TRUE(stackAt(tree, tree.root()).panels.empty());
	}

	TEST(DockTree, DockLeftCreatesSplit) {
		auto tree = DockTree {};
		const auto a = tree.root();
		tree.insertIntoStack(a, pid("A"), None);
		const auto b = tree.dock(a, DockSide::eLeft, pid("B"));
		const auto& sp = splitAt(tree, tree.root());
		EXPECT_EQ(sp.axis, SplitAxis::eHorizontal);
		ASSERT_EQ(sp.children.size(), 2u);
		EXPECT_EQ(sp.children[0], b);
		EXPECT_EQ(sp.children[1], a);
		EXPECT_FLOAT_EQ(sp.fractions[0], 0.5F);
		EXPECT_FLOAT_EQ(sp.fractions[1], 0.5F);
		EXPECT_EQ(tree.stackOf(pid("B")).value(), b);
	}

	TEST(DockTree, DockIntoSameAxisSplitInsertsSibling) {
		auto tree = DockTree {};
		const auto a = tree.root();
		tree.insertIntoStack(a, pid("A"), None);
		tree.dock(a, DockSide::eLeft, pid("B"));
		const auto c = tree.dock(a, DockSide::eRight, pid("C"));
		const auto& sp = splitAt(tree, tree.root());
		ASSERT_EQ(sp.children.size(), 3u);
		EXPECT_EQ(sp.children[2], c);
		EXPECT_EQ(tree.nodes().size(), 4u);
		EXPECT_FLOAT_EQ(sp.fractions[0], 0.5F);
		EXPECT_FLOAT_EQ(sp.fractions[1], 0.25F);
		EXPECT_FLOAT_EQ(sp.fractions[2], 0.25F);
	}

	TEST(DockTree, MoveOnlyPanelOntoOwnStackIsNoOp) {
		auto tree = DockTree {};
		const auto a = tree.root();
		tree.insertIntoStack(a, pid("A"), None);
		tree.move(pid("A"), a, DockSide::eLeft);
		EXPECT_EQ(tree.nodes().size(), 1u);
		EXPECT_EQ(tree.stackOf(pid("A")).value(), a);
	}

	TEST(DockTree, MoveKeepsTargetWhenSourceEmpties) {
		auto tree = DockTree {};
		const auto a = tree.root();
		tree.insertIntoStack(a, pid("A"), None);
		tree.dock(a, DockSide::eLeft, pid("B"));
		tree.move(pid("B"), a, DockSide::eCenter);
		EXPECT_EQ(tree.root(), a);
		EXPECT_EQ(tree.stackOf(pid("B")).value(), a);
		EXPECT_EQ(stackAt(tree, a).panels.size(), 2u);
	}

	TEST(DockTree, CollapseKeepsPlace) {
		auto tree = DockTree {};
		tree.insertIntoStack(tree.root(), pid("A"), None);
		tree.setCollapsed(pid("A"), EdgeStrip::eLeft);
		EXPECT_EQ(tree.collapsed(pid("A")), EdgeStrip::eLeft);
		EXPECT_EQ(tree.stackOf(pid("A")).value(), tree.root());
		EXPECT_EQ(tree.collapsedPanels().size(), 1u);
		tree.setCollapsed(pid("A"), EdgeStrip::eNone);
		EXPECT_TRUE(tree.collapsedPanels().empty());
	}

	TEST(DockTree, StacksAreDepthFirst) {
		auto tree = DockTree {};
		const auto a = tree.root();
		tree.insertIntoStack(a, pid("A"), None);
		const auto b = tree.dock(a, DockSide::eLeft, pid("B"));
		const auto c = tree.dock(a, DockSide::eTop, pid("C"));
		const auto all = tree.stacks();
		ASSERT_EQ(all.size(), 3u);
		EXPECT_EQ(all[0], b);
		EXPECT_EQ(all[1], c);
		EXPECT_EQ(all[2], a);
	}

	TEST(DockTree, FromNodesKeepsIdsAndFractions) {
		auto built = DockTree::fromNodes(sample(), 1, { { pid("A"), EdgeStrip::eLeft } });
		ASSERT_TRUE(built.has_value());
		auto round = DockTree::fromNodes(Vector<DockNode> { built->nodes() }, built->root(), built->collapsedPanels());
		ASSERT_TRUE(round.has_value());
		EXPECT_EQ(round->root(), 1u);
		const auto& sp = splitAt(*round, 1);
		EXPECT_FLOAT_EQ(sp.fractions[0], 0.2F);
		EXPECT_FLOAT_EQ(sp.fractions[1], 0.6F);
		EXPECT_FLOAT_EQ(sp.fractions[2], 0.2F);
		EXPECT_EQ(stackAt(*round, 3).active, 1u);
		EXPECT_EQ(round->collapsed(pid("A")), EdgeStrip::eLeft);
		EXPECT_GT(round->dock(2, DockSide::eBottom, pid("E")), 4u);
	}

	TEST(DockTree, RemoveFlattensNestedSameAxisSplit) {
		auto nodes = Vector<DockNode> {};
		nodes.push_back(DockSplit { 1, SplitAxis::eHorizontal, { 2, 3 }, { 0.5F, 0.5F } });
		nodes.push_back(DockStack { 2, { pid("A") }, 0 });
		nodes.push_back(DockSplit { 3, SplitAxis::eVertical, { 4, 5 }, { 0.5F, 0.5F } });
		nodes.push_back(DockStack { 4, { pid("B") }, 0 });
		nodes.push_back(DockSplit { 5, SplitAxis::eHorizontal, { 6, 7 }, { 0.5F, 0.5F } });
		nodes.push_back(DockStack { 6, { pid("C") }, 0 });
		nodes.push_back(DockStack { 7, { pid("D") }, 0 });
		auto tree = DockTree::fromNodes(std::move(nodes), 1, {});
		ASSERT_TRUE(tree.has_value());
		const auto next = tree->remove(pid("B"));
		ASSERT_TRUE(next.has_value());
		EXPECT_EQ(*next, pid("C"));
		const auto& sp = splitAt(*tree, 1);
		EXPECT_EQ(sp.children.size(), 3u);
		for (const auto c : sp.children) {
			EXPECT_TRUE(std::holds_alternative<DockStack>(*tree->node(c)));
		}
		EXPECT_FLOAT_EQ(sp.fractions[1], 0.25F);
	}

	TEST(DockTree, FromNodesRejectsMalformed) {
		const auto bad = [](auto&& mutate_) {
			auto nodes = sample();
			mutate_(nodes);
			return DockTree::fromNodes(std::move(nodes), 1, {}).has_value();
		};
		EXPECT_TRUE(bad([](Vector<DockNode>&) {}));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) {
			n_.push_back(DockSplit { 5, SplitAxis::eVertical, { 2 }, { 1.F } });
			std::get<DockSplit>(n_[0]).children = { 5, 3, 4 };
		}));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) {
			std::get<DockSplit>(n_[0]).fractions = { std::numeric_limits<float>::quiet_NaN(), 0.5F, 0.5F };
		}));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) { std::get<DockSplit>(n_[0]).fractions = { -0.2F, 0.8F, 0.4F }; }));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) { std::get<DockStack>(n_[3]).panels = { pid("A") }; }));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) { n_.push_back(DockStack { 9, { pid("Z") }, 0 }); }));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) { std::get<DockSplit>(n_[0]).children[2] = 9; }));
		EXPECT_FALSE(bad([](Vector<DockNode>& n_) { std::get<DockSplit>(n_[0]).fractions[0] = 0.5F; }));
	}

	TEST(DockTree, FromNodesRejectsWrappingIds) {
		auto nodes = sample();
		std::get<DockStack>(nodes[3]).id = std::numeric_limits<u64>::max();
		std::get<DockSplit>(nodes[0]).children[2] = std::numeric_limits<u64>::max();
		EXPECT_FALSE(DockTree::fromNodes(std::move(nodes), 1, {}).has_value());
	}

	TEST(DockTree, FromNodesRejectsBadCollapsed) {
		EXPECT_FALSE(DockTree::fromNodes(sample(), 1, { { pid("A"), EdgeStrip::eNone } }).has_value());
		EXPECT_FALSE(DockTree::fromNodes(sample(), 1, { { pid("A"), EdgeStrip::eLeft }, { pid("A"), EdgeStrip::eRight } }).has_value());
		EXPECT_FALSE(DockTree::fromNodes(sample(), 1, { { pid("A"), static_cast<EdgeStrip>(9) } }).has_value());
	}

	TEST(DockTree, SetCollapsedIgnoresUnknownPanel) {
		auto tree = DockTree {};
		tree.insertIntoStack(tree.root(), pid("A"), None);
		tree.setCollapsed(pid("Z"), EdgeStrip::eLeft);
		EXPECT_TRUE(tree.collapsedPanels().empty());
	}

	TEST(DockTree, SideDockOntoUnknownStackPanics) {
		auto tree = DockTree {};
		tree.insertIntoStack(tree.root(), pid("A"), None);
		EXPECT_DEATH(tree.dock(999, DockSide::eLeft, pid("B")), "");
	}

	/**/

	namespace {
		PanelId pid(String key_) {
			return PanelId { String { "k" }, std::move(key_) };
		}

		ref<const DockStack> stackAt(ref<const DockTree> tree_, const u64 id_) {
			return std::get<DockStack>(*tree_.node(id_));
		}

		ref<const DockSplit> splitAt(ref<const DockTree> tree_, const u64 id_) {
			return std::get<DockSplit>(*tree_.node(id_));
		}

		Vector<DockNode> sample() {
			auto nodes = Vector<DockNode> {};
			nodes.push_back(DockSplit { 1, SplitAxis::eHorizontal, { 2, 3, 4 }, { 0.2F, 0.6F, 0.2F } });
			nodes.push_back(DockStack { 2, { pid("A") }, 0 });
			nodes.push_back(DockStack { 3, { pid("B"), pid("C") }, 1 });
			nodes.push_back(DockStack { 4, { pid("D") }, 0 });
			return nodes;
		}
	}
}
