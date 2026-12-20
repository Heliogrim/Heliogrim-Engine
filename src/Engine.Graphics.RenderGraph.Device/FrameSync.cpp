#include <Engine.Graphics/vkinc.hpp>

/**/

#include "FrameSync.hpp"

import Engine.Asserts;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

void FrameSync::waitInfos(ref<Vector<vk::SemaphoreSubmitInfo>> out_) const {
	::hg::assertd(waitStages.empty() || waitStages.size() == waits.size());
	out_.clear();
	for (auto at = 0uz; at < waits.size(); ++at) {
		out_.emplace_back(waits[at], 0uLL, waitStages.empty() ? vk::PipelineStageFlagBits2::eColorAttachmentOutput : waitStages[at]);
	}
}

void FrameSync::signalInfos(ref<Vector<vk::SemaphoreSubmitInfo>> out_, Opt<vk::SemaphoreSubmitInfo> head_) const {
	out_.clear();
	if (head_.has_value()) {
		out_.push_back(*head_);
	}

	for (const auto semaphore : signals) {
		out_.emplace_back(semaphore, 0uLL, vk::PipelineStageFlagBits2::eAllCommands);
	}
}

void FrameSync::submit(ref<const vk::Queue> queue_) const {
	auto waitInfos = Vector<vk::SemaphoreSubmitInfo> {}, signalInfos = Vector<vk::SemaphoreSubmitInfo> {};
	this->waitInfos(waitInfos);
	this->signalInfos(signalInfos);
	driver::vk::submit2(queue_, {}, waitInfos, signalInfos);
}
