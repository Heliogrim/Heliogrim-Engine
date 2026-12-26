module Engine.Audio.Schedule;

import Engine.Common;

using namespace hg::engine::audio::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

AudioPipeline::AudioPipeline() :
	StagePipeline(identifier_type::from("::Core::AudioPipeline")) {}

AudioPipeline::~AudioPipeline() = default;

void AudioPipeline::mount(ref<StageRegister> register_) {
	_stages = {
		register_.registerStage(make_uptr<AudioPublishStage>(AudioPublish, this))
	};
}

void AudioPipeline::dismount(ref<StageRegister> register_) {
	for (auto& stage : std::ranges::views::reverse(_stages)) {
		if (stage != None) {
			register_.removeStage(std::exchange(stage, None).value());
		}
	}
}
