#pragma once

#include <stddef.h>

#include "RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
    class AllocationError : std::exception {};

    class RenderCommandAllocatorBase {
    public:
        using this_type = RenderCommandAllocatorBase;

        using size_type = size_t;
        using difference_type = ptrdiff_t;

    protected:
        constexpr RenderCommandAllocatorBase() noexcept = default;

        constexpr RenderCommandAllocatorBase(mref<this_type> other_) noexcept = default;

    public:
        virtual ~RenderCommandAllocatorBase() noexcept = default;

    protected:
        [[nodiscard]] virtual void* allocateUnique(const size_type size_) = 0;

        [[nodiscard]] virtual bool deallocateUnique(mref<void*> memory_) = 0;

    public:
        template <typename CommandType_, typename... Args_> requires
            IsRenderCommand<CommandType_> &&
            std::is_constructible_v<CommandType_, Args_...>
        [[nodiscard]] tl::expected<const ptr<CommandType_>, AllocationError> allocateCommand(
            Args_&&... args_
        ) {
            if (const auto ar = allocateUnique(sizeof(CommandType_))) {
                auto* const cmd = new(ar)CommandType_(std::forward<Args_>(args_)...);
                cmd->kind = static_cast<u8>(indexOf<CommandType_, CommandSet>);
                return cmd;
            }
            return tl::make_unexpected(AllocationError {});
        }

        /** Command with `extra_` trailing bytes in the same allocation, zero-initialised by nobody: the caller fills them. */
        template <typename CommandType_, typename... Args_> requires
            IsRenderCommand<CommandType_> &&
            std::is_constructible_v<CommandType_, Args_...>
        [[nodiscard]] tl::expected<const ptr<CommandType_>, AllocationError> allocateCommandExtra(
            const size_type extra_,
            Args_&&... args_
        ) {
            if (const auto ar = allocateUnique(sizeof(CommandType_) + extra_)) {
                auto* const cmd = new(ar)CommandType_(std::forward<Args_>(args_)...);
                cmd->kind = static_cast<u8>(indexOf<CommandType_, CommandSet>);
                return cmd;
            }
            return tl::make_unexpected(AllocationError {});
        }

        template <typename CommandType_> requires
            IsRenderCommand<std::remove_cvref_t<CommandType_>> &&
            (std::is_move_constructible_v<std::remove_cvref_t<CommandType_>>)
        [[nodiscard]] tl::expected<const ptr<std::remove_cvref_t<CommandType_>>, AllocationError> allocateCommand(
            CommandType_&& command_
        ) {
            const auto ar = allocateUnique(sizeof(CommandType_));
            if (ar) {
                using type = std::remove_cvref_t<CommandType_>;
                auto* const cmd = new(ar)type(std::forward<CommandType_>(command_));
                cmd->kind = static_cast<u8>(indexOf<type, CommandSet>);
                return cmd;
            }
            return tl::make_unexpected(AllocationError {});
        }
    };
}
