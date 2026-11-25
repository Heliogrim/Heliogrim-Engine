#pragma once

#include "Compile/CompileContext.hpp"
#include "Vocabulary/GraphPolicy.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Shape hysteresis (Q14.4, design 5.2): a feature that leaves stays effective until unused for `blockReleaseDelayFrames`,
	 * so one that returns before then costs no recompile.
	 */
	class Demand {
	public:
		using this_type = Demand;

	public:
		explicit Demand(ref<const GraphPolicy> policy_);

		~Demand();

	private:
		u32 _releaseDelay;
		DenseMap<FeatureId, u64, std::hash<FeatureId>> _lastWanted;

		/* sorted by name */
		FeatureSet _effective;
		bool _changed;

	public:
		void observe(ref<const FeatureSet> wanted_, const u64 frame_);

		/** Sorted by name. */
		[[nodiscard]] FeatureSet effective() const;

		/** Whether the last `observe` changed the effective set. */
		[[nodiscard]] bool shapeChangeDue() const;
	};
}
