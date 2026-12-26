#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Core;
#endif

namespace hg::engine::reflow {
	class BindingScheduler;
	class DataWatcher;
}

namespace hg::engine::reflow::theming {
	class Theming;
}

namespace hg::engine {
	class Reflow :
		public core::SubModule {
	public:
		using this_type = Reflow;

	public:
		Reflow(const non_owning_rptr<Engine> engine_);

		~Reflow() override;

	private:
		CompactSet<core::SubModuleDependency> _dependencies;

	public:
		[[nodiscard]] core::DependencyKey moduleKey() const noexcept override;

		[[nodiscard]] cref<CompactSet<core::SubModuleDependency>> dependencies() const noexcept override;

	public:
		void setup() override;

		void start() override;

		void stop() override;

		void destroy() override;

	private:
		UniquePtr<reflow::theming::Theming> _theming;
		UniquePtr<reflow::DataWatcher> _watcher;
		UniquePtr<reflow::BindingScheduler> _bindingScheduler;

	public:
		[[nodiscard]] ref<const reflow::theming::Theming> getTheming() const noexcept;

		[[nodiscard]] ref<reflow::theming::Theming> getTheming() noexcept;

		[[nodiscard]] ref<const reflow::DataWatcher> getDataWatcher() const noexcept;

		[[nodiscard]] ref<reflow::DataWatcher> getDataWatcher() noexcept;

		[[nodiscard]] ref<const reflow::BindingScheduler> getBindingScheduler() const noexcept;

		[[nodiscard]] ref<reflow::BindingScheduler> getBindingScheduler() noexcept;
	};
}
