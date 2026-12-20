#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::physics {
	class FiberJobSystem;
}

namespace hg::engine::physics {
	class PhysicsBackend {
	public:
		PhysicsBackend() noexcept;

		PhysicsBackend(mref<PhysicsBackend>) = delete;

		PhysicsBackend(cref<PhysicsBackend>) = delete;

		~PhysicsBackend();

	public:
		void setup();

		void start(u32 width_);

		void stop();

		void destroy();

	public:
		[[nodiscard]] u32 width() const noexcept;

		[[nodiscard]] ref<FiberJobSystem> jobSystem();

		[[nodiscard]] static bool doublePrecision() noexcept;

	private:
		bool _registered;
		u32 _width;
		UniquePtr<FiberJobSystem> _jobSystem;
	};
}
