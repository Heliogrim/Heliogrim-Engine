#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::cmd {
	/** Resets `count` queries from `first` in-stream; outside rendering only. */
	class ResetTimestampsRCmd final :
		public RenderCommand {
	public:
		ResetTimestampsRCmd(const _::VkQueryPool pool_, const u32 first_, const u32 count_) noexcept :
			pool(pool_),
			first(first_),
			count(count_) {}

	public:
		_::VkQueryPool pool;
		u32 first;
		u32 count;
	};

	/** Writes the timestamp of `stage` into query `index`. */
	class WriteTimestampRCmd final :
		public RenderCommand {
	public:
		WriteTimestampRCmd(const _::VkQueryPool pool_, const u32 index_, const vk::PipelineStageFlagBits2 stage_) noexcept :
			pool(pool_),
			index(index_),
			stage(stage_) {}

	public:
		_::VkQueryPool pool;
		u32 index;
		vk::PipelineStageFlagBits2 stage;
	};
}
