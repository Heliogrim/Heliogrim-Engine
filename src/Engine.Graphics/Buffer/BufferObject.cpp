#include "BufferObject.hpp"

import Engine.Resource;

using namespace hg::engine::graphics;
using namespace hg;

void BufferObject::stamp() noexcept {
    _generation = engine::resource::nextContentSerial();
}
