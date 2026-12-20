#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Core;
#endif

namespace hg::engine::physics {
	class PhysicsBackend;
}

namespace hg::engine {
	class Physics :
		public core::CoreModule {
	private:
		friend class ::hg::engine::core::ModuleSlotAccess;

	public:
		Physics(ref<Engine> engine_) noexcept;

		~Physics() override;

	private:
		static constinit std::atomic<ptr<Physics>> _moduleSlot;

	public:
		[[nodiscard]] static Opt<ref<Physics>> get() noexcept {
			return engine::module<Physics>();
		}

	public:
		void setup() override;

		void start() override;

		void stop() override;

		void destroy() override;

	private:
		UniquePtr<physics::PhysicsBackend> _backend;

	public:
		[[nodiscard]] ref<physics::PhysicsBackend> backend() noexcept;
	};
}
