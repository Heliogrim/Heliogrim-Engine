#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Scene;
import Engine.Scheduler;
import Engine.Scheduler.Runtime;
#endif

namespace hg::engine::scene::schedule {
	struct SceneUpdateStageOptions {
		SceneUpdateFlags flags;
	};

	class SceneUpdateStage final :
		public scheduler::PipelineStage {
	public:
		using this_type = SceneUpdateStage;

	public:
		SceneUpdateStage(
			cref<scheduler::StageIdentifier> identifier_,
			pipeline_handle_type pipeline_,
			mref<SceneUpdateStageOptions> options_
		);

		~SceneUpdateStage() override;

	private:
		SceneUpdateStageOptions _options;

	public:
		void staticDispatch(cref<scheduler::StaticStageDispatcher> dispatcher_) override;

		void dynamicDispatch(cref<scheduler::DynamicStageDispatcher> dispatcher_) override;

		[[nodiscard]] scheduler::graph::StageDecl decl() const noexcept override;
	};
}
