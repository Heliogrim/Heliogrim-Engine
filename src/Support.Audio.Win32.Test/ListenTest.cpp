#include <gtest/gtest.h>

/**/

import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Config;
import Engine.Logging;
import Engine.Memory;
import Support.Audio.Win32;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using namespace std::chrono_literals;

		/** Index into the parameters of `eSine` */
		constexpr auto sineFrequency = 0u, sineGain = 1u;
		constexpr auto gainGain = 0u;

		constexpr auto baseFrequency = 440.F;
		constexpr auto raisedFrequency = 880.F;

		/** dB; no run asks for more than `peakLevel` */
		constexpr auto quietLevel = -48.F;
		constexpr auto peakLevel = -24.F;
		constexpr auto lowerLevel = -49.F;

		constexpr auto frameInterval = 16ms;
		constexpr auto riseTime = 1000ms;
		constexpr auto endingMargin = 100ms;
		/** For the batch of the stop to come back, a lost device may never return it */
		constexpr auto endingLimit = 2s;
		/** `sealToOutput` is what the device reports, so the wait on it is capped */
		constexpr auto drainLimit = 1s;
		constexpr auto deviceLimit = 10s;

		constexpr auto defaultListenSeconds = 5;
		constexpr auto minListenSeconds = 1;
		constexpr auto maxListenSeconds = 60;

		constexpr auto latencyCalls = 200uz;
		constexpr auto latencyLimit = 30s;
		constexpr std::array pauses { 17ms, 3ms, 29ms, 1ms, 40ms, 11ms, 23ms, 7ms, 35ms, 13ms, 38ms, 5ms, 31ms, 19ms, 2ms, 26ms };

		constexpr auto costSettleTime = 500ms;
		/** For the device thread to report a requested rate */
		constexpr auto rateLimit = 5s;
		constexpr auto costMeasureTime = 2000ms;

		/**
		 * An output whose `frame()` runs every `frameInterval` while waiting, which gathers the block times and latencies.
		 * The destructor stops the sound and the output, so a failed assertion ends the run like any other.
		 */
		class Session final {
		private:
			struct LogScope {
				LogScope();

				~LogScope();
			};

		public:
			explicit Session(uptr<OutputDevice> preferred_);

			Session(ref<const Session>) = delete;

			~Session();

		public:
			ref<Session> operator=(ref<const Session>) = delete;

		private:
			LogScope _log;
			/** Outlives the output, which holds the compiled graphs */
			memory::PagePool _pool;
			AudioOutput _output;

			AudioClock::time_point _nextFrame;
			Opt<InstanceId> _playing;
			Opt<OutputState> _printedState;
			bool _finished;
			bool _deviceSeen;
			bool _lost;

			u64 _latencySamples;

		public:
			std::vector<std::chrono::nanoseconds> blockTimes;
			std::vector<std::chrono::nanoseconds> callToOutput;
			std::vector<std::chrono::nanoseconds> sealToOutput;
			/** Batches whose latency `PlaybackStats` had already replaced with a later one */
			u64 missedLatencies;

		public:
			[[nodiscard]] sptr<const CompiledGraph> compileGraph(ref<const Graph> graph_);

			/** The instance the ending stops */
			InstanceId play(ref<const Graph> graph_);

		public:
			/** Runs the frames due until `time_` and returns at `time_` */
			void runUntil(const AudioClock::time_point time_);

			void runFor(const std::chrono::nanoseconds duration_);

			void step();

			/** @return Whether the preferred device runs before `deadline_` */
			[[nodiscard]] bool waitForDevice(const AudioClock::time_point deadline_);

			/** Stops the played instance, lets its ramp leave the device, then stops the output */
			void finish();

		public:
			void clearSamples();

			[[nodiscard]] ref<AudioOutput> output() noexcept;

		public:
			[[nodiscard]] u64 latencySamples() const noexcept;

		public:
			/** Whether the preferred device was ever lost, also if it came back */
			[[nodiscard]] bool lost() const noexcept;

		private:
			void frame();
		};

		struct CostCase {
			std::string_view name;
			u32 voices;
			bool equalized;
		};

		[[nodiscard]] std::chrono::seconds listenTime();

		void printTimes(const std::string_view name_, std::vector<std::chrono::nanoseconds> times_);
	}

	// DISABLED: opens the real device and plays a tone
	TEST(Listen, DISABLED_SineOnTheDefaultDevice) {
		const auto length = listenTime();
		auto session = Session { makeWasapiDevice() };

		auto graph = Graph {};
		const auto sine = graph.add(NodeKind::eSine);
		graph.set(sine, sineFrequency, { baseFrequency, ParameterMode::eLive });
		graph.set(sine, sineGain, { quietLevel, ParameterMode::eLive });
		graph.connect(sine, graph.add(NodeKind::eOutput));

		// The rise must not run on the null device, the speakers would start at its end
		if (not session.waitForDevice(AudioClock::now() + deviceLimit)) {
			FAIL() << "no device opened";
		}
		session.clearSamples();

		const auto start = AudioClock::now();
		const auto instance = session.play(graph);
		ref<Playback> playback = session.output().playback();

		for (auto progress = 0.F; progress < 1.F;) {
			session.step();
			progress = std::min(1.F, std::chrono::duration<f32> { AudioClock::now() - start } / riseTime);
			playback.setParameter(instance, sine, sineGain, std::lerp(quietLevel, peakLevel, progress));
		}

		// Halfway through what the rise leaves of the run
		session.runUntil(start + riseTime + (length - riseTime) / 2);
		playback.setParameter(instance, sine, sineFrequency, raisedFrequency);
		session.runUntil(start + length);

		session.finish();

		printTimes("block time", session.blockTimes);
		printTimes("call to output", session.callToOutput);
		printTimes("seal to output", session.sealToOutput);
		if (session.missedLatencies > 0u) {
			std::println("latency figures are partial: {} batches not sampled", session.missedLatencies);
		}
	}

	TEST(Cost, DISABLED_BlockOnTheNullDevice) {
		constexpr CostCase cases[] { { "1 sine", 1u, false }, { "64 sines", 64u, false }, { "1 sine into a convolution EQ", 1u, true } };

		for (const auto rate : { 48000u, 96000u }) {
			for (ref<const CostCase> entry : cases) {
				// No preferred device: the null device only
				auto session = Session { nullptr };
				ref<Playback> playback = session.output().playback();

				playback.requestRate(rate);
				const auto deadline = AudioClock::now() + rateLimit;
				while (session.output().state().sampleRate != rate && AudioClock::now() < deadline) {
					session.step();
				}
				ASSERT_EQ(session.output().state().sampleRate, rate);

				auto graph = Graph {};
				auto last = graph.add(NodeKind::eSine);
				if (entry.equalized) {
					const auto equalizer = graph.add(NodeKind::eConvolutionEq);
					graph.connect(last, equalizer);
					last = equalizer;
				}
				graph.connect(last, graph.add(NodeKind::eOutput));

				const auto compiled = session.compileGraph(graph);
				for (auto voice = 0u; voice < entry.voices; ++voice) {
					ASSERT_NE(playback.play(compiled).value, 0u);
				}

				session.runFor(costSettleTime);
				session.clearSamples();
				session.runFor(costMeasureTime);

				ASSERT_FALSE(session.blockTimes.empty());
				printTimes(std::format("{} Hz, {}", rate, entry.name), session.blockTimes);
			}
		}
	}

	// DISABLED: opens the real device and plays a tone, although below hearing
	TEST(Listen, DISABLED_LatencyOnTheDefaultDevice) {
		auto session = Session { makeWasapiDevice() };
		const auto deadline = AudioClock::now() + latencyLimit;

		if (not session.waitForDevice(deadline)) {
			FAIL() << "invalid run: the preferred device never started";
		}

		auto graph = Graph {};
		const auto sine = graph.add(NodeKind::eSine);
		const auto gain = graph.add(NodeKind::eGain);
		graph.set(sine, sineFrequency, { baseFrequency, ParameterMode::eConst });
		graph.set(sine, sineGain, { quietLevel, ParameterMode::eConst });
		graph.set(gain, gainGain, { quietLevel, ParameterMode::eLive });
		graph.connect(sine, gain);
		graph.connect(gain, graph.add(NodeKind::eOutput));

		const auto instance = session.play(graph);

		// The play gives a sample of its own, which must not be taken for the first call
		while (session.latencySamples() == 0u && not session.lost() && AudioClock::now() < deadline) {
			session.step();
		}
		session.clearSamples();

		for (auto call = 0uz; call < latencyCalls && not session.lost() && AudioClock::now() < deadline; ++call) {
			session.runFor(pauses[call % pauses.size()]);

			const auto before = session.latencySamples();
			session.output().playback().setParameter(instance, gain, gainGain, call % 2uz == 0uz ? lowerLevel : quietLevel);

			while (session.latencySamples() == before && not session.lost() && AudioClock::now() < deadline) {
				session.step();
			}
		}

		if (session.lost()) {
			FAIL() << "invalid run: the preferred device was lost";
		}

		const auto samples = session.callToOutput.size();
		const auto blockTimes = session.blockTimes;
		const auto fromCall = session.callToOutput;
		const auto fromSeal = session.sealToOutput;
		session.finish();

		printTimes("block time", blockTimes);
		printTimes("call to output", fromCall);
		printTimes("seal to output", fromSeal);
		std::println("samples: {}", samples);
		if (samples < latencyCalls) {
			FAIL() << "invalid run: only " << samples << " of " << latencyCalls << " samples";
		}
	}

	/**/

	namespace {
		Session::LogScope::LogScope() {
			Logger::setup();
		}

		Session::LogScope::~LogScope() {
			Logger::destroy();
		}

		Session::Session(uptr<OutputDevice> preferred_) :
			_log(),
			_pool(memory::Tag::eAudio),
			_output(Config {}, std::move(preferred_)),
			_nextFrame(AudioClock::now()),
			_finished(false),
			_deviceSeen(false),
			_lost(false),
			_latencySamples(0u),
			missedLatencies(0u) {
			_output.start();
		}

		Session::~Session() {
			finish();
		}

		sptr<const CompiledGraph> Session::compileGraph(ref<const Graph> graph_) {
			return make_sptr<const CompiledGraph>(std::move(compile(_pool, graph_).value()));
		}

		InstanceId Session::play(ref<const Graph> graph_) {
			_playing = SomeVal(_output.playback().play(compileGraph(graph_)));
			return *_playing;
		}

		void Session::runUntil(const AudioClock::time_point time_) {
			// Spins: a sleep on Windows rounds up to the timer period, which would stretch the frames and pauses
			const auto wait = [](const AudioClock::time_point until_) {
				while (AudioClock::now() < until_) {
					std::this_thread::yield();
				}
			};

			while (_nextFrame <= time_) {
				wait(_nextFrame);
				frame();
				_nextFrame += frameInterval;
			}
			wait(time_);
		}

		void Session::runFor(const std::chrono::nanoseconds duration_) {
			runUntil(AudioClock::now() + duration_);
		}

		void Session::step() {
			runUntil(_nextFrame);
		}

		bool Session::waitForDevice(const AudioClock::time_point deadline_) {
			while (_output.state().fallback && AudioClock::now() < deadline_) {
				step();
			}
			if (_output.state().fallback) {
				return false;
			}

			_deviceSeen = true;
			return true;
		}

		void Session::finish() {
			if (_finished) {
				return;
			}

			_finished = true;
			if (_playing) {
				const auto before = _latencySamples;
				_output.playback().stop(*_playing);

				const auto limit = AudioClock::now() + endingLimit;
				while (_latencySamples == before && AudioClock::now() < limit) {
					step();
				}
				runFor(std::min<std::chrono::nanoseconds>(_output.playback().stats().sealToOutput + endingMargin, drainLimit));
			}
			_output.stop();
		}

		void Session::clearSamples() {
			blockTimes.clear();
			callToOutput.clear();
			sealToOutput.clear();
			missedLatencies = 0u;
		}

		ref<AudioOutput> Session::output() noexcept {
			return _output;
		}

		u64 Session::latencySamples() const noexcept {
			return _latencySamples;
		}

		bool Session::lost() const noexcept {
			return _lost;
		}

		void Session::frame() {
			_output.frame();

			const auto stats = _output.playback().stats();
			for (auto index = 0u; index < stats.timings.count; ++index) {
				blockTimes.emplace_back(stats.timings.nanoseconds[index]);
			}
			if (stats.latencySamples > _latencySamples) {
				missedLatencies += stats.latencySamples - _latencySamples - 1u;
				_latencySamples = stats.latencySamples;
				callToOutput.push_back(stats.callToOutput);
				sealToOutput.push_back(stats.sealToOutput);
			}

			const auto state = _output.state();
			_deviceSeen = _deviceSeen || not state.fallback;
			_lost = _lost || (_deviceSeen && state.fallback);
			if (not _printedState
				|| _printedState->fallback != state.fallback
				|| _printedState->sampleRate != state.sampleRate
				|| _printedState->channels != state.channels) {
				_printedState = SomeVal(state);
				std::println(
					"{}: {} Hz, {} channels",
					state.fallback ? "null device" : "preferred device",
					state.sampleRate,
					state.channels
				);
			}
		}

		/** A number beyond `int` gives the bound of its sign, anything but a number the default */
		constexpr int parseListenSeconds(const std::string_view text_) noexcept {
			const auto* const last = std::to_address(text_.end());

			auto seconds = 0;
			const auto [end, error] = std::from_chars(text_.data(), last, seconds);
			if (error == std::errc::invalid_argument || end != last) {
				return defaultListenSeconds;
			}

			if (error == std::errc::result_out_of_range) {
				return text_.starts_with('-') ? minListenSeconds : maxListenSeconds;
			}

			return std::clamp(seconds, minListenSeconds, maxListenSeconds);
		}

		static_assert(parseListenSeconds("") == defaultListenSeconds);
		static_assert(parseListenSeconds("7s") == defaultListenSeconds);
		static_assert(parseListenSeconds("7") == 7);
		static_assert(parseListenSeconds("0") == minListenSeconds);
		static_assert(parseListenSeconds("61") == maxListenSeconds);
		static_assert(parseListenSeconds("99999999999") == maxListenSeconds);
		static_assert(parseListenSeconds("-99999999999") == minListenSeconds);

		std::chrono::seconds listenTime() {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
			const auto* const text = std::getenv("HG_LISTEN_SECONDS");
#pragma clang diagnostic pop
			return std::chrono::seconds { parseListenSeconds(text != nullptr ? text : "") };
		}

		void printTimes(const std::string_view name_, std::vector<std::chrono::nanoseconds> times_) {
			if (times_.empty()) {
				std::println("{}: no samples", name_);
				return;
			}

			std::ranges::sort(times_);
			// Nearest rank
			const auto percentile = [&times_](const std::size_t percent_) {
				const auto rank = (times_.size() * percent_ + 99uz) / 100uz;
				return std::chrono::duration<f64, std::milli> { times_[rank - 1uz] }.count();
			};
			std::println(
				"{}: median {:.3f} ms, p99 {:.3f} ms, worst {:.3f} ms, {} samples",
				name_,
				percentile(50uz),
				percentile(99uz),
				percentile(100uz),
				times_.size()
			);
		}
	}
}
