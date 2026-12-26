module Engine.Audio.Schedule;

import Engine.Audio;
import Engine.Audio.Runtime;
import Engine.Observability;
import Engine.Scene.Schedule;

using namespace hg::engine::audio::schedule;
using namespace hg::engine::scheduler;
using namespace hg;

AudioPublishStage::AudioPublishStage(
	ref<const StageIdentifier> identifier_,
	const pipeline_handle_type pipeline_
) :
	PipelineStage(identifier_type::from(identifier_), pipeline_) {}

AudioPublishStage::~AudioPublishStage() = default;

void AudioPublishStage::staticDispatch(ref<const scheduler::StaticStageDispatcher> dispatcher_) {
	dispatcher_.enqueue(
		task::make_repetitive_task(
			[]() {
				obs::CoarseSpan<"Audio.AudioPublish"> span {};
				if (auto audio = engine::Audio::get(); audio != None) {
					audio->output().frame();
				}
				return true;
			}
		)
	);
}

void AudioPublishStage::dynamicDispatch(ref<const scheduler::DynamicStageDispatcher> dispatcher_) {}

graph::StageDecl AudioPublishStage::decl() const noexcept {
	static const string_view after[] = { engine::scene::schedule::ScenePipeline::SceneUpdatePostPhysics };
	return { .name = AudioPipeline::AudioPublish, .reads = {}, .writes = {}, .after = after, .before = {} };
}
