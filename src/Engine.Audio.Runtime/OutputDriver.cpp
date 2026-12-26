module;

module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::audio;
using namespace hg;

namespace {
	[[nodiscard]] u64 pack(const OutputState state_) noexcept;

	void report(const OutputState state_);
}

OutputDriver::OutputDriver(ref<Mixer> mixer_, ref<Playback> playback_, const ptr<OutputDevice> preferred_, ref<PacedNullDevice> fallback_) :
	_mixer(mixer_),
	_playback(playback_),
	_preferred(preferred_),
	_fallback(fallback_),
	_adapter(mixer_),
	_published(pack({ .fallback = true, .sampleRate = mixer_.format().sampleRate, .channels = fallbackChannels })) {}

void OutputDriver::enterThread() {
	if (_preferred != nullptr) {
		_preferred->enterThread();
	}
	_fallback.enterThread();
}

void OutputDriver::leaveThread() noexcept {
	if (_preferred != nullptr) {
		_preferred->close();
	}
	_fallback.close();

	if (_preferred != nullptr) {
		_preferred->leaveThread();
	}
	_fallback.leaveThread();
}

void OutputDriver::step(const AudioClock::time_point now_) {
	if (not _openedAt) {
		_openedAt = now_;
	}

	if (not std::exchange(_stepped, true)) {
		renderOnFallback();
		if (_preferred != nullptr) {
			open(now_);
		}
	}

	render();
	applyFormat(now_);

	if (_preferred == nullptr) {
		return;
	}

	if (_preferred->takeDefaultChanged()) {
		closePreferred();
		// A new device, whose failure is not the old one's
		_failure.reset();
		open(now_);

	} else if (_preferredState == Preferred::eClosed && _openedAt && now_ - *_openedAt >= reopenInterval) {
		open(now_);
	}
}

void OutputDriver::wake() noexcept {
	if (_preferred != nullptr) {
		_preferred->wake();
	}
	_fallback.wake();
}

OutputState OutputDriver::state() const noexcept {
	const auto packed = _published.load(std::memory_order::relaxed);
	return {
		.fallback = (packed >> 63u) != 0u,
		.sampleRate = static_cast<u32>(packed),
		.channels = static_cast<u32>(packed >> 32u) & 0x7FFF'FFFFu
	};
}

void OutputDriver::render() {
	const auto playing = _preferredState == Preferred::ePlaying;
	auto& device = playing ? *_preferred : static_cast<ref<OutputDevice>>(_fallback);
	const auto channels = playing ? _format.channels : fallbackChannels;

	// The null device has no errors and is never lost
	if (device.wait() == DeviceWake::eLost) {
		lose(Failure::eLost);
		return;
	}

	const auto buffer = device.acquire();
	if (not buffer) {
		lose(Failure::eLost);
		return;
	}

	_adapter.fill(*buffer, AudioClock::now() + device.queued());

	const auto frames = static_cast<u32>(buffer->size() / channels);
	if (not device.release(frames)) {
		lose(Failure::eLost);
		return;
	}

	if (playing && frames > 0u) {
		_played = true;
		_failure.reset();
	}
}

void OutputDriver::applyFormat(const AudioClock::time_point now_) {
	if (not _mixer.pendingFormat()) {
		return;
	}

	_mixer.applyPending();
	const auto rate = _mixer.format().sampleRate;

	if (_preferredState == Preferred::ePlaying && rate == _format.sampleRate) {
		_adapter.reset(_mixer.format(), _format.channels);

	} else if (_preferredState == Preferred::ePlaying) {
		closePreferred();
		open(now_);

	} else if (_preferredState == Preferred::eWaiting && rate == _format.sampleRate) {
		renderOnPreferred();

	} else {
		renderOnFallback();
	}
}

void OutputDriver::open(const AudioClock::time_point now_) {
	// A change reported up to here is served by this open
	static_cast<void>(_preferred->takeDefaultChanged());
	_openedAt = now_;
	_played = false;

	const auto format = _preferred->open(nullptr);
	if (not format) {
		const auto error = format.error();
		fail(
			error == DeviceError::eNoDevice ? Failure::eNoDevice :
			error == DeviceError::eUnsupportedFormat ? Failure::eUnsupportedFormat :
			Failure::eOpenFailed
		);
		return;
	}

	// Every time, so that an older wish cannot come true later
	if (format->channels == 0u || not _playback.requestRate(format->sampleRate)) {
		_preferred->close();
		fail(Failure::eUnsupportedFormat);
		return;
	}

	_format = *format;
	_preferredState = Preferred::eWaiting;
	if (_format.sampleRate == _mixer.format().sampleRate) {
		renderOnPreferred();
	}
}

void OutputDriver::fail(const Failure failure_) {
	_openedAt.reset();
	if (std::exchange(_failure, failure_) == failure_) {
		return;
	}

	// In the order of `Failure`
	constexpr auto reasons = std::to_array<std::string_view>({
		"there is no device",
		"its format is not supported",
		"it could not be opened",
		"it could not be started",
		"it was lost before it played"
	});
	const auto reason = reasons[std::to_underlying(failure_)];

	Logger::warn("No audio output on the preferred device: {}", reason);
}

void OutputDriver::lose(const Failure failure_) {
	::hg::assertrt(_preferredState == Preferred::ePlaying);

	if (_played) {
		closePreferred();
		return;
	}

	closePreferred(_failure == failure_);
	fail(failure_);
}

void OutputDriver::closePreferred(const bool quiet_) {
	const auto playing = _preferredState == Preferred::ePlaying;
	_preferred->close();
	_preferredState = Preferred::eClosed;
	if (playing) {
		renderOnFallback(quiet_);
	}
}

void OutputDriver::renderOnPreferred() {
	_fallback.close();
	_preferredState = Preferred::ePlaying;
	_adapter.reset(_mixer.format(), _format.channels);
	// Reported before `start`, as nothing may log once the stream runs; published after it, so `state` never names a
	// device that did not start
	const auto state = OutputState { .fallback = false, .sampleRate = _format.sampleRate, .channels = _format.channels };
	// Only a failed attempt past this point has already logged the line
	if ((_failure != Failure::eStartFailed && _failure != Failure::eLost) || pack(state) != _announced) {
		_announced = pack(state);
		// Its failure reason has to follow this line, even if it is the last one again
		_failure.reset();
		report(state);
	}
	if (not _preferred->start()) {
		lose(Failure::eStartFailed);
		return;
	}

	_published.store(pack(state), std::memory_order::relaxed);
}

void OutputDriver::renderOnFallback(const bool quiet_) {
	const auto rate = _mixer.format().sampleRate;
	_fallback.close();
	_fallback.setRate(rate);
	static_cast<void>(_fallback.open(nullptr));
	static_cast<void>(_fallback.start());
	_adapter.reset(_mixer.format(), fallbackChannels);
	publish({ .fallback = true, .sampleRate = rate, .channels = fallbackChannels }, quiet_);
}

void OutputDriver::publish(const OutputState state_, const bool quiet_) {
	const auto packed = pack(state_);
	if (_published.exchange(packed, std::memory_order::relaxed) != packed && not quiet_) {
		report(state_);
	}
}

/**/

namespace {
	u64 pack(const OutputState state_) noexcept {
		return (u64 { state_.fallback } << 63u) | (u64 { state_.channels } << 32u) | u64 { state_.sampleRate };
	}

	void report(const OutputState state_) {
		const auto* const line = state_.fallback ? "Audio output on the null device" : "Starting audio output on the preferred device";
		Logger::info("{}, {} Hz, {} channels", line, state_.sampleRate, state_.channels);
	}
}
