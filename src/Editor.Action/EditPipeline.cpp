#include "EditPipeline.hpp"

#include "EditStage.hpp"

import Engine.Common;
import Engine.Scheduler;
import std;

using namespace hg::editor;
using namespace hg::engine::scheduler;
using namespace hg;

EditPipeline::EditPipeline() :
	StagePipeline(identifier_type::from("::Editor::EditPipeline")) {}

EditPipeline::~EditPipeline() = default;

void EditPipeline::mount(ref<StageRegister> register_) {
	_stage = register_.registerStage(make_uptr<EditStage>(PipelineStage::identifier_type::from(Edit), this));
}

void EditPipeline::dismount(ref<StageRegister> register_) {
	if (_stage != None) {
		register_.removeStage(std::exchange(_stage, None).value());
	}
}
