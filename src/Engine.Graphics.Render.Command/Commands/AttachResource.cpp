#include "AttachResource.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg::engine::render::cmd;
using namespace hg;

AttachResourceRCmd::AttachResourceRCmd() noexcept :
    RenderCommand(),
    _attached() {}



smr<ClassMetaBase> AttachResourceRCmd::attached() const noexcept {
    return _attached;
}
