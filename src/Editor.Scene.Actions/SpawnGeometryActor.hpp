#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Action;
import Engine.ACS;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Common.Math;
#endif

namespace hg::editor::scene::actions {
	class SpawnGeometryActor :
		public DelegateAction {
	public:
		SpawnGeometryActor(TypedAssetGuid<engine::assets::StaticGeometry> assetGuid_, mref<math::Location> location_);

		~SpawnGeometryActor() override;

		void claims(_Inout_ ref<Vector<ActionClaim>> out_) const override;

	private:
		Opt<ActorRef<>> _actorRef;
	};
}
