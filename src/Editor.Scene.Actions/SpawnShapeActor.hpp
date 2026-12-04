#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Action;
import Engine.ACS;
import Engine.Common;
import Engine.Common.Math;
#endif

namespace hg::editor::scene::actions {
	class SpawnShapeActor :
		public DelegateAction {
	public:
		enum class ShapeType {
			eBox, eSphere
		};

	public:
		SpawnShapeActor(ShapeType shapeType_, mref<math::Location> location_);

		~SpawnShapeActor() override;

		void claims(_Inout_ ref<Vector<ActionClaim>> out_) const override;

	private:
		Opt<ActorRef<>> _actorRef;
	};
}
