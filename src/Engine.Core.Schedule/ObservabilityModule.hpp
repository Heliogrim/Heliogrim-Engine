#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
#endif

namespace hg::engine::core::schedule {
	/**
	 * Owns the observability lifecycle of the engine: rings are set up on engine init and any capture ends before the scheduler stops.
	 * Lives in Engine.Core.Schedule because that bundle already depends on Engine.Observability (Engine.Core does not).
	 */
	class ObservabilityModule final :
		public RootModule {
	private:
		friend class ::hg::engine::core::ModuleSlotAccess;

	public:
		using this_type = ObservabilityModule;

	public:
		ObservabilityModule() noexcept = default;

		ObservabilityModule(cref<this_type>) = delete;

		ObservabilityModule(mref<this_type>) = delete;

		~ObservabilityModule() = default;

	private:
		static constinit std::atomic<ptr<ObservabilityModule>> _moduleSlot;

	public:
		[[nodiscard]] static Opt<ref<ObservabilityModule>> get() noexcept {
			return engine::module<ObservabilityModule>();
		}

	public:
		/**
		 * Allocates the rings; `workers_` is the scheduler's worker count.
		 */
		void setup(const u32 workers_);

		/**
		 * Ends any capture, then releases the rings. Call before the scheduler stops.
		 */
		void stop() noexcept;

		/**
		 * Starts a capture into `file_`. A positive `duration_` ends it by itself (see `CaptureOptions::duration`).
		 * An explicit capture records every frame; tier sampling is for unattended captures.
		 */
		[[nodiscard]] Result<void, diag::Diagnostic> requestCapture(
			mref<std::filesystem::path> file_,
			const std::chrono::seconds duration_ = std::chrono::seconds { 0 }
		);
	};
}
