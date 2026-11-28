#pragma once

#include <Engine.Common/Sal.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Editor.Action;
import Engine.ACS;
import Engine.Common;
import Engine.Common.Math;
#endif

namespace hg::editor::scene::actions {
	struct SpawnDirectionalLightActorOptions {
		math::fvec3 luminance;
		math::Rotator direction;
	};

	struct SpawnPointLightActorOptions {};

	struct SpawnSpotLightActorOptions {};

	using SpawnLightActorOptions = Variant<SpawnDirectionalLightActorOptions, SpawnPointLightActorOptions, SpawnSpotLightActorOptions>;

	class SpawnLightActor :
		public DelegateAction {
	public:
		~SpawnLightActor() override;

		SpawnLightActor(
			mref<math::Location> location_,
			mref<SpawnLightActorOptions> options_
		);

		void claims(_Inout_ ref<Vector<ActionClaim>> out_) const override;

	private:
		Opt<ActorRef<>> _actorRef;
	};
}
