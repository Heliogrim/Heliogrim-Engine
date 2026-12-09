module;

module Engine.Observability.Schedule;

import std;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Observability;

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

void ObservabilityModule::captureFromArguments(
	const int argc_,
	ptr<ptr<char>> argv_,
	ref<const std::filesystem::path> logDir_
) {
	constexpr std::string_view flag { "--trace=" };

	for (int i = 1; i < argc_; ++i) {
		const std::string_view arg { argv_[i] };
		if (not arg.starts_with(flag)) {
			continue;
		}

		u32 seconds = 0u;
		const auto tail = arg.substr(flag.size());
		const auto end = tail.data() + tail.size();
		if (const auto res = std::from_chars(tail.data(), end, seconds); res.ec != std::errc {} || res.ptr != end) {
			Logger::warn("Ignoring malformed argument `{}`: expected `--trace=<seconds>`.", arg);
			return;
		}

		if (seconds == 0u) {
			return;
		}

		auto ec = std::error_code {};
		std::filesystem::create_directories(logDir_, ec);
		if (ec) {
			const auto dir = logDir_.generic_u8string();
			Logger::warn(
				"Cannot create capture directory `{}`: {}.",
				std::string_view { reinterpret_cast<ptr<const char>>(dir.data()), dir.size() },
				ec.message()
			);
			return;
		}
		if (const auto started = requestCapture(logDir_ / "trace.hgtrace", std::chrono::seconds { seconds }); not started.has_value()) {
			Logger::warn(diag::render(started.error()));
		}
		return;
	}
}
