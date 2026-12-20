#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
#endif

namespace hg::engine::physics {
	class FiberJobSystem;
	class PhysicsWorld;
	class ShapeFactory;
}

namespace hg::engine::physics {
	class PhysicsBackend {
	private:
		friend class PhysicsWorld;

	public:
		PhysicsBackend();

		PhysicsBackend(mref<PhysicsBackend>) = delete;

		PhysicsBackend(ref<const PhysicsBackend>) = delete;

		~PhysicsBackend();

	private:
		bool _registered;
		u32 _width;
		UniquePtr<FiberJobSystem> _jobSystem;
		UniquePtr<ShapeFactory> _shapes;
		u32 _liveWorlds;

	public:
		void setup();

		void start(const u32 width_);

		void stop();

		void destroy();

	public:
		/** The world must be dropped before `destroy()`; `ePerRegion` origins are not implemented and panic. */
		[[nodiscard]] UniquePtr<PhysicsWorld> makeWorld(ref<const PhysicsWorldDesc> desc_);

	public:
		[[nodiscard]] u32 width() const noexcept;

		[[nodiscard]] ref<FiberJobSystem> jobSystem();

		/** One factory per backend, outside of any world. */
		[[nodiscard]] ref<ShapeFactory> shapes() noexcept;

		[[nodiscard]] static bool doublePrecision() noexcept;

	private:
	};
}
