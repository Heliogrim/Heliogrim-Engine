#include "../pch.h"

/**/

#include "../Harness/ValidationCapture.hpp"

import Engine.Common;
import std;

using namespace hg::test::gpu;
using namespace hg;

namespace {
	void feed(ref<ValidationCapture> capture_, const ptr<const char> id_, const ptr<const char> text_) {
		const VkDebugUtilsMessengerCallbackDataEXT data {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT,
			.pMessageIdName = id_,
			.pMessage = text_
		};
		ValidationCapture::capture(VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT, VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &data, &capture_);
	}
}

TEST(ValidationCapture, UnrelatedMessageInExpectScopeStillFails) {

	ValidationCapture capture {};
	{
		const auto expected = capture.expect("SYNC-HAZARD-READ-AFTER-WRITE");
		feed(capture, "SYNC-HAZARD-READ-AFTER-WRITE", "hazard");
		feed(capture, "VUID-unrelated", "other");

		EXPECT_EQ(expected.messages().size(), 1uz);
		EXPECT_EQ(capture.messages().size(), 1uz);
	}
}

TEST(ValidationCapture, ScopeEndsOnUnwind) {

	ValidationCapture capture {};
	try {
		const auto expected = capture.expect("SYNC-HAZARD-READ-AFTER-WRITE");
		throw std::runtime_error("unwind");
	} catch (const std::runtime_error&) {}

	feed(capture, "SYNC-HAZARD-READ-AFTER-WRITE", "late");
	EXPECT_EQ(capture.messages().size(), 1uz);
}
