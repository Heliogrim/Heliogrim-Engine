#include "ReactorBuild.hpp"

#include "../Actor/Class/ActorClass.hpp"

import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	using Kind = ReactorBuildError::Kind;
	using Errors = Vector<ReactorBuildError>;
	using What = decltype(ReactorBuildError::what);

	struct Resource {
		Vector<u32> writers;
		Vector<u32> readers;
	};

	[[nodiscard]] ReactorId idOf(const u32 index_) noexcept;

	void pushUnique(ref<Vector<u32>> into_, const u32 index_);
}

ShapeDesc OwnedShapeDesc::view() const noexcept {
	return { shape, std::span<const ShapeEntry> { entries } };
}

OwnedShapeDesc hg::engine::acs::describeShape(ref<const ::hg::ActorClass> class_) {
	auto out = OwnedShapeDesc { std::addressof(class_), {} };
	const auto entries = class_.entries();
	const auto types = class_.entryTypes();
	out.entries.reserve(entries.size());
	for (const auto& entry : entries) {
		const auto tag = types[entry.typeIndex].tag;
		// shortcut: counts earlier entries per entry, quadratic in the entries of one class; fine for tens of entries.
		const auto ordinal = std::ranges::count_if(
			out.entries,
			[&](const ShapeEntry& other_) { return other_.tag == tag; }
		);
		out.entries.push_back({ tag, entry.offset, static_cast<u16>(ordinal) });
	}
	return out;
}

Result<ReactorTables, Vector<ReactorBuildError>> hg::engine::acs::buildReactorTables(
	ref<const ReactorRegistry> registry_,
	const std::span<const ShapeDesc> shapes_
) {
	using Out = Result<ReactorTables, Errors>;

	const auto decls = registry_.decls();
	const auto count = static_cast<u32>(decls.size());
	auto errors = Errors {};
	// ReactorId and ReactorRow::position are u16; the sentinel 0xffff stays free.
	::hg::assertrt(count < 0xffffu);

	/**/

	// Declaration checks: identity, emits.
	// shortcut: reactors are keyed by function address; identical code folding can merge identical reactors, upgrade to an explicit id then.
	auto byFn = DenseMap<ReactorFn, u32> {};
	auto emitIds = Vector<Vector<MessageId>> (count);
	for (u32 i = 0u; i < count; ++i) {
		const auto& decl = decls[i];
		const auto [it, fresh] = byFn.emplace(decl.fn, i);
		if (not fresh) {
			errors.push_back({ Kind::eDuplicateReactor, { idOf(it->second), idOf(i) }, What { decl.fn } });
		}
		if (decl.feedbackWithoutEmit) {
			errors.push_back({ Kind::eFeedbackWithoutEmit, { idOf(i) }, What {} });
		}
		for (const auto& emit : decl.emits) {
			auto message = emit.message;
			if (message == unresolvedMessage) {
				const auto found = registry_.messages().find(emit.member);
				if (not found) {
					auto what = What { emit.member.message };
					if (emit.member.component.anchor != nullptr) {
						what = emit.member.component;
					}
					errors.push_back({ Kind::eUnknownMessage, { idOf(i) }, what });
					continue;
				}

				message = *found;
			}
			emitIds[i].push_back(message);
		}
	}
	if (not errors.empty()) {
		return Out::unexpected(std::move(errors));
	}

	/**/

	// shortcut: n*n byte matrices and an O(n^3) closure, fine for hundreds of reactors; bitsets or adjacency lists when n reaches thousands. The flow DFS is recursive: stack depth = longest reactor chain.
	// Declared edges.
	auto declared = Vector<u8>(static_cast<size_t>(count) * count, u8 { 0u });
	const auto declare = [&](const ReactorFn first_, const ReactorFn second_) {
		const auto from = byFn.find(first_);
		const auto to = byFn.find(second_);
		if (from == byFn.end() || to == byFn.end()) {
			auto error = ReactorBuildError { Kind::eUnknownReactor, {}, What { from == byFn.end() ? first_ : second_ } };
			if (from != byFn.end()) {
				error.reactors.push_back(idOf(from->second));

			} else if (to != byFn.end()) {
				error.reactors.push_back(idOf(to->second));
			}
			errors.push_back(std::move(error));
			return;
		}

		declared[static_cast<size_t>(from->second) * count + to->second] = 1u;
	};
	for (const auto& decl : decls) {
		for (const auto other : decl.before) {
			declare(decl.fn, other);
		}
	}
	for (const auto& pair : registry_.orderPairs()) {
		declare(pair.first, pair.second);
	}
	if (not errors.empty()) {
		return Out::unexpected(std::move(errors));
	}

	/**/

	// Transitive closure of the declared edges.
	auto reach = declared;
	for (u32 k = 0u; k < count; ++k) {
		for (u32 i = 0u; i < count; ++i) {
			if (not reach[static_cast<size_t>(i) * count + k]) {
				continue;
			}

			for (u32 j = 0u; j < count; ++j) {
				if (reach[static_cast<size_t>(k) * count + j]) {
					reach[static_cast<size_t>(i) * count + j] = 1u;
				}
			}
		}
	}
	const auto ordered = [&](const u32 a_, const u32 b_) {
		return reach[static_cast<size_t>(a_) * count + b_] || reach[static_cast<size_t>(b_) * count + a_];
	};

	/**/

	// Resources, in first-seen order.
	auto componentIndex = DenseMap<ComponentTag, u32> {};
	auto messageIndex = DenseMap<MessageTag, u32> {};
	auto resources = Vector<std::pair<What, Resource>> {};
	const auto resourceOf = [&](const auto tag_) -> ref<Resource> {
		auto& index = [&]() -> auto& {
			if constexpr (std::same_as<decltype(tag_), const ComponentTag>) { return componentIndex; } else { return messageIndex; }
		}();
		const auto [it, fresh] = index.emplace(tag_, static_cast<u32>(resources.size()));
		if (fresh) {
			resources.emplace_back(What { tag_ }, Resource {});
		}
		return resources[it->second].second;
	};
	for (u32 i = 0u; i < count; ++i) {
		for (const auto& param : decls[i].params) {
			if (param.kind == ParamKind::eSelf) {
				continue;
			}

			auto& resource = param.kind == ParamKind::eInbox ? resourceOf(param.message) : resourceOf(param.component);
			pushUnique(param.isMutable ? resource.writers : resource.readers, i);
		}
		for (const auto tag : decls[i].wakeOn) {
			pushUnique(resourceOf(tag).readers, i);
		}
	}

	/**/

	// Unordered writers: all pairs.
	for (const auto& [tag, resource] : resources) {
		for (size_t a = 0uz; a < resource.writers.size(); ++a) {
			for (size_t b = a + 1uz; b < resource.writers.size(); ++b) {
				const auto first = resource.writers[a];
				const auto second = resource.writers[b];
				if (not ordered(first, second)) {
					errors.push_back({ Kind::eUnorderedWriters, { idOf(first), idOf(second) }, tag });
				}
			}
		}
	}
	if (not errors.empty()) {
		return Out::unexpected(std::move(errors));
	}

	/**/

	// Derived edges: writer before reader unless the declaration already orders them.
	auto edge = declared;
	for (const auto& [tag, resource] : resources) {
		for (const auto writer : resource.writers) {
			for (const auto reader : resource.readers) {
				if (writer != reader && not ordered(writer, reader)) {
					edge[static_cast<size_t>(writer) * count + reader] = 1u;
				}
			}
		}
	}

	/**/

	// Kahn; the ready reactor registered first goes first.
	auto pending = Vector<u32>(count, 0u);
	for (u32 i = 0u; i < count; ++i) {
		for (u32 j = 0u; j < count; ++j) {
			pending[j] += edge[static_cast<size_t>(i) * count + j];
		}
	}
	auto level = Vector<u16>(count, u16 { 0u });
	auto done = Vector<u8>(count, u8 { 0u });
	auto sorted = Vector<u32> {};
	sorted.reserve(count);
	while (sorted.size() < count) {
		auto next = count;
		for (u32 i = 0u; i < count; ++i) {
			if (not done[i] && pending[i] == 0u) {
				next = i;
				break;
			}
		}
		if (next == count) {
			break;
		}

		done[next] = 1u;
		sorted.push_back(next);
		for (u32 j = 0u; j < count; ++j) {
			if (edge[static_cast<size_t>(next) * count + j]) {
				--pending[j];
				level[j] = std::max<u16>(level[j], static_cast<u16>(level[next] + 1u));
			}
		}
	}

	if (sorted.size() < count) {
		// Every remaining node has a remaining predecessor: walk back until one repeats.
		auto start = 0u;
		while (done[start]) {
			++start;
		}
		auto seen = Vector<u32>(count, count);
		auto walk = Vector<u32> {};
		auto at = start;
		while (seen[at] == count) {
			seen[at] = static_cast<u32>(walk.size());
			walk.push_back(at);
			for (u32 p = 0u; p < count; ++p) {
				if (not done[p] && edge[static_cast<size_t>(p) * count + at]) {
					at = p;
					break;
				}
			}
		}
		auto error = ReactorBuildError { Kind::eOrderCycle, {}, What {} };
		// The walk follows predecessors; reversed it is in edge order.
		for (auto k = walk.size(); k > seen[at]; --k) {
			error.reactors.push_back(idOf(walk[k - 1uz]));
		}
		errors.push_back(std::move(error));
		return Out::unexpected(std::move(errors));
	}

	auto tables = ReactorTables {};

	const auto inboxesOf = [&](const u32 index_) {
		auto out = Vector<MessageId> {};
		for (const auto& param : decls[index_].params) {
			if (param.kind == ParamKind::eInbox) {
				if (const auto found = registry_.messages().find(MemberKey { .message = param.message })) {
					out.push_back(*found);
				}
			}
		}
		return out;
	};
	auto inboxes = Vector<Vector<MessageId>> {};
	inboxes.reserve(count);
	for (u32 i = 0u; i < count; ++i) {
		inboxes.push_back(inboxesOf(i));
	}

	/**/

	// Flow edges A -> B; hard ones carry no feedback mark. shortcut: n*n again.
	auto hard = Vector<u8>(static_cast<size_t>(count) * count, u8 { 0u });
	for (u32 a = 0u; a < count; ++a) {
		for (size_t e = 0uz; e < decls[a].emits.size(); ++e) {
			const auto message = emitIds[a][e];
			const auto marked = decls[a].emits[e].feedback;
			const auto info = registry_.messages().info(message);
			for (u32 b = 0u; b < count; ++b) {
				auto hit = false;
				if (info.kind == MessageKind::eConsumed) {
					hit = std::ranges::contains(inboxes[b], message);

				} else {
					hit = std::ranges::contains(decls[b].wakeOn, info.component);
				}
				if (hit && marked) {
					tables.hasFeedback = true;

				} else if (hit) {
					hard[static_cast<size_t>(a) * count + b] = 1u;
				}
			}
		}
	}

	/**/

	// DFS over the hard edges: back edges are unmarked cycles, finish order gives the longest path.
	auto state = Vector<u8>(count, u8 { 0u });
	auto depth = Vector<u16>(count, u16 { 1u });
	auto stack = Vector<u32> {};
	const auto visit = [&](const auto& self_, const u32 at_) -> void {
		state[at_] = 1u;
		stack.push_back(at_);
		for (u32 to = 0u; to < count; ++to) {
			if (not hard[static_cast<size_t>(at_) * count + to]) {
				continue;
			}

			if (state[to] == 1u) {
				auto error = ReactorBuildError { Kind::eFlowCycle, {}, What {} };
				auto from = stack.begin();
				while (*from != to) {
					++from;
				}
				for (; from != stack.end(); ++from) {
					error.reactors.push_back(idOf(*from));
				}
				errors.push_back(std::move(error));

			} else if (state[to] == 0u) {
				self_(self_, to);
			}
			if (state[to] == 2u) {
				depth[at_] = std::max<u16>(depth[at_], static_cast<u16>(depth[to] + 1u));
			}
		}
		stack.pop_back();
		state[at_] = 2u;
	};
	for (u32 i = 0u; i < count; ++i) {
		if (state[i] == 0u) {
			visit(visit, i);
		}
	}
	if (not errors.empty()) {
		return Out::unexpected(std::move(errors));
	}

	/**/

	// Consumers and watchers, groups in first-seen order, members in linear order.
	const auto group = [&](auto&& keysOf_, ref<Vector<ReactorId>> list_, auto& map_) {
		auto slot = DenseMap<std::decay_t<decltype(map_.begin()->first)>, u32> {};
		auto keys = Vector<std::decay_t<decltype(map_.begin()->first)>> {};
		auto members = Vector<Vector<ReactorId>> {};
		for (const auto index : sorted) {
			for (const auto key : keysOf_(index)) {
				const auto [it, fresh] = slot.emplace(key, static_cast<u32>(keys.size()));
				if (fresh) {
					keys.push_back(key);
					members.emplace_back();
				}
				if (members[it->second].empty() || members[it->second].back() != idOf(index)) {
					members[it->second].push_back(idOf(index));
				}
			}
		}
		for (size_t k = 0uz; k < keys.size(); ++k) {
			map_.emplace(keys[k], IdRange { static_cast<u32>(list_.size()), static_cast<u32>(members[k].size()) });
			list_.insert(list_.end(), members[k].begin(), members[k].end());
		}
	};
	group(
		[&](const u32 index_) { return inboxes[index_]; },
		tables.consumerList,
		tables.consumers
	);
	group([&](const u32 index_) { return decls[index_].wakeOn; }, tables.watcherList, tables.watchers);

	tables.microCycleBound = count == 0u ? u16 { 1u } : *std::ranges::max_element(depth);

	for (u32 i = 0u; i < count; ++i) {
		const auto hasInbox = std::ranges::any_of(
			decls[i].params,
			[](const ParamDecl& param_) { return param_.kind == ParamKind::eInbox; }
		);
		if (not hasInbox && decls[i].wakeOn.empty() && not decls[i].maxDt.has_value()) {
			tables.neverWoken.push_back(idOf(i));
		}
	}

	/**/

	// Per shape: tag -> offsets in ordinal order. Lookup only; every iteration below is over vectors.
	auto shapeTags = Vector<DenseMap<ComponentTag, Vector<u32>>>(shapes_.size());
	auto knownTags = DenseSet<ComponentTag> {};
	for (size_t s = 0uz; s < shapes_.size(); ++s) {
		for (const auto& entry : shapes_[s].entries) {
			auto& offsets = shapeTags[s][entry.tag];
			// Each<T> reads offsetList in ordinal order; the caller supplies it, nothing sorts here.
			::hg::assertrt(entry.ordinal == offsets.size());
			offsets.push_back(entry.offset);
			knownTags.insert(entry.tag);
		}
	}
	const auto isFlag = [&](const FlagTag tag_) { return std::ranges::contains(registry_.flags(), tag_); };

	/**/

	// shortcut: reactors x shapes with a linear scan of the params, fine for hundreds of each; index by tag when shapes reach thousands.
	tables.requireFlags.reserve(count);
	tables.excludeFlags.reserve(count);
	auto perShape = Vector<Vector<u32>>(shapes_.size());
	for (u32 position = 0u; position < count; ++position) {
		const auto index = sorted[position];
		const auto& decl = decls[index];

		const auto flagsOf = [&](const Vector<GateTag>& tags_, ref<Vector<IdRange>> into_) {
			const auto begin = static_cast<u32>(tables.flagList.size());
			for (const auto tag : tags_) {
				if (isFlag(tag.flag)) {
					tables.flagList.push_back(tag.flag);

				} else if (not knownTags.contains(tag.component)) {
					errors.push_back({ Kind::eUnknownTag, { idOf(index) }, What { tag.component } });
				}
			}
			into_.push_back({ begin, static_cast<u32>(tables.flagList.size()) - begin });
		};
		flagsOf(decl.require, tables.requireFlags);
		flagsOf(decl.exclude, tables.excludeFlags);

		for (size_t s = 0uz; s < shapes_.size(); ++s) {
			const auto& tags = shapeTags[s];
			const auto has = [&](const ComponentTag tag_) { return tags.contains(tag_); };
			auto match = true;
			for (const auto& param : decl.params) {
				switch (param.kind) {
					case ParamKind::eComponent:
					case ParamKind::eEach: match = match && has(param.component); break;
					case ParamKind::eInbox: match = match && has(param.component); break;
					case ParamKind::eSelf: break;
				}
			}
			for (const auto tag : decl.wakeOn) {
				match = match && has(tag);
			}
			for (const auto tag : decl.require) {
				match = match && (isFlag(tag.flag) || has(tag.component));
			}
			for (const auto tag : decl.exclude) {
				match = match && (isFlag(tag.flag) || not has(tag.component));
			}
			if (not match) {
				continue;
			}

			const auto slotsBegin = static_cast<u32>(tables.slotList.size());
			for (const auto& param : decl.params) {
				if (param.kind == ParamKind::eComponent) {
					const auto& offsets = tags.find(param.component)->second;
					if (offsets.size() > 1uz) {
						errors.push_back({ Kind::eAmbiguousComponent, { idOf(index) }, What { param.component }, shapes_[s].shape });
						tables.slotList.push_back({ 0u, 0u });

					} else {
						tables.slotList.push_back({ offsets.front(), 1u });
					}

				} else if (param.kind == ParamKind::eEach) {
					const auto& offsets = tags.find(param.component)->second;
					::hg::assertrt(offsets.size() <= 0xffffuz);
					tables.slotList.push_back({ static_cast<u32>(tables.offsetList.size()), static_cast<u16>(offsets.size()) });
					tables.offsetList.insert(tables.offsetList.end(), offsets.begin(), offsets.end());

				} else {
					tables.slotList.push_back({ 0u, 0u });
				}
			}
			perShape[s].push_back(static_cast<u32>(tables.bindings.size()));
			tables.bindings.push_back(
				{ shapes_[s].shape, idOf(index), { slotsBegin, static_cast<u32>(tables.slotList.size()) - slotsBegin } }
			);
		}
	}
	if (not errors.empty()) {
		return Out::unexpected(std::move(errors));
	}

	for (size_t s = 0uz; s < shapes_.size(); ++s) {
		const auto [at, fresh] = tables.shapeBindings.emplace(
			shapes_[s].shape,
			IdRange { static_cast<u32>(tables.shapeBindingList.size()), static_cast<u32>(perShape[s].size()) }
		);
		// A shape given twice would double its bindings.
		::hg::assertrt(fresh);
		tables.shapeBindingList.insert(tables.shapeBindingList.end(), perShape[s].begin(), perShape[s].end());
	}

	/**/

	tables.rows.reserve(count);
	for (u32 position = 0u; position < count; ++position) {
		const auto index = sorted[position];
		const auto& decl = decls[index];
		const auto begin = static_cast<u32>(tables.emitList.size());
		for (size_t e = 0uz; e < decl.emits.size(); ++e) {
			auto emit = decl.emits[e];
			emit.message = emitIds[index][e];
			tables.emitList.push_back(emit);
		}
		::hg::assertrt(position <= 0xffffuz);
		tables.rows.push_back(
			ReactorRow {
				idOf(index),
				static_cast<u16>(position),
				level[index],
				decl.mounts,
				decl.maxDt,
				IdRange { begin, static_cast<u32>(decl.emits.size()) }
			}
		);
	}
	return Out { std::move(tables) };
}

/**/

namespace {
	ReactorId idOf(const u32 index_) noexcept {
		return ReactorId { static_cast<u16>(index_) };
	}

	void pushUnique(ref<Vector<u32>> into_, const u32 index_) {
		if (into_.empty() || into_.back() != index_) {
			into_.push_back(index_);
		}
	}
}
