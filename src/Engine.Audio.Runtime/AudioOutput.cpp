module;

module Engine.Audio.Runtime;

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Config;
import Engine.Memory;
import Engine.Scheduler;
import std;

using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

AudioOutput::AudioOutput(ref<const Config> config_, uptr<OutputDevice> preferred_) :
	AudioOutput(AudioConfig::fromConfig(config_), std::move(preferred_)) {}

AudioOutput::~AudioOutput() {
	stop();
}

AudioOutput::AudioOutput(ref<const AudioConfig> config_, uptr<OutputDevice> preferred_) :
	_pool(memory::Tag::eAudio),
	_queues(defaultPlaybackLimits),
	_playback(_pool, _queues, config_, config_.format(initialSampleRate, initialChannels), defaultPlaybackLimits),
	_mixer(_queues, config_.format(initialSampleRate, initialChannels), defaultPlaybackLimits),
	_preferred(std::move(preferred_)),
	_fallback(DeviceFormat { .sampleRate = initialSampleRate, .channels = initialChannels }),
	_driver(_mixer, _playback, _preferred.get(), _fallback),
	_thread("Audio Thread", [this] { _driver.wake(); }, scheduler::thread::priority::eHigh) {}

void AudioOutput::start() {
	_thread.start([this](ref<async::AffineThread> self_) {
		_driver.enterThread();
		for (;;) {
			self_.drain();
			if (self_.stopping()) {
				self_.drain();
				_driver.leaveThread();
				return;
			}

			_driver.step(AudioClock::now());
		}
	});
}

void AudioOutput::stop() {
	_thread.stop();
}

ref<Playback> AudioOutput::playback() noexcept {
	return _playback;
}

void AudioOutput::frame() {
	_playback.rebuildForDevice();
	_playback.publish();
}

OutputState AudioOutput::state() const noexcept {
	return _driver.state();
}

Result<Vector<OutputDeviceInfo>, DeviceError> AudioOutput::devices() {
	::hg::assertd(not _thread.isCurrent());
	if (not _preferred) {
		return Vector<OutputDeviceInfo> {};
	}

	return _preferred->enumerate();
}
