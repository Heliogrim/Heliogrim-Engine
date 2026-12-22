module;

module Engine.Resource;

import Engine.Common;

using namespace hg::engine::resource;
using namespace hg;

namespace {
    std::atomic_uint64_t contentSerialCounter { 0uLL };
}

u64 hg::engine::resource::nextContentSerial() noexcept {
    const auto next = contentSerialCounter.fetch_add(1uLL, std::memory_order_relaxed) + 1uLL;
    assertd(next < contentSerialLimit);
    return next;
}
