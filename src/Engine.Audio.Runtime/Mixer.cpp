module;

module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Audio.Dsp;
import Engine.Common;
import std;

using namespace hg::engine::audio;
using namespace hg;

Mixer::Mixer(ref<CommandQueues> queues_, ref<const dsp::BlockFormat> format_, ref<const PlaybackLimits> limits_) :
	_queues(queues_),
	_batches(),
	_timings(),
	_format(format_),
	_pending(),
	_slots(2uz * limits_.voices),
	_scratch() {
	// Room for every block size, so that `applyPending` does not allocate
	_scratch.reserve(static_cast<std::size_t>(format_.channels) * dsp::maxBlockSize);
	_scratch.resize(static_cast<std::size_t>(format_.channels) * format_.blockSize);
	_batches.reserve(limits_.batches);
}

void Mixer::render(ref<const BlockRequest> request_, std::span<f32> planar_) noexcept {
	const auto begin = AudioClock::now();
	::hg::assertrt(request_.format == _format);
	::hg::assertrt(planar_.size() == _scratch.size());

	// Popping into an empty pointer, so that nothing is deleted here
	for (auto batch = uptr<CommandBatch> {}; not _pending && _queues.commands.try_pop(batch);) {
		if (batch->format) {
			_pending = std::move(batch);

		} else {
			apply(*batch);
			_batches.push_back(std::move(batch));
		}
	}

	std::ranges::fill(planar_, 0.F);
	const auto frames = static_cast<std::size_t>(_format.blockSize);
	const auto duration = static_cast<f64>(_format.blockSize) / _format.sampleRate;

	for (auto& slot : _slots) {
		if (not slot.voice) {
			continue;
		}

		auto& voice = *slot.voice;
		dsp::render(*voice.graph, voice.state, {}, _scratch);

		if (slot.stop != nullptr) {
			for (auto i = 0uz; i < _scratch.size(); ++i) {
				_scratch[i] *= 1.F - static_cast<f32>(i % frames + 1uz) / static_cast<f32>(frames);
			}
		}

		for (auto i = 0uz; i < _scratch.size(); ++i) {
			planar_[i] += _scratch[i];
		}
		voice.position += duration;

		if (slot.stop != nullptr) {
			slot.stop->retired = std::move(slot.voice);
			slot.stop = nullptr;
		}
	}

	const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(AudioClock::now() - begin).count();
	_timings.add(static_cast<u32>(std::min<std::chrono::nanoseconds::rep>(elapsed, std::numeric_limits<u32>::max())));

	if (_batches.empty()) {
		return;
	}

	_batches.back()->timings = _timings;
	_timings.count = 0u;

	for (auto& batch : _batches) {
		batch->outputAt = request_.outputAt;
		const auto pushed = _queues.returns.try_push(std::move(batch));
		::hg::assertrt(pushed);
	}
	_batches.clear();
}

void Mixer::applyPending() noexcept {
	if (not _pending) {
		return;
	}

	_format = *_pending->format;
	_scratch.resize(static_cast<std::size_t>(_format.channels) * _format.blockSize);
	apply(*_pending);
	_batches.push_back(std::move(_pending));
}

ref<const dsp::BlockFormat> Mixer::format() const noexcept {
	return _format;
}

Opt<dsp::BlockFormat> Mixer::pendingFormat() const noexcept {
	return _pending ? _pending->format : None;
}

Opt<f64> Mixer::position(const InstanceId id_) const noexcept {
	const auto slot = findSlot(_slots, id_);
	if (slot == nullptr) {
		return None;
	}

	return slot->voice->position;
}

void Mixer::apply(ref<CommandBatch> batch_) noexcept {
	// Stops before plays: the slot bound needs it
	for (auto& stop : batch_.stops) {
		auto& slot = slotOf(stop.id);
		// A new format starts on fresh voices, nothing to ramp down
		if (batch_.format || slot.voice->position == 0.) {
			stop.retired = std::move(slot.voice);

		} else {
			slot.stop = &stop;
		}
	}

	for (auto& replace : batch_.replaces) {
		const auto slot = findSlot(_slots, replace.id);
		if (slot == nullptr) {
			continue;
		}

		replace.voice->position = slot->voice->position;
		std::swap(slot->voice, replace.voice);
	}

	for (auto& voice : batch_.plays) {
		const auto slot = std::ranges::find_if(_slots, [](ref<const Slot> slot_) { return not slot_.voice; });
		::hg::assertrt(slot != _slots.end());
		slot->voice = std::move(voice);
	}

	for (const auto& change : batch_.changes) {
		auto& voice = *slotOf(change.id).voice;
		dsp::setParameter(*voice.graph, voice.state, change.node, change.parameter, change.value);
	}

	for (const auto& curve : batch_.curves) {
		auto& voice = *slotOf(curve.id).voice;
		dsp::apply(*voice.graph, voice.state, curve.update);
	}
}

ref<Mixer::Slot> Mixer::slotOf(const InstanceId id_) noexcept {
	const auto slot = findSlot(_slots, id_);
	::hg::assertrt(slot != nullptr);
	return *slot;
}
