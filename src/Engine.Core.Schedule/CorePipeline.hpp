#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Scheduler;
import Engine.Scheduler.Runtime;
#endif

namespace hg::engine::core::schedule {
	class CorePipeline final :
		public scheduler::StagePipeline {
	public:
		using this_type = CorePipeline;

		using StageIdentifier = ::hg::engine::scheduler::StageIdentifier;

		/**/

		static const inline StageIdentifier TickBegin = "::Core::TickBegin";
		static const inline StageIdentifier TickEnd = "::Core::TickEnd";
		static const inline StageIdentifier Teardown = "::Core::Teardown";

	public:
		CorePipeline();

		~CorePipeline() override;

	private:
		Array<Opt<ref<const ::hg::engine::scheduler::Stage>>, 3> _stages;

	public:
		void mount(ref<scheduler::StageRegister> register_) override;

		void dismount(ref<scheduler::StageRegister> register_) override;
	};
}
