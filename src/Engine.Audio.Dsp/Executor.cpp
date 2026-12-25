module;
#if defined(_M_ARM64)
#include <intrin.h>
#elif not defined(__aarch64__)
#include <xmmintrin.h>
#endif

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
		#if defined(_M_ARM64) || defined(__aarch64__)
		/** FPCR.FZ */
		constexpr auto flushMask = u64 { 1u } << 24u;
		#else
		/** MXCSR FTZ and DAZ */
		constexpr auto flushMask = u64 { 0x8040u };
		#endif

		[[nodiscard]] u64 readFloatMode() noexcept;

		void writeFloatMode(const u64 mode_) noexcept;
	}
}

VoiceState::VoiceState(ref<memory::PagePool> pool_, ref<const FinalizedGraph> graph_) :
	_compiled(graph_._compiled),
	_format(graph_.format()),
	_arena(make_uptr<arena_type>(pool_)) {
	constexpr auto alignment = FinalizedGraph::alignment;
	constexpr auto floats = alignment / sizeof(f32);

	const auto& format = graph_.format();
	const auto spectral = std::size_t { format.channels } * (format.blockSize / stftHop(format)) * stftBins(format) * 2uz;
	_stride = (spectral + floats - 1uz) / floats * floats;

	const auto constantBytes = graph_.constants().size();
	const auto stateBytes = graph_.stateBytes();
	const auto bufferCount = _stride * graph_.compiled().bufferCount();
	const auto parameterCount = graph_.parameters().size();
	const auto nodeCount = graph_.compiled().nodes().size();

	const auto bytes = constantBytes + stateBytes + (bufferCount + parameterCount) * sizeof(f32) + nodeCount * sizeof(u32);
	// Starting the lifetime of a byte array implicitly creates the objects the kernels read in it
	const auto memory = ::new (_arena->allocate(bytes, alignment)) std::byte[bytes];
	std::memset(memory, 0, bytes);

	_constants = { memory, constantBytes };
	_state = { memory + constantBytes, stateBytes };
	_buffers = { reinterpret_cast<ptr<f32>>(memory + constantBytes + stateBytes), bufferCount };
	_parameters = { _buffers.data() + bufferCount, parameterCount };
	_generations = { reinterpret_cast<ptr<u32>>(_parameters.data() + parameterCount), nodeCount };

	std::ranges::copy(graph_.constants(), _constants.begin());
	std::ranges::copy(graph_.parameters(), _parameters.begin());
}

bool VoiceState::builtFor(ref<const FinalizedGraph> graph_) const noexcept {
	return _compiled.get() == &graph_.compiled() && _format == graph_.format();
}

void hg::engine::audio::dsp::setParameter(
	ref<const FinalizedGraph> graph_,
	ref<VoiceState> voice_,
	const NodeId node_,
	const u32 parameter_,
	const f32 value_
) noexcept {
	::hg::assertrt(voice_.builtFor(graph_));

	const auto found = findNode(graph_.compiled(), node_);
	if (found == nullptr || parameter_ >= found->parameters.size()) {
		return;
	}

	const auto& slot = graph_.slots()[static_cast<std::size_t>(found - graph_.compiled().nodes().data())];
	const auto& info = nodeInfo(found->kind);
	::hg::assertrt(not info.prepared);

	const auto values = voice_._parameters.subspan(slot.parameters, found->parameters.size());
	values[parameter_] = value_;

	const auto constants = voice_._constants.subspan(slot.constants, info.constantBytes(graph_.format()));
	info.finalize(graph_.format(), values, constants, graph_.transforms());
}

void hg::engine::audio::dsp::render(
	ref<const FinalizedGraph> graph_,
	ref<VoiceState> voice_,
	std::span<const f32> in_,
	std::span<f32> out_
) noexcept {
	const auto flush = ScopedFlushDenormals {};

	const auto& format = graph_.format();
	const auto timeLength = std::size_t { format.channels } * format.blockSize;
	const auto spectralLength = timeLength / stftHop(format) * stftBins(format) * 2uz;
	::hg::assertrt(voice_.builtFor(graph_));
	::hg::assertrt(out_.size() == timeLength);
	::hg::assertrt(in_.empty() || in_.size() == timeLength);

	const auto nodes = graph_.compiled().nodes();
	const auto slots = graph_.slots();
	const auto buffer = [&voice_](const u16 index_) {
		return voice_._buffers.data() + index_ * voice_._stride;
	};

	const auto commands = graph_.compiled().commands();
	for (const auto& command : commands) {
		const auto& node = nodes[command.node];
		const auto& info = nodeInfo(node.kind);
		const auto length = info.in == Domain::eSpectral ? spectralLength : timeLength;

		if (command.op == Command::Op::eClear) {
			std::fill_n(buffer(command.out), length, 0.F);

		} else if (command.op == Command::Op::eMixAdd) {
			const auto source = buffer(command.in);
			const auto target = buffer(command.out);
			for (auto i = 0uz; i < length; ++i) {
				target[i] += source[i];
			}

		} else {
			if (node.kind == NodeKind::eInput) {
				std::ranges::copy(in_, buffer(command.in));
			}

			const auto& slot = slots[command.node];
			info.process(
				{
					.format = format,
					.transforms = graph_.transforms(),
					.window = graph_.window(),
					.constants = voice_._constants.subspan(slot.constants, info.constantBytes(format)),
					.generation = voice_._generations[command.node],
					.state = voice_._state.subspan(slot.state, slot.stateBytes),
					.in = buffer(command.in),
					.out = buffer(command.out)
				}
			);
		}
	}

	// The last command is `eOutput`
	std::copy_n(buffer(commands.back().out), timeLength, out_.data());
}

ScopedFlushDenormals::ScopedFlushDenormals() noexcept :
	_previous(readFloatMode()) {
	writeFloatMode(_previous | flushMask);
}

ScopedFlushDenormals::~ScopedFlushDenormals() noexcept {
	writeFloatMode(_previous);
}

ptr<const CompiledGraph::Node> hg::engine::audio::dsp::findNode(ref<const CompiledGraph> compiled_, const NodeId node_) noexcept {
	// Inserted conversions carry `noNode`
	if (node_ == noNode) {
		return nullptr;
	}

	const auto nodes = compiled_.nodes();
	const auto found = std::ranges::find(nodes, node_, &CompiledGraph::Node::source);
	return found == nodes.end() ? nullptr : &*found;
}

/**/

namespace hg::engine::audio::dsp {
	namespace {
		[[nodiscard]] u64 readFloatMode() noexcept {
			#if defined(_M_ARM64)
			return static_cast<u64>(_ReadStatusReg(ARM64_FPCR));
			#elif defined(__aarch64__)
			u64 mode;
			asm volatile("mrs %0, fpcr" : "=r"(mode));
			return mode;
			#else
			return _mm_getcsr();
			#endif
		}

		void writeFloatMode(const u64 mode_) noexcept {
			#if defined(_M_ARM64)
			_WriteStatusReg(ARM64_FPCR, static_cast<__int64>(mode_));
			#elif defined(__aarch64__)
			asm volatile("msr fpcr, %0" : : "r"(mode_));
			#else
			_mm_setcsr(static_cast<unsigned>(mode_));
			#endif
		}
	}
}
