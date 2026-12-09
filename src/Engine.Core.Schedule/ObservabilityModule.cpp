#include "ObservabilityModule.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Observability;

using namespace hg::engine::core;
using namespace hg::engine;
using namespace hg;

constinit std::atomic<ptr<schedule::ObservabilityModule>> schedule::ObservabilityModule::_moduleSlot { nullptr };
static_assert(ModuleSlotAccess::published<schedule::ObservabilityModule>);

void schedule::ObservabilityModule::setup(const u32 workers_) {
	obs::initObservability(workers_);
}

void schedule::ObservabilityModule::stop() noexcept {
	obs::shutdownObservability();
}

Result<void, diag::Diagnostic> schedule::ObservabilityModule::requestCapture(
	mref<std::filesystem::path> file_,
	const std::chrono::seconds duration_
) {
	return obs::startCapture({ .file = ::hg::move(file_), .duration = duration_, .sampleEveryFrames = 0u });
}
