#include "CommandLabelSink.hpp"

#include "../Command/CommandBuffer.hpp"

using namespace hg::engine::graphics;
using namespace hg;

namespace {
	// shortcut: process-global pointers assume one Application/instance, upgrade when several instances coexist.
	PFN_vkCmdBeginDebugUtilsLabelEXT beginFn = nullptr;
	PFN_vkCmdEndDebugUtilsLabelEXT endFn = nullptr;
}

void CommandLabelSink::bind(ptr<void> instance_) noexcept {
	beginFn = reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(vkGetInstanceProcAddr(static_cast<VkInstance>(instance_), "vkCmdBeginDebugUtilsLabelEXT"));
	endFn = reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(vkGetInstanceProcAddr(static_cast<VkInstance>(instance_), "vkCmdEndDebugUtilsLabelEXT"));
}

CommandLabelSink::CommandLabelSink(ref<CommandBuffer> cmd_) noexcept :
	_cmd(cmd_) {}

void CommandLabelSink::beginLabel(ref<const obs::SpanSite> site_) noexcept {
	const VkDebugUtilsLabelEXT label {
		VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT, nullptr, site_.name, { 0.f, 0.f, 0.f, 0.f }
	};
	if (beginFn) beginFn(_cmd.vkCommandBuffer(), &label);
}

void CommandLabelSink::endLabel() noexcept {
	if (endFn) endFn(_cmd.vkCommandBuffer());
}
