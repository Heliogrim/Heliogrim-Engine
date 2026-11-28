#pragma once
#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Scheduler;
import Engine.Scheduler.Runtime;
#endif

namespace hg::engine::reflow::schedule {
	class ReflowFlowStage final :
		public scheduler::PipelineStage {
	public:
		using this_type = ReflowFlowStage;

	public:
		ReflowFlowStage(
			cref<scheduler::StageIdentifier> identifier_,
			pipeline_handle_type pipeline_
		);

		~ReflowFlowStage() override;

	public:
		void staticDispatch(cref<scheduler::StaticStageDispatcher> dispatcher_) override;

		void dynamicDispatch(cref<scheduler::DynamicStageDispatcher> dispatcher_) override;

		[[nodiscard]] scheduler::graph::StageDecl decl() const noexcept override;
	};
}
