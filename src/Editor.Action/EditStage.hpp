#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
#endif

namespace hg::editor {
	/**
	 * Applies the waiting edits of the editor, after the teardown stage and before any other stage uses the actors.
	 */
	class EditStage final :
		public engine::scheduler::PipelineStage {
	public:
		using this_type = EditStage;

	public:
		EditStage(mref<identifier_type> identifier_, pipeline_handle_type pipeline_);

		~EditStage() noexcept override;

	public:
		void staticDispatch(ref<const engine::scheduler::StaticStageDispatcher> dispatcher_) override;

		void dynamicDispatch(ref<const engine::scheduler::DynamicStageDispatcher> dispatcher_) override;

		[[nodiscard]] engine::scheduler::graph::StageDecl decl() const noexcept override;
	};
}
