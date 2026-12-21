#pragma once

#include "PassContext.hpp"

namespace hg::engine::render::graph {
	/** Records one pass into `PassContext::commands()`. Replaces `SubPass` for v2. */
	class PassBody {
	public:
		virtual ~PassBody() = default;

	public:
		virtual void record(ref<PassContext> context_) = 0;
	};
}
