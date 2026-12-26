#pragma once

#include "AccelerationPipeline.hpp"
#include "PipelineArtifact.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
#endif

namespace hg::engine::accel {
	/** What the driver reported for one pipeline creation; only meaningful when `valid`. */
	struct CreationFeedback {
		/** the driver reported feedback for this creation */
		bool valid = false;
		u64 micros = 0uLL;
		bool driverCacheHit = false;
	};

	/** What one driver pipeline is created from: the effect, the fixed state and the tier to compile at. */
	struct BackendRequest {
		smr<const AccelerationEffect> effect;
		ref<const FixedState> state;
		PipelineKind kind = PipelineKind::eGraphics;
		lang::ir::Tier tier = lang::ir::Tier::eBuild;
		/** T1a hit to build from (a backend that cannot use it compiles in full); never owned */
		ptr<const PipelineArtifact> hit = nullptr;
		/** filled by a full compile when the artifact is complete, else left empty */
		ptr<PipelineArtifact> capture = nullptr;
		/** filled by a backend that can measure the creation, else left untouched */
		ptr<CreationFeedback> feedback = nullptr;
		Opt<MaterialFunctionSetRef> material = None;
	};

	/**
	 * @details Graphics API neutral creation seam under the pipeline cache; the Vulkan implementation lives in Accel.Compile.
	 */
	class PipelineBackend {
	public:
		virtual ~PipelineBackend() = default;

		/** Blocking; null on failure. May be called from several threads at once. */
		[[nodiscard]] virtual smr<const AccelerationPipeline> create(ref<const BackendRequest> request_) = 0;

		/** The shader content key `create` would compile; None when the effect cannot be keyed. */
		[[nodiscard]] virtual Opt<lang::ir::PipelineKey> shaderKeyOf(ref<const BackendRequest> request_) = 0;
	};
}
