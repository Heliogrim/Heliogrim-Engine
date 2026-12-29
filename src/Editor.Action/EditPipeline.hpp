#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
#endif

namespace hg::editor {
	class EditPipeline final :
		public engine::scheduler::StagePipeline {
	public:
		using this_type = EditPipeline;

		using StageIdentifier = engine::scheduler::StageIdentifier;

		/**/

		static const inline StageIdentifier Edit = "::Editor::Edit";

	public:
		EditPipeline();

		~EditPipeline() override;

	private:
		Opt<ref<const engine::scheduler::Stage>> _stage;

	public:
		void mount(ref<engine::scheduler::StageRegister> register_) override;

		void dismount(ref<engine::scheduler::StageRegister> register_) override;
	};
}
