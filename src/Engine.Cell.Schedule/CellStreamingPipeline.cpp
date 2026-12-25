module Engine.Cell.Schedule;

import Engine.Common;

using namespace hg::engine::cell::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

CellStreamingPipeline::CellStreamingPipeline() :
	StagePipeline(identifier_type::from("::Core::CellStreamingPipeline")) {}

CellStreamingPipeline::~CellStreamingPipeline() = default;

void CellStreamingPipeline::mount(ref<StageRegister> register_) {
	_stages = {
		register_.registerStage(make_uptr<CellStreamingStage>(CellStreaming, this))
	};
}

void CellStreamingPipeline::dismount(ref<StageRegister> register_) {
	for (auto& stage : std::ranges::views::reverse(_stages)) {
		if (stage != None) {
			register_.removeStage(std::exchange(stage, None).value());
		}
	}
}
