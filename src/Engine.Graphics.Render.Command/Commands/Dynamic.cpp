#include "Dynamic.hpp"

using namespace hg::engine::render::cmd;
using namespace hg;

#define HG_RCMD_FORWARD(Type_) \
	void Type_::operator()( \
		ptr<RenderCommandTranslator::State> state_, \
		ptr<RenderCommandTranslator> translator_ \
	) const noexcept { \
		translator_->translate(state_, this); \
	}

HG_RCMD_FORWARD(DispatchRCmd)
HG_RCMD_FORWARD(DispatchIndirectRCmd)
HG_RCMD_FORWARD(BeginRenderingRCmd)
HG_RCMD_FORWARD(EndRenderingRCmd)
HG_RCMD_FORWARD(BarrierRCmd)

#undef HG_RCMD_FORWARD
