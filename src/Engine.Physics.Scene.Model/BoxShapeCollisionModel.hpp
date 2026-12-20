#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Reflect;
#endif

namespace hg::engine::physics {
	class BoxShapeCollisionModel final :
		public InheritMeta<BoxShapeCollisionModel, PhysicsSceneSystemModel> {
	public:
		using this_type = BoxShapeCollisionModel;

	public:
		BoxShapeCollisionModel(ref<SceneComponent> owner_);

		BoxShapeCollisionModel(mref<this_type>) noexcept = default;

		~BoxShapeCollisionModel() override;

	public:
		ref<this_type> operator=(mref<this_type>) noexcept = default;

	public:
		void create(ref<PhysicsSceneSystem> system_) override;

		void update(ref<PhysicsSceneSystem> system_) override;

		void readback(ref<PhysicsSceneSystem> system_) override;

		void destroy(ref<PhysicsSceneSystem> system_) override;

	private:
		ShapeHandle _shape {};
		BodyHandle _body {};
	};
}
