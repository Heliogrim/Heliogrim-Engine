#include "DockTree.hpp"

import Engine.Common;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg;

namespace {
	constexpr auto maxNodeId = u64 { 1 } << 32;

	u64 idOf(ref<const DockNode> node_);
	ptr<DockNode> find(ref<Vector<DockNode>> nodes_, const u64 id_);
	ptr<DockSplit> parentOf(ref<Vector<DockNode>> nodes_, const u64 id_);
	void eraseNode(ref<Vector<DockNode>> nodes_, const u64 id_);
	void collect(ref<const Vector<DockNode>> nodes_, const u64 id_, ref<Vector<u64>> out_);
	Opt<PanelId> firstPanel(ref<const Vector<DockNode>> nodes_, const u64 id_);
}

DockTree::DockTree() :
	_nodes(),
	_root(1),
	_next(2),
	_collapsed() {
	_nodes.push_back(DockStack { 1, {}, 0 });
}

u64 DockTree::root() const noexcept {
	return _root;
}

ptr<const DockNode> DockTree::node(const u64 id_) const noexcept {
	const auto it = FindIf(_nodes, [&](const auto& n_) { return idOf(n_) == id_; });
	return it != _nodes.end() ? &*it : nullptr;
}

ref<const Vector<DockNode>> DockTree::nodes() const noexcept {
	return _nodes;
}

Vector<u64> DockTree::stacks() const {
	auto out = Vector<u64> {};
	collect(_nodes, _root, out);
	return out;
}

Opt<u64> DockTree::stackOf(ref<const PanelId> panel_) const {
	for (const auto& n : _nodes) {
		if (const auto* st = std::get_if<DockStack>(&n);
			st != nullptr && std::ranges::find(st->panels, panel_) != st->panels.end()) {
			return st->id;
		}
	}
	return None;
}

void DockTree::insertIntoStack(const u64 stack_, mref<PanelId> panel_, const Opt<u32> at_) {
	auto* st = std::get_if<DockStack>(find(_nodes, stack_));
	if (st == nullptr) {
		::hg::panic("DockTree: unknown stack");
	}

	const auto at = std::min<u32>(at_.value_or(static_cast<u32>(st->panels.size())), static_cast<u32>(st->panels.size()));
	st->panels.insert(st->panels.begin() + at, std::move(panel_));
	st->active = at;
}

u64 DockTree::dock(const u64 targetStack_, const DockSide side_, mref<PanelId> panel_) {
	if (side_ == DockSide::eCenter) {
		insertIntoStack(targetStack_, std::move(panel_), None);
		return targetStack_;
	}

	const auto axis = (side_ == DockSide::eLeft || side_ == DockSide::eRight) ? SplitAxis::eHorizontal : SplitAxis::eVertical;
	const auto before = side_ == DockSide::eLeft || side_ == DockSide::eTop;

	if (std::get_if<DockStack>(find(_nodes, targetStack_)) == nullptr) {
		::hg::panic("DockTree: unknown stack");
	}

	const auto fresh = _next++;
	auto stack = DockStack { fresh, {}, 0 };
	stack.panels.push_back(std::move(panel_));

	auto* parent = parentOf(_nodes, targetStack_);
	if (parent != nullptr && parent->axis == axis) {
		// Halve the target's share between it and the new stack so the sum stays 1.
		const auto ti = static_cast<std::size_t>(std::ranges::find(parent->children, targetStack_) - parent->children.begin());
		const auto half = parent->fractions[ti] * 0.5F;
		parent->fractions[ti] = half;
		const auto at = before ? ti : ti + 1;
		parent->children.insert(parent->children.begin() + at, fresh);
		parent->fractions.insert(parent->fractions.begin() + at, half);
		_nodes.push_back(std::move(stack));
		return fresh;
	}

	const auto splitId = _next++;
	auto split = DockSplit { splitId, axis, {}, { 0.5F, 0.5F } };
	split.children = before ? Vector<u64> { fresh, targetStack_ } : Vector<u64> { targetStack_, fresh };

	if (parent != nullptr) {
		std::ranges::replace(parent->children, targetStack_, splitId);

	} else {
		_root = splitId;
	}
	_nodes.push_back(std::move(stack));
	_nodes.push_back(std::move(split));
	return fresh;
}

u64 DockTree::move(ref<const PanelId> panel_, const u64 targetStack_, const DockSide side_) {
	const auto source = stackOf(panel_);
	if (not source.has_value()) {
		return targetStack_;
	}

	if (*source == targetStack_) {
		const auto& st = std::get<DockStack>(*node(*source));
		if (st.panels.size() == 1 || side_ == DockSide::eCenter) {
			return targetStack_;
		}
	}

	auto copy = PanelId { panel_ };
	const auto at = static_cast<u32>(
		std::ranges::find(std::get<DockStack>(*node(*source)).panels, panel_) - std::get<DockStack>(*node(*source)).panels.begin()
	);
	const auto result = dock(targetStack_, side_, std::move(copy));
	// The source may be the target: the duplicate sits behind `at` only when docked into another stack.
	removeAt(*source, at);
	return result;
}

Opt<PanelId> DockTree::remove(ref<const PanelId> panel_) {
	const auto sid = stackOf(panel_);
	if (not sid.has_value()) {
		return None;
	}

	std::erase_if(_collapsed, [&](const auto& c_) { return c_.first == panel_; });
	const auto& panels = std::get<DockStack>(*node(*sid)).panels;
	return removeAt(*sid, static_cast<u32>(std::ranges::find(panels, panel_) - panels.begin()));
}

void DockTree::activate(ref<const PanelId> panel_) {
	const auto sid = stackOf(panel_);
	if (not sid.has_value()) {
		return;
	}

	auto& st = std::get<DockStack>(*find(_nodes, *sid));
	st.active = static_cast<u32>(std::ranges::find(st.panels, panel_) - st.panels.begin());
}

void DockTree::setFractions(const u64 split_, std::span<const float> fractions_) {
	auto* sp = std::get_if<DockSplit>(find(_nodes, split_));
	if (sp != nullptr && sp->fractions.size() == fractions_.size()) {
		sp->fractions.assign(fractions_.begin(), fractions_.end());
	}
}

void DockTree::setCollapsed(ref<const PanelId> panel_, const EdgeStrip strip_) {
	std::erase_if(_collapsed, [&](const auto& c_) { return c_.first == panel_; });
	// A collapse of a panel outside every stack would make the saved layout fail fromNodes.
	if (strip_ != EdgeStrip::eNone && stackOf(panel_).has_value()) {
		_collapsed.emplace_back(panel_, strip_);
	}
}

EdgeStrip DockTree::collapsed(ref<const PanelId> panel_) const {
	const auto it = FindIf(_collapsed, [&](const auto& c_) { return c_.first == panel_; });
	return it != _collapsed.end() ? it->second : EdgeStrip::eNone;
}

Vector<std::pair<PanelId, EdgeStrip>> DockTree::collapsedPanels() const {
	return _collapsed;
}

Opt<PanelId> DockTree::removeAt(const u64 stack_, const u32 at_) {
	auto* st = std::get_if<DockStack>(find(_nodes, stack_));
	if (st == nullptr) {
		::hg::panic("DockTree: unknown stack");
	}

	st->panels.erase(st->panels.begin() + at_);
	if (not st->panels.empty()) {
		if (at_ < st->active) {
			--st->active;

		} else if (at_ == st->active) {
			st->active = std::min<u32>(st->active, static_cast<u32>(st->panels.size()) - 1);
		}
		return st->panels[st->active];
	}

	if (stack_ == _root) {
		return None;
	}

	auto* parent = parentOf(_nodes, stack_);
	const auto parentId = parent->id;
	const auto idx = static_cast<std::size_t>(std::ranges::find(parent->children, stack_) - parent->children.begin());
	const auto freed = parent->fractions[idx];
	parent->children.erase(parent->children.begin() + idx);
	parent->fractions.erase(parent->fractions.begin() + idx);
	const auto rest = 1.F - freed;
	for (auto& f : parent->fractions) {
		f = rest > 1e-6F ? f / rest : 1.F / static_cast<float>(parent->fractions.size());
	}
	const auto result = parent->children[std::min(idx, parent->children.size() - 1)];
	const auto single = parent->children.size() == 1;
	const auto only = parent->children[0];
	// Resolve before flattening below may erase `result`.
	auto replacement = firstPanel(_nodes, result);
	eraseNode(_nodes, stack_);

	if (single) {
		auto* grand = parentOf(_nodes, parentId);
		if (grand == nullptr) {
			_root = only;

		} else {
			const auto gi = static_cast<std::size_t>(std::ranges::find(grand->children, parentId) - grand->children.begin());
			const auto* inner = std::get_if<DockSplit>(find(_nodes, only));
			if (inner != nullptr && inner->axis == grand->axis) {
				// Flatten so no same-axis split nests.
				const auto share = grand->fractions[gi];
				auto kids = inner->children;
				auto fracs = inner->fractions;
				for (auto& f : fracs) {
					f *= share;
				}
				grand->children.erase(grand->children.begin() + gi);
				grand->fractions.erase(grand->fractions.begin() + gi);
				grand->children.insert(grand->children.begin() + gi, kids.begin(), kids.end());
				grand->fractions.insert(grand->fractions.begin() + gi, fracs.begin(), fracs.end());
				eraseNode(_nodes, only);

			} else {
				grand->children[gi] = only;
			}
		}
		eraseNode(_nodes, parentId);
	}
	return replacement;
}

DockTree DockTree::single() {
	return DockTree {};
}

Opt<DockTree> DockTree::fromNodes(
	mref<Vector<DockNode>> nodes_,
	const u64 root_,
	mref<Vector<std::pair<PanelId, EdgeStrip>>> collapsed_
) {
	auto ids = DenseSet<u64> {};
	auto parents = DenseMap<u64, u32> {};
	auto seen = DenseSet<std::pair<String, String>> {};
	for (const auto& n : nodes_) {
		// Ids are handed out by `_next++`; a bound far below u64 max keeps `max + 1` from wrapping onto live ids.
		if (idOf(n) >= maxNodeId || not ids.insert(idOf(n)).second) {
			return None;
		}
	}

	if (not ids.contains(root_)) {
		return None;
	}

	for (const auto& n : nodes_) {
		if (const auto* sp = std::get_if<DockSplit>(&n)) {
			if (sp->children.size() < 2 || sp->children.size() != sp->fractions.size()) {
				return None;
			}

			auto sum = 0.F;
			for (const auto f : sp->fractions) {
				if (not std::isfinite(f) || f < 0.F) {
					return None;
				}

				sum += f;
			}
			if (std::abs(sum - 1.F) > 1e-3F) {
				return None;
			}

			for (const auto c : sp->children) {
				if (not ids.contains(c) || c == root_ || ++parents[c] > 1) {
					return None;
				}
			}

		} else {
			const auto& st = std::get<DockStack>(n);
			if (st.id != root_ && st.panels.empty()) {
				return None;
			}

			for (const auto& p : st.panels) {
				if (not seen.insert(std::pair { p.kind, p.key }).second) {
					return None;
				}
			}

			if (not st.panels.empty() && st.active >= st.panels.size()) {
				return None;
			}
		}
	}

	auto tree = DockTree {};
	tree._nodes = std::move(nodes_);
	tree._root = root_;
	tree._next = std::ranges::max(ids) + 1;

	// Every node must hang below the root (rejects detached cycles).
	auto visited = std::size_t { 0 };
	auto stack = Vector<u64> { root_ };
	while (not stack.empty()) {
		const auto id = stack.back();
		stack.pop_back();
		++visited;
		if (const auto* sp = std::get_if<DockSplit>(tree.node(id))) {
			stack.insert(stack.end(), sp->children.begin(), sp->children.end());
		}
	}
	if (visited != tree._nodes.size()) {
		return None;
	}

	auto collapsedSeen = DenseSet<std::pair<String, String>> {};
	for (const auto& c : collapsed_) {
		if (not tree.stackOf(c.first).has_value() || c.second < EdgeStrip::eLeft || c.second > EdgeStrip::eBottom ||
			not collapsedSeen.insert(std::pair { c.first.kind, c.first.key }).second) {
			return None;
		}
	}

	tree._collapsed = std::move(collapsed_);
	return tree;
}

/**/

namespace {
	u64 idOf(ref<const DockNode> node_) {
		return std::visit([](const auto& n_) { return n_.id; }, node_);
	}

	ptr<DockNode> find(ref<Vector<DockNode>> nodes_, const u64 id_) {
		const auto it = FindIf(nodes_, [&](const auto& n_) { return idOf(n_) == id_; });
		return it != nodes_.end() ? &*it : nullptr;
	}

	ptr<DockSplit> parentOf(ref<Vector<DockNode>> nodes_, const u64 id_) {
		for (auto& n : nodes_) {
			if (auto* sp = std::get_if<DockSplit>(&n);
				sp != nullptr && std::ranges::find(sp->children, id_) != sp->children.end()) {
				return sp;
			}
		}
		return nullptr;
	}

	void eraseNode(ref<Vector<DockNode>> nodes_, const u64 id_) {
		std::erase_if(nodes_, [id_](const auto& n_) { return idOf(n_) == id_; });
	}

	void collect(ref<const Vector<DockNode>> nodes_, const u64 id_, ref<Vector<u64>> out_) {
		for (const auto& n : nodes_) {
			if (idOf(n) != id_) {
				continue;
			}

			if (const auto* sp = std::get_if<DockSplit>(&n)) {
				for (const auto child : sp->children) {
					collect(nodes_, child, out_);
				}

			} else {
				out_.push_back(id_);
			}
			return;
		}
	}

	Opt<PanelId> firstPanel(ref<const Vector<DockNode>> nodes_, const u64 id_) {
		auto ids = Vector<u64> {};
		collect(nodes_, id_, ids);
		for (const auto sid : ids) {
			for (const auto& n : nodes_) {
				if (const auto* st = std::get_if<DockStack>(&n); st != nullptr && st->id == sid && not st->panels.empty()) {
					return st->panels[st->active];
				}
			}
		}
		return None;
	}
}
