#pragma once

#include <gtest/gtest.h>

/**/

#include "HeadlessEngine.hpp"
#include "ValidationCapture.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::test::gpu {
	/** Runs the teardown on every exit path (failed ASSERT, rethrow); `fire` runs it once, early, so validation sees the destroys. */
	class Teardown {
	public:
		explicit Teardown(std::function<void()> fn_) :
			_fn(std::move(fn_)) {}

		~Teardown() {
			fire();
		}

	private:
		std::function<void()> _fn;

	public:
		void fire() {
			if (auto fn = std::exchange(_fn, nullptr)) {
				fn();
			}
		}
	};

	[[nodiscard]] bool validationLayerAvailable();

	/** Fails the current test listing every message. */
	void expectNoMessages(ref<const Vector<String>> messages_);

	/**
	 * @details Brings up a headless device per test and fails the test on any validation warning or error.
	 */
	class GpuTest :
		public ::testing::Test {
	protected:
		uptr<HeadlessEngine> _engine;
		uptr<ValidationCapture> _validation;

	protected:
		/** Benchmarks opt out: validation layers distort timing and are absent outside Debug. */
		[[nodiscard]] virtual bool validated() const noexcept {
			return true;
		}

		void SetUp() override;

		void TearDown() override;

	public:
		[[nodiscard]] sptr<engine::graphics::Device> device() const;

		[[nodiscard]] ref<ValidationCapture> validation();

		/**
		 * @details Destroys the device and instance; idempotent, the captured messages stay readable.
		 */
		void teardownDevice();
	};
}
