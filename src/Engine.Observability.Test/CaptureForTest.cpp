#include "pch.h"

/**/

#include "CaptureGuard.hpp"
#include "TempFile.hpp"

import Engine.Common;
import Engine.Logging;
import Engine.Observability;
import Engine.Observability.Schedule;
import std;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		/* Removes the directory on scope exit, also when an assertion returns early. */
		struct TempDir {
			std::filesystem::path path;

			explicit TempDir(const std::string_view name_) :
				path(std::filesystem::temp_directory_path() / std::format("hg_obs_{}", name_)) {
				std::filesystem::remove_all(path);
			}

			~TempDir() {
				std::error_code ec {};
				std::filesystem::remove_all(path, ec);
			}
		};

		/* A second start is refused while a capture runs, so a successful one proves that none did. */
		bool captureRuns(ref<engine::ObservabilityModule> module_) {
			const TempFile probe { "capture_for_probe" };
			auto file = probe.path;
			const auto started = module_.requestCapture(::hg::move(file), std::chrono::seconds { 60 });
			if (started.has_value()) {
				module_.endCapture();
			}
			return not started.has_value();
		}
	}

	TEST(CaptureFor, PositiveDurationCapturesIntoANewDirectory) {
		const TempDir dir { "capture_for" };
		const CaptureGuard guard { 0u };
		auto module = engine::ObservabilityModule {};

		module.captureFor(std::chrono::seconds { 60 }, dir.path / "nested");
		EXPECT_TRUE(captureRuns(module));
		module.endCapture();

		EXPECT_FALSE(captureRuns(module));
		EXPECT_TRUE(std::filesystem::exists(dir.path / "nested" / "trace.hgtrace"));
	}

	TEST(CaptureFor, NonPositiveDurationStartsNothing) {
		const TempDir dir { "capture_for_none" };
		const CaptureGuard guard { 0u };
		auto module = engine::ObservabilityModule {};

		module.captureFor(std::chrono::seconds { 0 }, dir.path);
		module.captureFor(std::chrono::seconds { -1 }, dir.path);

		EXPECT_FALSE(captureRuns(module));
		EXPECT_FALSE(std::filesystem::exists(dir.path));
	}

	TEST(CaptureFor, UnusableDirectoryStartsNothing) {
		const TempDir dir { "capture_for_file" };
		const CaptureGuard guard { 0u };
		auto module = engine::ObservabilityModule {};
		// the refusal is logged
		Logger::setup();
		std::ofstream { dir.path } << "file";

		module.captureFor(std::chrono::seconds { 60 }, dir.path);
		EXPECT_FALSE(captureRuns(module));

#ifdef _WIN32
		// an unpaired surrogate has no UTF-8 form
		const auto unnamed = dir.path / std::wstring(1uz, static_cast<wchar_t>(0xD800));
		EXPECT_NO_THROW(module.captureFor(std::chrono::seconds { 60 }, unnamed));
		EXPECT_FALSE(captureRuns(module));
#endif
		Logger::destroy();
	}
}
