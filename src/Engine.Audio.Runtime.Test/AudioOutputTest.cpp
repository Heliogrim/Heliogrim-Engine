#include <gtest/gtest.h>

/**/

#include "FakeDevice.hpp"
#include "OutputFixtures.hpp"

/**/

import Engine.Async;
import Engine.Audio.Dsp;
import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Config;
import Engine.Config.Providers;
import Engine.Memory;
import std;

using namespace hg::engine::audio::dsp;
using namespace hg::engine::audio;
using namespace hg::engine;
using namespace hg;

namespace hg::test {
	namespace {
		using Call = FakeDevice::Call;

		/** The device thread blocks in every `wait`, the test releases it step by step */
		struct Rig {
		public:
			explicit Rig(ref<const Config> config_ = Config {}) {
				auto owned = make_uptr<FakeDevice>();
				device = owned.get();
				device->blocking = true;
				device->onWait = [this] { waiting.release(); };
				output = make_uptr<AudioOutput>(config_, std::move(owned));
			}

		public:
			LoggerScope logger;
			memory::PagePool pool { memory::Tag::eAudio };
			SineGraph graph = sineGraph(pool);

			std::counting_semaphore<> waiting { 0 };
			/** Owned by `output`; its fields belong to the device thread while that runs */
			ptr<FakeDevice> device = nullptr;
			uptr<AudioOutput> output;

		public:
			InstanceId play() {
				return output->playback().play(graph.compiled);
			}

			/** Returns inside the first `wait` */
			void start() {
				output->start();
				waiting.acquire();
			}

			/** Each step is complete on return */
			void step(const u32 count_ = 1u) {
				for (auto i = 0u; i < count_; ++i) {
					device->wake();
					waiting.acquire();
				}
			}
		};
	}

	TEST(AudioOutput, RendersOnTheAffineThread) {
		auto rig = Rig {};
		auto affine = ptr<async::AffineThread> { nullptr };
		auto id = std::thread::id {};
		rig.device->onWait = [&] {
			affine = async::AffineThread::current();
			id = std::this_thread::get_id();
			rig.waiting.release();
		};

		rig.start();
		rig.step();
		const auto state = rig.output->state();
		rig.output->stop();

		EXPECT_NE(affine, nullptr);
		EXPECT_NE(id, std::this_thread::get_id());
		EXPECT_FALSE(rig.device->output.empty());

		EXPECT_FALSE(state.fallback);
		EXPECT_EQ(state.sampleRate, 48000u);
		EXPECT_EQ(state.channels, 2u);
	}

	TEST(AudioOutput, NoDeviceCallAfterStop) {
		auto rig = Rig {};
		rig.start();
		rig.step(4u);
		rig.output->stop();

		const auto calls = rig.device->calls;
		const auto frames = rig.device->output.size();
		ASSERT_GE(calls.size(), 2u);
		EXPECT_EQ(calls[calls.size() - 2u], Call::eClose);
		EXPECT_EQ(calls.back(), Call::eLeaveThread);

		rig.play();
		rig.output->frame();
		rig.output->stop();
		EXPECT_EQ(rig.device->calls, calls);
		EXPECT_EQ(rig.device->output.size(), frames);
	}

	TEST(AudioOutput, StartPlayStopDestroy) {
		for (auto run = 0u; run < 100u; ++run) {
			auto rig = Rig {};
			rig.start();
			for (auto i = 0u; i < 10u; ++i) {
				EXPECT_NE(rig.play().value, 0u);
			}
			rig.output->frame();
			rig.step(2u);

			// Every other run leaves the stop to the destructor
			if (run % 2u == 0u) {
				rig.output->stop();
				EXPECT_TRUE(std::ranges::any_of(rig.device->output, [](const auto value_) { return value_ != 0.F; }));
			}
		}
	}

	TEST(AudioOutput, StopEndsTheWait) {
		auto rig = Rig {};
		rig.start();
		// Nothing but `stop` releases this wait
		rig.output->stop();
		EXPECT_EQ(rig.device->count(Call::eLeaveThread), 1);

		// The null device ends its wait by itself, so this only shows that `stop` returns
		auto silent = AudioOutput { Config {}, nullptr };
		silent.start();
		silent.stop();
	}

	TEST(AudioOutput, ReadsTheStftSizeSetting) {
		auto config = Config {};
		const auto& provider = config.registerProvider(make_uptr<cfg::ProjectProvider>());
		ASSERT_TRUE(config.init(cfg::AudioConfigProperty::eStftSize, 4096u, query_provider_id(provider)).has_value());

		auto rig = Rig { config };
		rig.graph = sineGraph(rig.pool, true);
		rig.play();
		rig.output->frame();
		rig.start();
		rig.step(20u);
		rig.output->stop();

		const auto first = std::ranges::find_if(rig.device->output, [](const auto value_) { return std::abs(value_) > 1e-3F; });
		const auto onset = std::distance(rig.device->output.begin(), first) / 2;
		// The node delays the sine by the STFT size less one block
		EXPECT_NEAR(static_cast<double>(onset), 4096. - 256., 16.);
	}

	TEST(AudioOutput, FrameBeforeStartIsHarmless) {
		auto rig = Rig {};
		rig.play();
		rig.output->frame();
		rig.start();
		rig.step(100u);
		rig.output->stop();

		expectSine(*rig.device);
	}

	TEST(AudioOutput, DestroyWithoutStart) {
		auto rig = Rig {};
		rig.play();
		rig.output->frame();
		rig.play();
		EXPECT_TRUE(rig.device->calls.empty());
		rig.output.reset();

		const auto silent = AudioOutput { Config {}, nullptr };
	}

	TEST(AudioOutput, FrameAfterStopIsHarmless) {
		auto rig = Rig {};
		rig.start();
		rig.output->stop();
		const auto calls = rig.device->calls;

		// More frames than there are batches, none of them comes back
		for (auto i = 0u; i < 2u * defaultPlaybackLimits.batches; ++i) {
			rig.play();
			rig.output->frame();
		}
		EXPECT_EQ(rig.device->calls, calls);
		EXPECT_GT(rig.output->playback().stats().batchesDeferred, 0u);
	}

	TEST(AudioOutput, DevicesComeFromThePreferredDevice) {
		auto rig = Rig {};
		rig.device->devices.push_back({ .id = { .value = "speakers" }, .name = "Speakers", .isDefault = true });

		const auto devices = rig.output->devices();
		ASSERT_TRUE(devices.has_value());
		ASSERT_EQ(devices->size(), 1u);
		EXPECT_EQ(devices->front().id.value, "speakers");
		EXPECT_TRUE(devices->front().isDefault);

		auto silent = AudioOutput { Config {}, nullptr };
		const auto none = silent.devices();
		ASSERT_TRUE(none.has_value());
		EXPECT_TRUE(none->empty());
	}
}
