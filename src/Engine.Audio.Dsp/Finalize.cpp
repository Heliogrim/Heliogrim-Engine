module;
module Engine.Audio.Dsp;

import Engine.Asserts;
import Engine.Common;
import Engine.Memory;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine;
using namespace hg;

namespace hg::engine::audio::dsp {
	namespace {
		[[nodiscard]] constexpr std::size_t aligned(const std::size_t bytes_) noexcept;
	}
}

FinalizedGraph::FinalizedGraph(
	ref<memory::PagePool> pool_,
	mref<sptr<const CompiledGraph>> compiled_,
	ref<const BlockFormat> format_
) :
	_compiled(std::move(compiled_)),
	_format(format_),
	_fft(format_.stftSize),
	_arena(make_uptr<arena_type>(pool_)) {
	const auto nodes = _compiled->nodes();

	auto parameterCount = 0uz;
	for (const auto& node : nodes) {
		parameterCount += node.parameters.size();
	}

	_slots = {
		static_cast<ptr<Slot>>(_arena->allocate(nodes.size() * sizeof(Slot), alignof(Slot))),
		nodes.size()
	};
	_parameters = {
		static_cast<ptr<f32>>(_arena->allocate(std::max(parameterCount, 1uz) * sizeof(f32), alignof(f32))),
		parameterCount
	};

	_window = {
		static_cast<ptr<f32>>(_arena->allocate(_format.stftSize * sizeof(f32), alignment)),
		_format.stftSize
	};
	stftWindow(_window);

	// Inputs precede their node and every node reaches the output, so the last one ends the longest path
	auto arrival = std::vector<u32>(nodes.size(), 0u);
	for (auto i = 0uz; i < nodes.size(); ++i) {
		for (const auto input : nodes[i].inputs) {
			arrival[i] = std::max(arrival[i], arrival[input]);
		}
		arrival[i] += nodeInfo(nodes[i].kind).latency(_format);
	}
	_latency = arrival.back();

	auto constantBytes = 0uz;
	auto parameters = 0uz;
	for (auto i = 0uz; i < nodes.size(); ++i) {
		const auto& info = nodeInfo(nodes[i].kind);
		const auto stateBytes = std::size_t { info.stateBytes(_format) };
		std::construct_at(
			&_slots[i],
			Slot { .constants = constantBytes, .state = _stateBytes, .stateBytes = stateBytes, .parameters = parameters }
		);

		for (const auto& parameter : nodes[i].parameters) {
			_parameters[parameters++] = parameter.value;
		}
		constantBytes += aligned(info.constantBytes(_format));
		_stateBytes += aligned(stateBytes);
	}

	const auto allocated = std::max(constantBytes, alignment);
	_constants = { static_cast<ptr<std::byte>>(_arena->allocate(allocated, alignment)), constantBytes };
	std::ranges::fill(_constants, std::byte {});

	for (auto i = 0uz; i < nodes.size(); ++i) {
		const auto& info = nodeInfo(nodes[i].kind);
		info.finalize(
			_format,
			_parameters.subspan(_slots[i].parameters, nodes[i].parameters.size()),
			_constants.subspan(_slots[i].constants, info.constantBytes(_format)),
			_fft
		);
	}
}

ref<const CompiledGraph> FinalizedGraph::compiled() const noexcept {
	return *_compiled;
}

ref<const BlockFormat> FinalizedGraph::format() const noexcept {
	return _format;
}

ref<const RealFft> FinalizedGraph::fft() const noexcept {
	return _fft;
}

std::span<const f32> FinalizedGraph::window() const noexcept {
	return _window;
}

u32 FinalizedGraph::latency() const noexcept {
	return _latency;
}

std::span<const FinalizedGraph::Slot> FinalizedGraph::slots() const noexcept {
	return _slots;
}

std::span<const f32> FinalizedGraph::parameters() const noexcept {
	return _parameters;
}

std::span<const std::byte> FinalizedGraph::constants() const noexcept {
	return _constants;
}

std::size_t FinalizedGraph::stateBytes() const noexcept {
	return _stateBytes;
}

FinalizedGraph hg::engine::audio::dsp::finalize(
	ref<memory::PagePool> pool_,
	sptr<const CompiledGraph> compiled_,
	ref<const BlockFormat> format_
) {
	::hg::assertrt(compiled_ != nullptr);
	::hg::assertrt(isValid(format_));
	return FinalizedGraph { pool_, std::move(compiled_), format_ };
}

/**/

namespace hg::engine::audio::dsp {
	namespace {
		[[nodiscard]] constexpr std::size_t aligned(const std::size_t bytes_) noexcept {
			return (bytes_ + FinalizedGraph::alignment - 1uz) & ~(FinalizedGraph::alignment - 1uz);
		}
	}
}
