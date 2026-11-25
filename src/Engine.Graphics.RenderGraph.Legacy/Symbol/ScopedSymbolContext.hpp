#pragma once
#include "SymbolContext.hpp"

namespace hg::engine::render::graph::legacy {
    class ScopedSymbolContext :
        public SymbolContext {
    public:
        using SymbolContext::SymbolContext;
    };
}
