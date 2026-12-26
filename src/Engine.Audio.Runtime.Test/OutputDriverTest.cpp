#include <gtest/gtest.h>

/**/

#include "FakeDevice.hpp"
#include "Signal.hpp"

/**/

import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Logging;
import Engine.Memory;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif

import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using Call = FakeDevice::Call;

		constexpr auto format = BlockFormat { .sampleRate = 48000u, .blockSize = 256u, .channels = 2u };

		constexpr auto interval = std::chrono::nanoseconds { OutputDriver::reopenInterval };

		constexpr auto frequency = 440.;

		struct LoggerScope {
			LoggerScope() {
				Logger::setup();
			}

			~LoggerScope() {
				Logger::destroy();
			}
		};

		struct SineGraph {
			sptr<const CompiledGraph> compiled;
			NodeId sine;
		};

		/** Sine into the output, through a spectral EQ on request */
		[[nodiscard]] SineGraph sineGraph(ref<memory::PagePool> pool_, const bool equalized_ = false);

		struct Rig {
		public:
			explicit Rig(ref<const AudioConfig> config_ = defaultAudioConfig, const bool hasDevice_ = true) :
				playback(pool, queues, config_, config_.format(format.sampleRate, format.channels), defaultPlaybackLimits),
				mixer(queues, config_.format(format.sampleRate, format.channels), defaultPlaybackLimits),
				driver(mixer, playback, hasDevice_ ? &device : nullptr, fallback) {
				driver.enterThread();
			}

		public:
			LoggerScope logger;
			memory::PagePool pool { memory::Tag::eAudio };
			SineGraph graph = sineGraph(pool);

			CommandQueues queues { defaultPlaybackLimits };
			Playback playback;
			Mixer mixer;

			FakeDevice device;
			PacedNullDevice fallback { { .sampleRate = 48000u, .channels = 2u } };
			engine::audio::OutputDriver driver;

			/** Made up, drives the reopen interval */
			AudioClock::time_point now {};

		public:
			InstanceId play() {
				const auto id = playback.play(graph.compiled);
				playback.publish();
				return id;
			}

			void produce() {
				playback.rebuildForDevice();
				playback.publish();
			}

			void step(const u32 count_ = 1u) {
				for (auto i = 0u; i < count_; ++i) {
					driver.step(now);
				}
			}

			/** Steps until the preferred device renders */
			void reachPreferred() {
				for (auto i = 0u; i < 100u && (i == 0u || driver.state().fallback); ++i) {
					produce();
					step();
				}
				EXPECT_FALSE(driver.state().fallback);
			}

			[[nodiscard]] f64 position(const InstanceId id_) const {
				return mixer.position(id_).value_or(-1.);
			}
		};

		/** Lines the tests write themselves */
		constexpr auto ownLine = std::string_view { "test: " };
		// Turns a line which never reaches the file into a failure instead of a hang
		constexpr auto logTimeout = std::chrono::seconds { 30 };

		/** Puts the log file into a fresh directory; constructed before the `Rig`, whose logger opens the file */
		class LogCapture {
		public:
			LogCapture() :
				_previous(std::filesystem::current_path()),
				_directory(std::filesystem::temp_directory_path() /
					std::format("hg-audio-log-{}", AudioClock::now().time_since_epoch().count())) {
				std::filesystem::create_directories(_directory);
				std::filesystem::current_path(_directory);
			}

			LogCapture(ref<const LogCapture>) = delete;

			~LogCapture() {
				auto ignored = std::error_code {};
				std::filesystem::current_path(_previous, ignored);
				std::filesystem::remove_all(_directory, ignored);
			}

		private:
			std::filesystem::path _previous;
			std::filesystem::path _directory;
			u32 _marks = 0u;

		public:
			/** Keeps the logger's duplicate filter from hiding a repeated line */
			void mark() {
				Logger::info("{}mark {}", ownLine, _marks++);
			}

			/** Every line so far but the own ones */
			[[nodiscard]] Vector<std::string> lines() {
				const auto end = std::format("{}end {}", ownLine, _marks++);
				// An error flushes the file
				Logger::error("{}", end);
				const auto deadline = AudioClock::now() + logTimeout;

				for (;;) {
					auto found = Vector<std::string> {};
					for (const auto& entry : std::filesystem::directory_iterator { _directory / "logs" }) {
						auto file = std::ifstream { entry.path() };
						for (auto line = std::string {}; std::getline(file, line);) {
							if (line.contains(end)) {
								return found;
							}

							if (not line.contains(ownLine)) {
								found.push_back(line);
							}
						}
					}
					if (AudioClock::now() > deadline) {
						ADD_FAILURE() << "the log file never got: " << end;
						return found;
					}

					std::this_thread::yield();
				}
			}

			[[nodiscard]] auto count(const std::string_view part_) {
				return std::ranges::count_if(lines(), [part_](ref<const std::string> line_) { return line_.contains(part_); });
			}
		};

		constexpr auto failureLine = std::string_view { "No audio output on the preferred device" };
		constexpr auto startingLine = std::string_view { "Starting audio output" };

		/** The first attempt has just failed; its step was given a time two intervals old */
		void expectWholeInterval(ref<Rig> rig_) {
			const auto expectOpens = [&](const u32 opens_) {
				rig_.step(3u);
				EXPECT_EQ(rig_.device.count(Call::eOpen), opens_);
			};

			rig_.now += 2 * interval;
			expectOpens(1u);
			rig_.now += interval - std::chrono::nanoseconds { 1 };
			expectOpens(1u);
			rig_.now += std::chrono::nanoseconds { 1 };
			expectOpens(2u);
		}

		void expectState(ref<const Rig> rig_, const bool fallback_, const u32 sampleRate_, const u32 channels_) {
			const auto state = rig_.driver.state();
			EXPECT_EQ(state.fallback, fallback_);
			EXPECT_EQ(state.sampleRate, sampleRate_);
			EXPECT_EQ(state.channels, channels_);
		}

		void expectSine(ref<const FakeDevice> device_) {
			for (auto channel = 0u; channel < 2u; ++channel) {
				auto signal = Vector<f32> {};
				for (auto i = std::size_t { channel }; i < device_.output.size(); i += device_.format.channels) {
					signal.push_back(device_.output[i]);
				}
				EXPECT_NEAR(zeroCrossingFrequency(signal, device_.format.sampleRate), frequency, .5)
					<< device_.format.sampleRate << " Hz, " << device_.format.channels << " channels, channel " << channel;
			}
		}
	}

	TEST(OutputDriver, SineAtEveryDeviceRate) {
		for (const auto rate : { 44100u, 48000u, 96000u }) {
			for (const auto channels : { 2u, 6u }) {
				auto rig = Rig {};
				rig.device.format = { .sampleRate = rate, .channels = channels };
				expectState(rig, true, 48000u, 2u);
				rig.play();
				rig.reachPreferred();
				expectState(rig, false, rate, channels);

				rig.device.output.clear();
				rig.step(100u);
				expectSine(rig.device);

				rig.device.lost = true;
				rig.step();
				expectState(rig, true, rate, 2u);

				rig.now += interval;
				rig.step();
				expectState(rig, false, rate, channels);

				rig.device.output.clear();
				rig.step(100u);
				expectSine(rig.device);
			}
		}
	}

	TEST(OutputDriver, RunsWithoutADevice) {
		// The interval of a failed attempt is measured from the step after it, wherever the clock starts
		for (const auto start : { std::chrono::hours { 0 }, std::chrono::hours { 1 } }) {
			auto rig = Rig {};
			rig.now = AudioClock::time_point { start };
			rig.device.openError = DeviceError::eNoDevice;
			const auto id = rig.play();

			for (auto i = 0u; i < 40u; ++i) {
				rig.step(2u);
				EXPECT_EQ(rig.device.count(Call::eOpen), 1u + i / 4u) << i;
				expectState(rig, true, 48000u, 2u);
				rig.now += interval / 4;
			}
			EXPECT_GT(rig.position(id), 0.);
		}
	}

	TEST(OutputDriver, WithoutAPreferredDevice) {
		auto rig = Rig { defaultAudioConfig, false };
		const auto id = rig.play();
		rig.step(2u);
		expectState(rig, true, 48000u, 2u);

		EXPECT_TRUE(rig.playback.requestRate(44100u));
		rig.produce();
		rig.step(2u);
		expectState(rig, true, 44100u, 2u);
		EXPECT_EQ(rig.mixer.format().sampleRate, 44100u);
		EXPECT_GT(rig.position(id), 0.);

		rig.driver.leaveThread();
		EXPECT_TRUE(rig.device.calls.empty());
	}

	TEST(OutputDriver, LossAfterAPoppedFormat) {
		for (const auto rate : { 48000u, 44100u }) {
			auto rig = Rig {};
			const auto id = rig.play();
			rig.step(4u);

			EXPECT_TRUE(rig.playback.requestRate(44100u));
			if (rate == 48000u) {
				rig.playback.rebuildForDevice();
				EXPECT_TRUE(rig.playback.requestRate(rate));
			}
			rig.produce();
			rig.device.releaseError = DeviceError::eFailed;
			rig.step();
			expectState(rig, true, rate, 2u);
			EXPECT_EQ(rig.mixer.format().sampleRate, rate);
			EXPECT_FALSE(rig.mixer.pendingFormat().has_value());
			EXPECT_EQ(rig.device.count(Call::eClose), 1);
			EXPECT_EQ(rig.device.count(Call::eOpen), 1);

			// Taken after the lossy step, whose fill still went to the preferred device
			const auto before = rig.position(id);
			rig.step(3u);
			EXPECT_GT(rig.position(id), before);
			rig.now += interval;
			rig.reachPreferred();
			expectState(rig, false, 48000u, 2u);
		}
	}

	TEST(OutputDriver, WakeReachesBothDevices) {
		auto rig = Rig {};
		rig.device.openError = DeviceError::eNoDevice;
		rig.step();

		rig.driver.wake();
		EXPECT_EQ(rig.device.wakes, 1u);
		EXPECT_EQ(rig.fallback.wait(), DeviceWake::eWoken);
	}

	TEST(OutputDriver, LossKeepsThePosition) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.step(4u);
		const auto played = rig.position(id);
		EXPECT_GT(played, 0.);

		rig.device.lost = true;
		rig.step();
		EXPECT_TRUE(rig.driver.state().fallback);
		rig.step(3u);
		const auto silent = rig.position(id);
		EXPECT_GT(silent, played);

		rig.now += interval;
		rig.step(3u);
		EXPECT_FALSE(rig.driver.state().fallback);
		EXPECT_GT(rig.position(id), silent);
	}

	TEST(OutputDriver, FailedReleaseCountsAsLoss) {
		auto rig = Rig {};
		rig.step(2u);
		rig.device.releaseError = DeviceError::eFailed;
		rig.step();
		EXPECT_TRUE(rig.driver.state().fallback);
		EXPECT_EQ(rig.device.count(Call::eClose), 1);
		EXPECT_EQ(rig.device.count(Call::eOpen), 1);
	}

	TEST(OutputDriver, FailingStartWaitsForTheInterval) {
		auto rig = Rig {};
		rig.device.startError = DeviceError::eFailed;
		rig.device.onStart = [&] { EXPECT_TRUE(rig.driver.state().fallback); };
		const auto stepOnFallback = [&] {
			for (auto i = 0u; i < 3u; ++i) {
				rig.step();
				EXPECT_TRUE(rig.driver.state().fallback);
			}
		};

		stepOnFallback();
		rig.now += interval / 2;
		stepOnFallback();
		EXPECT_EQ(rig.device.count(Call::eOpen), 1);

		rig.now += interval / 2;
		stepOnFallback();
		EXPECT_EQ(rig.device.count(Call::eOpen), 2);
	}

	TEST(OutputDriver, StartFailingAfterALongWaitWaitsForTheInterval) {
		auto rig = Rig {};
		rig.device.format.sampleRate = 44100u;
		rig.device.startError = DeviceError::eFailed;
		rig.step(2u);
		rig.now += 2 * interval;
		for (auto i = 0u; i < 4u; ++i) {
			rig.produce();
			rig.step();
		}
		EXPECT_EQ(rig.device.count(Call::eStart), 1);
		EXPECT_EQ(rig.device.count(Call::eOpen), 1);
	}

	TEST(OutputDriver, StalledDeviceWaitsForTheInterval) {
		auto rig = Rig {};
		rig.device.lost = true;
		rig.step();
		EXPECT_EQ(rig.device.count(Call::eStart), 1);
		expectWholeInterval(rig);
		EXPECT_FALSE(rig.driver.state().fallback);
	}

	TEST(OutputDriver, SlowFailingOpenWaitsForTheInterval) {
		auto rig = Rig {};
		rig.device.openError = DeviceError::eNoDevice;
		rig.step();
		expectWholeInterval(rig);
	}

	TEST(OutputDriver, FailureReasonIsLoggedOnce) {
		auto capture = LogCapture {};
		auto rig = Rig {};
		const auto retry = [&] {
			for (auto i = 0u; i < 4u; ++i) {
				capture.mark();
				rig.now += interval;
				rig.step(2u);
			}
		};

		rig.device.openError = DeviceError::eNoDevice;
		retry();
		EXPECT_EQ(capture.count(failureLine), 1);
		EXPECT_EQ(capture.count("there is no device"), 1);

		rig.device.openError = DeviceError::eUnsupportedFormat;
		retry();
		EXPECT_EQ(capture.count(failureLine), 2);
		EXPECT_EQ(capture.count("its format is not supported"), 1);

		// An unusable format is the same reason as a refused one
		rig.device.openError.reset();
		rig.device.format.channels = 0u;
		retry();
		EXPECT_EQ(capture.count(failureLine), 2);
		EXPECT_EQ(rig.device.count(Call::eOpen), 12);
	}

	TEST(OutputDriver, RetryOfAFailingStartAddsNoLine) {
		// A failing `start`, then a device which starts and never signals
		for (const auto stalled : { false, true }) {
			auto capture = LogCapture {};
			auto rig = Rig {};
			if (stalled) {
				rig.device.onWait = [&] { rig.device.lost = true; };

			} else {
				rig.device.startError = DeviceError::eFailed;
			}
			rig.step(2u);
			const auto first = capture.lines().size();
			EXPECT_EQ(capture.count(failureLine), 1) << stalled;
			EXPECT_EQ(capture.count(stalled ? "it was lost before it played" : "it could not be started"), 1) << stalled;
			EXPECT_EQ(capture.count(startingLine), 1) << stalled;

			for (auto i = 0u; i < 4u; ++i) {
				capture.mark();
				rig.now += interval;
				// A loss comes one step after its open, the interval starts one step after that
				rig.step(3u);
			}
			EXPECT_EQ(rig.device.count(Call::eStart), 5) << stalled;
			EXPECT_EQ(capture.lines().size(), first) << stalled;
		}
	}

	TEST(OutputDriver, SameFaultAfterPlayingIsLoggedAgain) {
		auto capture = LogCapture {};
		auto rig = Rig {};
		rig.device.startError = DeviceError::eFailed;
		rig.step(2u);

		rig.device.startError.reset();
		rig.now += interval;
		rig.step(2u);
		EXPECT_FALSE(rig.driver.state().fallback);
		EXPECT_EQ(capture.count(failureLine), 1);

		rig.device.lost = true;
		rig.step();
		rig.device.startError = DeviceError::eFailed;
		capture.mark();
		rig.now += interval;
		rig.step(2u);
		EXPECT_EQ(capture.count(failureLine), 2);
		EXPECT_EQ(capture.count("it could not be started"), 2);
		EXPECT_EQ(capture.count(startingLine), 2);
	}

	TEST(OutputDriver, ReturningDeviceIsAnnounced) {
		auto capture = LogCapture {};
		auto rig = Rig {};
		rig.step(2u);
		EXPECT_EQ(capture.count(startingLine), 1);

		rig.device.lost = true;
		rig.device.openError = DeviceError::eNoDevice;
		rig.step();
		for (auto i = 0u; i < 2u; ++i) {
			rig.now += interval;
			rig.step(2u);
		}
		EXPECT_EQ(capture.count(failureLine), 1);

		rig.device.openError.reset();
		capture.mark();
		rig.now += interval;
		rig.step(2u);
		EXPECT_FALSE(rig.driver.state().fallback);
		EXPECT_EQ(capture.count(startingLine), 2);
	}

	TEST(OutputDriver, FailureAfterANewFormatIsLogged) {
		auto capture = LogCapture {};
		auto rig = Rig {};
		rig.device.startError = DeviceError::eFailed;
		rig.step(2u);

		rig.device.format.channels = 6u;
		for (auto i = 0u; i < 2u; ++i) {
			capture.mark();
			rig.now += interval;
			rig.step(2u);
			EXPECT_EQ(capture.count(startingLine), 2) << i;
			EXPECT_EQ(capture.count("it could not be started"), 2) << i;
		}
		EXPECT_EQ(rig.device.count(Call::eStart), 3);
	}

	TEST(OutputDriver, NewDefaultDeviceIsAnnounced) {
		auto capture = LogCapture {};
		auto rig = Rig {};
		rig.device.startError = DeviceError::eFailed;
		rig.step(2u);
		EXPECT_EQ(capture.count("it could not be started"), 1);

		rig.device.startError.reset();
		rig.device.defaultChanged = true;
		capture.mark();
		rig.step();
		EXPECT_FALSE(rig.driver.state().fallback);
		EXPECT_EQ(capture.count(startingLine), 2);
	}

	TEST(OutputDriver, ShortLivedDeviceIsNotReopenedInALoop) {
		auto rig = Rig {};
		rig.device.failingAcquire = 2u;

		for (auto i = 0u; i < 50u; ++i) {
			rig.step();
			EXPECT_LE(rig.device.count(Call::eOpen), 1u + i / 10u) << i;
			rig.now += interval / 10;
		}
		EXPECT_GE(rig.device.count(Call::eOpen), 4);
	}

	TEST(OutputDriver, LatencyCountsFromAfterTheWait) {
		using namespace std::chrono_literals;

		auto rig = Rig {};
		// One block per request, no rest of an older one in front of it
		rig.device.frames = format.blockSize;
		rig.device.latency = 5ms;
		const auto id = rig.play();
		rig.step(2u);
		rig.playback.publish();
		const auto samples = rig.playback.stats().latencySamples;

		rig.device.onWait = [&] {
			rig.playback.setParameter(id, rig.graph.sine, 0u, 440.F);
			rig.playback.publish();
		};
		rig.step();
		rig.device.onWait = {};
		rig.playback.publish();

		EXPECT_EQ(rig.playback.stats().latencySamples, samples + 1u);
		EXPECT_GE(rig.playback.stats().sealToOutput, 5ms);
	}

	TEST(OutputDriver, DefaultChangeReopens) {
		auto rig = Rig {};
		rig.step(2u);
		rig.device.defaultChanged = true;
		rig.step();
		EXPECT_EQ(rig.device.count(Call::eClose), 1);
		EXPECT_EQ(rig.device.count(Call::eOpen), 2);
		EXPECT_EQ(rig.device.count(Call::eStart), 2);
		EXPECT_FALSE(rig.driver.state().fallback);
	}

	TEST(OutputDriver, DefaultChangeReopensOnTheNullDevice) {
		auto rig = Rig {};
		rig.device.openError = DeviceError::eNoDevice;
		rig.step(2u);
		rig.device.openError.reset();
		rig.device.defaultChanged = true;
		rig.step();
		EXPECT_EQ(rig.device.count(Call::eOpen), 2);
		EXPECT_FALSE(rig.driver.state().fallback);
	}

	TEST(OutputDriver, LossWithDefaultChangeOpensOnce) {
		auto rig = Rig {};
		rig.step(2u);
		rig.now += 2 * interval;
		rig.device.lost = true;
		rig.device.defaultChanged = true;
		rig.step();
		EXPECT_EQ(rig.device.count(Call::eOpen), 2);
		EXPECT_FALSE(rig.driver.state().fallback);
	}

	TEST(OutputDriver, UnusableFormatWaitsForTheInterval) {
		auto rig = Rig {};
		rig.device.format = { .sampleRate = 48000u, .channels = 0u };
		rig.step(2u);
		rig.device.format = { .sampleRate = 0u, .channels = 2u };
		rig.now += interval;
		rig.step(2u);
		EXPECT_EQ(rig.device.count(Call::eOpen), 2);
		EXPECT_EQ(rig.device.count(Call::eClose), 2);
		EXPECT_EQ(rig.device.count(Call::eStart), 0);
		expectState(rig, true, 48000u, 2u);
	}

	TEST(OutputDriver, SetStftSizeReachesTheVoices) {
		auto rig = Rig { AudioConfig { .stftSize = 4096u } };
		rig.device.format = { .sampleRate = 96000u, .channels = 2u };
		rig.graph = sineGraph(rig.pool, true);
		rig.play();
		rig.reachPreferred();
		EXPECT_EQ(rig.mixer.format().stftSize, 8192u);

		rig.step(40u);
		const auto first = std::ranges::find_if(rig.device.output, [](const auto value_) { return std::abs(value_) > 1e-3F; });
		const auto onset = std::distance(rig.device.output.begin(), first) / 2;
		// The node delays the sine by the STFT size less one block; only 4096 at 48 kHz gives 8192 here
		EXPECT_NEAR(static_cast<double>(onset), 8192. - 512., 16.);
	}

	TEST(OutputDriver, LeavingClosesFirst) {
		auto rig = Rig {};
		rig.step();
		rig.driver.leaveThread();
		const auto expected = Vector<Call> { Call::eEnterThread, Call::eOpen, Call::eStart, Call::eClose, Call::eLeaveThread };
		EXPECT_EQ(rig.device.calls, expected);
	}

	TEST(OutputDriver, LeavingWithoutAStep) {
		auto rig = Rig {};
		rig.driver.leaveThread();
		const auto expected = Vector<Call> { Call::eEnterThread, Call::eClose, Call::eLeaveThread };
		EXPECT_EQ(rig.device.calls, expected);
	}

	TEST(OutputDriver, OldWishIsReplaced) {
		auto rig = Rig {};
		rig.play();
		rig.step(2u);

		rig.device.format.sampleRate = 44100u;
		rig.device.defaultChanged = true;
		rig.step();
		EXPECT_TRUE(rig.driver.state().fallback);
		rig.device.format.sampleRate = 48000u;
		rig.device.defaultChanged = true;
		rig.step();
		expectState(rig, false, 48000u, 2u);
		const auto closes = rig.device.count(Call::eClose);

		for (auto i = 0u; i < 5u; ++i) {
			rig.produce();
			rig.step();
		}
		EXPECT_EQ(rig.device.count(Call::eClose), closes);
		EXPECT_EQ(rig.mixer.format().sampleRate, 48000u);
		expectState(rig, false, 48000u, 2u);
	}

	TEST(OutputDriver, OldFormatInTheQueueIsLeftAgain) {
		auto rig = Rig {};
		rig.play();
		rig.step(2u);
		EXPECT_TRUE(rig.playback.requestRate(44100u));
		rig.produce();

		rig.step();
		EXPECT_EQ(rig.mixer.format().sampleRate, 44100u);
		EXPECT_TRUE(rig.driver.state().fallback);
		// What the device got before it was left, the fill that popped the format included
		expectSine(rig.device);
		rig.device.output.clear();
		rig.reachPreferred();
		expectState(rig, false, 48000u, 2u);
		EXPECT_EQ(rig.mixer.format().sampleRate, 48000u);

		rig.step(100u);
		expectSine(rig.device);
	}

	TEST(OutputDriver, FormatOfThePlayingRateKeepsTheDevice) {
		auto rig = Rig {};
		const auto id = rig.play();
		rig.step(4u);

		EXPECT_TRUE(rig.playback.requestRate(44100u));
		rig.playback.rebuildForDevice();
		EXPECT_TRUE(rig.playback.requestRate(48000u));
		rig.produce();
		const auto before = rig.position(id);
		for (auto i = 0u; i < 4u; ++i) {
			rig.step();
			expectState(rig, false, 48000u, 2u);
		}

		EXPECT_GT(rig.position(id), before);
		EXPECT_EQ(rig.device.count(Call::eClose), 0);
		EXPECT_EQ(rig.device.count(Call::eStart), 1);
	}

	TEST(OutputDriver, WithoutPublishStaysOnTheNullDevice) {
		auto rig = Rig {};
		rig.device.format.sampleRate = 44100u;
		for (auto i = 0u; i < 8u; ++i) {
			rig.step();
			expectState(rig, true, 48000u, 2u);
			rig.now += interval;
		}
		EXPECT_EQ(rig.device.count(Call::eOpen), 1);
		EXPECT_EQ(rig.device.count(Call::eStart), 0);
	}

	TEST(OutputDriver, StepNeitherAllocatesNorFrees) {
		#if not defined(HG_ALLOC_GATE)
		GTEST_SKIP() << "allocation count needs HELIOGRIM_ALLOC_GATE";
		#else
		auto rig = Rig {};
		rig.play();
		rig.step(4u);
		rig.device.output.reserve(rig.device.output.size() + 101uz * rig.device.frames * rig.device.format.channels);

		const auto before = memory::gate::thisThread();
		rig.step(100u);
		const auto after = memory::gate::thisThread();

		EXPECT_FALSE(rig.driver.state().fallback);
		EXPECT_EQ(after.totalAllocs, before.totalAllocs);
		EXPECT_EQ(after.totalFrees, before.totalFrees);
		#endif
	}

	namespace {
		SineGraph sineGraph(ref<memory::PagePool> pool_, const bool equalized_) {
			auto graph = Graph {};
			const auto sine = graph.add(NodeKind::eSine);
			auto last = sine;
			if (equalized_) {
				last = graph.add(NodeKind::eSpectralEq);
				graph.connect(sine, last);
			}
			graph.connect(last, graph.add(NodeKind::eOutput));
			return { .compiled = make_sptr<const CompiledGraph>(std::move(compile(pool_, graph).value())), .sine = sine };
		}
	}
}
