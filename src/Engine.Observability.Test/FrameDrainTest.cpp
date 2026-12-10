#include "pch.h"

/**/

#include "CaptureGuard.hpp"
#include "TempFile.hpp"
#include "../Engine.Scheduler.Test/TestSchedulerEngine.hpp"

import std;
import Engine.Common;
import Engine.Observability;
import Engine.Scheduler;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {

	TEST(FrameDrain, SubmitFrameDrainWithoutCaptureIsNoop) {
		const CaptureGuard guard { 0u };
		// no scheduler is running: a queued task would dereference a null `Scheduler::get()`
		ASSERT_FALSE(engine::Scheduler::get().has_value());
		submitFrameDrain();
	}

	TEST(FrameDrain, SubmitFrameDrainQueuesOneDrainWhileRunning) {
		const CaptureGuard guard { 0u };
		const TempFile file { "frame_drain" };
		SchedulerModule::structuredRuntimeTest(
			2u,
			[&](nmpt<engine::Scheduler>) {
				CaptureOptions options {};
				options.file = file.path;
				ASSERT_TRUE(startCapture(options).has_value());
				markFrame(7uLL);
				submitFrameDrain();
				submitFrameDrain();
				ASSERT_TRUE(stopCapture().has_value());
			}
		);
		const auto read = TraceReader::open(file.path);
		ASSERT_TRUE(read.has_value());
		EXPECT_EQ(read->frameMarksNs().size(), 1uz);
	}

	TEST(FrameDrain, DrainAfterTheDeadlineEndsTheCapture) {
		const CaptureGuard guard { 0u };
		const TempFile file { "frame_deadline" };
		CaptureOptions options {};
		options.file = file.path;
		options.duration = std::chrono::milliseconds { 1 };
		ASSERT_TRUE(startCapture(options).has_value());

		// before the deadline a drain keeps the capture running
		drainFrame();
		EXPECT_EQ(startCapture().error().code()->code.number, 2);

		std::this_thread::sleep_for(std::chrono::milliseconds { 10 });
		drainFrame();

		// the capture ended itself and wrote the End chunk
		ASSERT_TRUE(startCapture().has_value());
		std::ignore = stopCapture();
		EXPECT_TRUE(TraceReader::open(file.path).has_value());
	}
}
