#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Physics;
import Engine.Physics.Jolt;
import Engine.Physics.Scene;
import Engine.Reflect;
#endif

namespace hg::engine::physics {
	class SphereShapeCollisionModel final :
		public InheritMeta<SphereShapeCollisionModel, PhysicsSceneSystemModel> {
	public:
		using this_type = SphereShapeCollisionModel;

	public:
		SphereShapeCollisionModel(ref<SceneComponent> owner_);

		SphereShapeCollisionModel(mref<this_type>) noexcept = default;

		~SphereShapeCollisionModel() override;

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
