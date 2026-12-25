module;
module Engine.Audio.Dsp;

import Engine.Common;
import Engine.Memory;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg;

namespace {
	// A node adds at most one conversion, a mix buffer and an output buffer, so `u16` holds every index
	constexpr std::size_t maxNodes = std::numeric_limits<u16>::max() / 4u;

	constexpr u32 none = ~0u;

	struct Schedule {
		/** Topological, holds only nodes that reach the output. */
		Vector<u32> order;
		/** Sources per graph node. */
		Vector<Vector<u32>> inputs;
		/** Targets per graph node, dropped ones included. */
		Vector<Vector<u32>> outputs;
	};

	struct Planned {
		NodeKind kind;
		u32 source;
		/** Indices into the plan. */
		Vector<u32> inputs;
	};

	struct Program {
		Vector<Command> commands;
		u32 bufferCount = 0u;
	};

	[[nodiscard]] Result<Schedule, CompileError> schedule(ref<const Graph> graph_);

	[[nodiscard]] Schedule reorder(ref<const Graph> graph_, ref<const Schedule> schedule_);

	[[nodiscard]] Vector<Planned> insertConversions(ref<const Graph> graph_, ref<const Schedule> schedule_);

	[[nodiscard]] Program assignBuffers(ref<const Vector<Planned>> plan_);

	template <typename Type_>
	[[nodiscard]] std::span<Type_> allocateArray(ref<engine::memory::Arena<AudioDomain>> arena_, const std::size_t count_);
}

CompiledGraph::CompiledGraph(ref<memory::PagePool> pool_) :
	_arena(make_uptr<arena_type>(pool_)) {}

std::span<const Command> CompiledGraph::commands() const noexcept {
	return _commands;
}

std::span<const CompiledGraph::Node> CompiledGraph::nodes() const noexcept {
	return _nodes;
}

u32 CompiledGraph::bufferCount() const noexcept {
	return _bufferCount;
}

u32 CompiledGraph::latency() const noexcept {
	return _latency;
}

std::span<const NodeKind> CompiledGraph::originalOrder() const noexcept {
	return _originalOrder;
}

std::span<const NodeKind> CompiledGraph::order() const noexcept {
	return _order;
}

Result<CompiledGraph, CompileError> hg::engine::audio::dsp::compile(
	ref<memory::PagePool> pool_,
	ref<const Graph> graph_,
	ref<const CompileOptions> options_
) {
	const auto original = schedule(graph_);
	if (not original.has_value()) {
		return Unexpected<CompileError> { original.error() };
	}

	const auto originalPlan = insertConversions(graph_, *original);
	const auto plan = options_.reorder ? insertConversions(graph_, reorder(graph_, *original)) : originalPlan;
	const auto program = assignBuffers(plan);

	/**/

	auto compiled = CompiledGraph { pool_ };
	const auto sources = graph_.nodes();

	auto parameterCount = 0uz;
	for (const auto& node : plan) {
		parameterCount += node.source == none ? 0uz : sources[node.source].parameters.size();
	}

	auto& arena = *compiled._arena;
	const auto parameters = allocateArray<Parameter>(arena, parameterCount);
	const auto nodes = allocateArray<CompiledGraph::Node>(arena, plan.size());
	const auto order = allocateArray<NodeKind>(arena, plan.size());
	auto nextParameter = 0uz;

	auto arrival = Vector<u32>(plan.size(), 0u);
	for (auto i = 0uz; i < plan.size(); ++i) {
		const auto& node = plan[i];

		auto own = std::span<Parameter> {};
		if (node.source != none) {
			const auto& values = sources[node.source].parameters;
			own = parameters.subspan(nextParameter, values.size());
			std::ranges::copy(values, own.begin());
			nextParameter += values.size();
		}

		nodes[i] = { .kind = node.kind, .source = { node.source }, .parameters = own };
		order[i] = node.kind;

		for (const auto input : node.inputs) {
			arrival[i] = std::max(arrival[i], arrival[input]);
		}
		arrival[i] += nodeInfo(node.kind).latency;
	}

	const auto originalOrder = allocateArray<NodeKind>(arena, originalPlan.size());
	std::ranges::transform(originalPlan, originalOrder.begin(), &Planned::kind);

	const auto commands = allocateArray<Command>(arena, program.commands.size());
	std::ranges::copy(program.commands, commands.begin());

	compiled._nodes = nodes;
	compiled._commands = commands;
	compiled._originalOrder = originalOrder;
	compiled._order = order;
	compiled._bufferCount = program.bufferCount;
	// Every node reaches the output, so it comes last and ends the longest path
	compiled._latency = arrival.back();
	return Expected<CompiledGraph> { std::move(compiled) };
}

/**/

namespace {
	Result<Schedule, CompileError> schedule(ref<const Graph> graph_) {
		const auto nodes = graph_.nodes();

		if (graph_.hasUnknownNode()) {
			return Unexpected<CompileError> { CompileError::eUnknownNode };
		}

		if (nodes.size() > maxNodes) {
			return Unexpected<CompileError> { CompileError::eTooManyNodes };
		}

		auto outputCount = 0uz;
		for (const auto& node : nodes) {
			if (node.kind == NodeKind::eAnalysis || node.kind == NodeKind::eSynthesis) {
				return Unexpected<CompileError> { CompileError::eUnknownNode };
			}

			outputCount += node.kind == NodeKind::eOutput ? 1uz : 0uz;
		}

		auto result = Schedule {
			.order = {},
			.inputs = Vector<Vector<u32>>(nodes.size()),
			.outputs = Vector<Vector<u32>>(nodes.size())
		};
		for (const auto& [from, to] : graph_.edges()) {
			const auto target = nodes[to.value].kind;
			if (target == NodeKind::eInput || target == NodeKind::eSine || nodes[from.value].kind == NodeKind::eOutput) {
				return Unexpected<CompileError> { CompileError::eInvalidConnection };
			}

			result.inputs[to.value].push_back(from.value);
			result.outputs[from.value].push_back(to.value);
		}

		if (outputCount != 1uz) {
			return Unexpected<CompileError> { outputCount == 0uz ? CompileError::eNoOutput : CompileError::eMultipleOutputs };
		}

		/**/

		// Kahn, the smallest ready id first
		auto pending = Vector<std::size_t>(nodes.size());
		auto ready = std::priority_queue<u32, Vector<u32>, std::greater<>> {};
		for (u32 id = 0; id < nodes.size(); ++id) {
			pending[id] = result.inputs[id].size();
			if (pending[id] == 0uz) {
				ready.push(id);
			}
		}

		auto sorted = Vector<u32> {};
		while (not ready.empty()) {
			const auto id = ready.top();
			ready.pop();
			sorted.push_back(id);

			for (const auto target : result.outputs[id]) {
				if (--pending[target] == 0uz) {
					ready.push(target);
				}
			}
		}

		if (sorted.size() != nodes.size()) {
			return Unexpected<CompileError> { CompileError::eCycle };
		}

		/**/

		auto reaches = Vector<bool>(nodes.size(), false);
		for (const auto id : sorted | std::views::reverse) {
			reaches[id] = nodes[id].kind == NodeKind::eOutput
				|| std::ranges::any_of(result.outputs[id], [&](const auto target_) { return reaches[target_]; });
		}

		std::ranges::copy_if(sorted, std::back_inserter(result.order), [&](const auto id_) { return reaches[id_]; });
		return result;
	}

	Schedule reorder(ref<const Graph> graph_, ref<const Schedule> schedule_) {
		const auto nodes = graph_.nodes();
		const auto& [order, inputs, outputs] = schedule_;

		auto position = Vector<u32>(nodes.size(), none);
		for (u32 i = 0; i < order.size(); ++i) {
			position[order[i]] = i;
		}

		const auto kept = [&](const u32 id_) { return position[id_] != none; };
		const auto movable = [&](const u32 id_) {
			const auto& node = nodes[id_];
			return nodeInfo(node.kind).linearTimeInvariant && not node.bypassable
				&& std::ranges::all_of(node.parameters, [](const auto& p_) { return p_.mode == ParameterMode::eConst; })
				&& inputs[id_].size() == 1uz && std::ranges::count_if(outputs[id_], kept) == 1;
		};
		const auto next = [&](const u32 id_) { return *std::ranges::find_if(outputs[id_], kept); };
		const auto domain = [&](const u32 id_) { return nodeInfo(nodes[id_].kind).in; };

		auto result = schedule_;
		for (const auto head : order) {
			if (not movable(head) || movable(inputs[head].front())) {
				continue;
			}

			// The neighbours of a run are not movable, so no other run changes them
			const auto source = inputs[head].front();
			auto run = Vector<u32> { head };
			auto consumer = next(head);
			for (; movable(consumer); consumer = next(consumer)) {
				run.push_back(consumer);
			}

			const auto conversions = [&](ref<const Vector<u32>> run_) {
				auto count = 0u;
				auto current = nodeInfo(nodes[source].kind).out;
				for (const auto id : run_) {
					count += domain(id) != current ? 1u : 0u;
					current = domain(id);
				}
				return count + (domain(consumer) != current ? 1u : 0u);
			};

			auto best = run;
			for (const auto first : { Domain::eTime, Domain::eSpectral }) {
				auto candidate = run;
				std::ranges::stable_partition(candidate, [&](const auto id_) { return domain(id_) == first; });
				if (conversions(candidate) < conversions(best)) {
					best = std::move(candidate);
				}
			}

			auto previous = source;
			for (auto i = 0uz; i < run.size(); ++i) {
				result.order[position[run[i]]] = best[i];
				result.inputs[best[i]] = { previous };
				previous = best[i];
			}
			std::ranges::replace(result.inputs[consumer], run.back(), previous);
		}
		return result;
	}

	Vector<Planned> insertConversions(ref<const Graph> graph_, ref<const Schedule> schedule_) {
		const auto nodes = graph_.nodes();

		auto plan = Vector<Planned> {};
		auto planned = Vector<u32>(nodes.size(), none);
		// Only two domains exist, so one conversion per output serves all its readers
		auto converted = Vector<u32>(nodes.size(), none);

		for (const auto id : schedule_.order) {
			const auto kind = nodes[id].kind;
			const auto domain = nodeInfo(kind).in;

			auto inputs = Vector<u32> {};
			for (const auto source : schedule_.inputs[id]) {
				if (nodeInfo(nodes[source].kind).out == domain) {
					inputs.push_back(planned[source]);
					continue;
				}

				if (converted[source] == none) {
					converted[source] = static_cast<u32>(plan.size());
					const auto conversion = domain == Domain::eSpectral ? NodeKind::eAnalysis : NodeKind::eSynthesis;
					plan.push_back({ .kind = conversion, .source = none, .inputs = { planned[source] } });
				}
				inputs.push_back(converted[source]);
			}

			planned[id] = static_cast<u32>(plan.size());
			plan.push_back({ .kind = kind, .source = id, .inputs = std::move(inputs) });
		}
		return plan;
	}

	Program assignBuffers(ref<const Vector<Planned>> plan_) {
		auto readers = Vector<u32>(plan_.size(), 0u);
		for (const auto& node : plan_) {
			for (const auto input : node.inputs) {
				++readers[input];
			}
		}

		auto program = Program {};
		auto buffers = Vector<u16>(plan_.size());
		auto free = Vector<u16> {};

		const auto acquire = [&] {
			if (free.empty()) {
				return static_cast<u16>(program.bufferCount++);
			}

			const auto buffer = free.back();
			free.pop_back();
			return buffer;
		};

		for (auto i = 0uz; i < plan_.size(); ++i) {
			const auto& node = plan_[i];
			const auto index = static_cast<u16>(i);

			auto in = u16 {};
			// A cleared or mixed buffer is read by this node only
			auto lastReader = true;
			if (node.inputs.size() == 1uz) {
				const auto input = node.inputs.front();
				in = buffers[input];
				lastReader = --readers[input] == 0u;

			} else {
				in = acquire();
				program.commands.push_back({ .op = Command::Op::eClear, .node = index, .in = in, .out = in });

				for (const auto input : node.inputs) {
					program.commands.push_back({ .op = Command::Op::eMixAdd, .node = index, .in = buffers[input], .out = in });
					if (--readers[input] == 0u) {
						free.push_back(buffers[input]);
					}
				}
			}

			// Conversions change the layout of the buffer, so they never work in place
			const auto inPlace = lastReader && nodeInfo(node.kind).in == nodeInfo(node.kind).out;
			const auto out = inPlace ? in : acquire();
			if (lastReader && not inPlace) {
				free.push_back(in);
			}

			program.commands.push_back({ .op = Command::Op::eProcess, .node = index, .in = in, .out = out });
			buffers[i] = out;
		}
		return program;
	}

	template <typename Type_>
	std::span<Type_> allocateArray(ref<engine::memory::Arena<AudioDomain>> arena_, const std::size_t count_) {
		static_assert(std::is_trivially_destructible_v<Type_>, "The arena runs no destructors.");

		auto* const data = static_cast<ptr<Type_>>(arena_.allocate(count_ * sizeof(Type_), alignof(Type_)));
		std::uninitialized_value_construct_n(data, count_);
		return { data, count_ };
	}
}
