#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
#endif

namespace hg::engine::physics {
	/**
	 * Cache of shapes by content, one per backend; equal descriptions share one handle and one backend shape.
	 *
	 * Not synchronized: acquire and release belong to the creation context, outside of `PhysicsWorld::step`,
	 * and must not run concurrently with each other.
	 */
	class ShapeFactory {
	private:
		friend class PhysicsWorld;

	public:
		struct State;

	public:
		ShapeFactory();

		ShapeFactory(mref<ShapeFactory>) = delete;

		ShapeFactory(ref<const ShapeFactory>) = delete;

		~ShapeFactory();

	private:
		UniquePtr<State> _state;

	public:
		/** Returns the cached shape of an equal description, or creates it; every acquire needs one release. */
		[[nodiscard]] ShapeHandle acquire(ref<const ShapeDesc> desc_);

		/** Drops one reference; a stale or invalid handle is a code error. */
		void release(const ShapeHandle handle_);

	public:
		[[nodiscard]] u32 liveShapes() const noexcept;
	};
}
