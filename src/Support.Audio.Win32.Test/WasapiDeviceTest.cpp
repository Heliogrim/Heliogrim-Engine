#include <gtest/gtest.h>

/**/

import Engine.Audio.Runtime;
import Engine.Common;
import Engine.Logging;
import Support.Audio.Win32;
import std;

using namespace hg::engine::audio;
using namespace hg;

namespace hg::test {
	TEST(WasapiDevice, WakeWorksWithoutOpen) {
		const auto device = makeWasapiDevice();
		ASSERT_NE(device, nullptr);

		device->wake();
		EXPECT_EQ(device->wait(), DeviceWake::eWoken);

		device->wake();
	}

	// DISABLED: asks the Windows audio service
	TEST(WasapiDevice, DISABLED_EnumerateListsEachDeviceOnce) {
		const auto device = makeWasapiDevice();
		const auto listed = device->enumerate();
		ASSERT_TRUE(listed.has_value());

		auto ids = DenseSet<String> {};
		auto defaults = 0;
		for (const auto& info : *listed) {
			EXPECT_TRUE(ids.insert(info.id.value).second);
			defaults += info.isDefault ? 1 : 0;
		}
		EXPECT_LE(defaults, 1);
	}

	// DISABLED: opens the real device, although it only plays silence
	TEST(WasapiDevice, DISABLED_OpensTheDefaultDevice) {
		constexpr auto periods = 50;

		Logger::setup();
		const auto device = makeWasapiDevice();
		device->enterThread();

		// also after a failed assertion: `close` is what logs why a call failed
		const auto leave = [](const ptr<OutputDevice> entered_) {
			entered_->close();
			entered_->leaveThread();
			Logger::destroy();
		};
		const auto left = std::unique_ptr<OutputDevice, decltype(leave)> { device.get(), leave };

		const auto format = device->open(nullptr);
		ASSERT_TRUE(format.has_value());

		// a stream which has not started offers its whole buffer
		const auto whole = device->acquire();
		ASSERT_TRUE(whole.has_value());
		ASSERT_FALSE(whole->empty());
		const auto bufferTime = durationOf(whole->size() / format->channels, format->sampleRate);
		ASSERT_TRUE(device->release(0).has_value());

		ASSERT_TRUE(device->start().has_value());
		EXPECT_GE(device->queued(), bufferTime / 2);

		for (auto period = 0; period < periods; ++period) {
			ASSERT_EQ(device->wait(), DeviceWake::ePeriod);

			const auto buffer = device->acquire();
			ASSERT_TRUE(buffer.has_value());
			std::ranges::fill(*buffer, 0.F);

			const auto queued = device->queued();
			ASSERT_TRUE(device->release(static_cast<u32>(buffer->size() / format->channels)).has_value());

			std::cout << "period " << period << ": queued "
				<< std::chrono::duration_cast<std::chrono::microseconds>(queued).count() << " us\n";
		}
	}
}
