module;

#include <Engine.Common/String/Utf8String.hpp>

module Engine.Observability.Schedule;

import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Observability;
import std;

import :ObservabilityModule;

using namespace hg::engine::core;
using namespace hg::engine;
using namespace hg;

constinit std::atomic<ptr<ObservabilityModule>> ObservabilityModule::_moduleSlot { nullptr };
static_assert(ModuleSlotAccess::published<ObservabilityModule>);

void ObservabilityModule::setup(const u32 workers_) {
	obs::initObservability(workers_);
}

void ObservabilityModule::endCapture() noexcept {
	if (const auto stopped = obs::stopCapture(); not stopped.has_value()) {
		Logger::warn(diag::render(stopped.error()));
	}
}

void ObservabilityModule::destroy() noexcept {
	obs::shutdownObservability();
}

Result<void, diag::Diagnostic> ObservabilityModule::requestCapture(
	mref<std::filesystem::path> file_,
	const std::chrono::seconds duration_
) {
	return obs::startCapture({ .file = ::hg::move(file_), .duration = duration_, .sampleEveryFrames = 0u });
}

void ObservabilityModule::captureFor(const std::chrono::seconds duration_, ref<const std::filesystem::path> logDir_) {
	// a negative duration would start a capture without a deadline
	if (duration_ <= std::chrono::seconds::zero()) {
		return;
	}

	auto ec = std::error_code {};
	std::filesystem::create_directories(logDir_, ec);
	if (ec) {
		const auto dir = toUtf8(logDir_);
		Logger::warn(
			"Cannot create capture directory `{}`: {}.",
			dir ? toByteString(*dir) : String { "<not valid Unicode>" },
			ec.message()
		);
		return;
	}

	if (const auto started = requestCapture(logDir_ / "trace.hgtrace", duration_); not started.has_value()) {
		Logger::warn(diag::render(started.error()));
	}
}
