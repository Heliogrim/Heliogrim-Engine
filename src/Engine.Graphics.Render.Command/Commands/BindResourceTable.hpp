#pragma once

#include "../RenderCommand.hpp"
#include "../Resource/ResourceTable.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
    class BindResourceTableRCmd :
        public RenderCommand {
    public:
        using this_type = BindResourceTableRCmd;

    public:
        BindResourceTableRCmd(mref<smr<const ResourceTable>> table_) noexcept :
            RenderCommand(),
            _table(std::move(table_)) {}

        ~BindResourceTableRCmd() noexcept = default;

    private:
    public:
        smr<const ResourceTable> _table;

    };
}
