#pragma once

#include "../EffectCompiler.hpp"
#include "../Stage/StageComposer.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Pipeline;
import Engine.Common;
#endif

namespace hg::engine::accel {
	/**
	 * @details Creates graphics pipelines through the Vulkan effect compiler; nothing Vulkan is part of the interface.
	 */
	class VkPipelineBackend final :
		public PipelineBackend {
	public:
		VkPipelineBackend();

		~VkPipelineBackend() override;

	public:
		[[nodiscard]] smr<const AccelerationPipeline> create(ref<const BackendRequest> request_) override;

		/** Hashes the stages only, so the key is the same before and after `create`. */
		[[nodiscard]] Opt<lang::ir::PipelineKey> shaderKeyOf(ref<const BackendRequest> request_) override;

	private:
		uptr<EffectCompiler> _compiler;
		StageComposer _composer;
	};
}
