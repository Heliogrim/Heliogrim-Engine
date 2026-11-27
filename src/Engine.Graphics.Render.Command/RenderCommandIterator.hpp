#pragma once

#include <cassert>

#include "RenderCommand.hpp"
#include "Commands/AttachResource.hpp"
#include "Commands/Begin.hpp"
#include "Commands/BeginAccelerationPass.hpp"
#include "Commands/BeginSubPass.hpp"
#include "Commands/BindIndexBuffer.hpp"
#include "Commands/BindPipeline.hpp"
#include "Commands/BindResourceTable.hpp"
#include "Commands/BindSkeletalMesh.hpp"
#include "Commands/BindStaticMesh.hpp"
#include "Commands/BindStorageBuffer.hpp"
#include "Commands/BindTexture.hpp"
#include "Commands/BindTextureSampler.hpp"
#include "Commands/BindUniformBuffer.hpp"
#include "Commands/BindVertexBuffer.hpp"
#include "Commands/DrawDispatch.hpp"
#include "Commands/DrawDispatchIndirect.hpp"
#include "Commands/DrawMesh.hpp"
#include "Commands/DrawSkeletalMesh.hpp"
#include "Commands/Dynamic.hpp"
#include "Commands/End.hpp"
#include "Commands/EndAccelerationPass.hpp"
#include "Commands/EndSubPass.hpp"
#include "Commands/Lambda.hpp"
#include "Commands/NextSubpass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
    class RenderCommandIterator {
    public:
        using this_type = RenderCommandIterator;

        using iterator_concept = std::forward_iterator_tag;
        using iterator_tag = std::forward_iterator_tag;

        using size_type = size_t;
        using difference_type = ptrdiff_t;

        using pointer = ptr<RenderCommand>;
        using reference = ref<RenderCommand>;
        using const_reference = cref<RenderCommand>;

    public:
        constexpr RenderCommandIterator() noexcept :
            _iter(nullptr) {}

        constexpr RenderCommandIterator(const ptr<RenderCommand> iter_) :
            _iter(iter_) {}

        constexpr RenderCommandIterator(mref<this_type> other_) noexcept = default;

        constexpr RenderCommandIterator(cref<this_type> other_) noexcept = default;

        constexpr ~RenderCommandIterator() noexcept = default;

    public:
        ref<this_type> operator=(mref<this_type> other_) noexcept = default;

        ref<this_type> operator=(cref<this_type> other_) noexcept = default;

    private:
        nmpt<RenderCommand> _iter;

    public:
        [[nodiscard]] constexpr bool hasNext() const noexcept {
            return _iter->next != nullptr;
        }

        [[nodiscard]] constexpr bool valid() const noexcept {
            return _iter != nullptr;
        }

    public:
        [[nodiscard]] reference operator*() noexcept {
            return *_iter;
        }

        [[nodiscard]] pointer operator->() noexcept {
            return _iter.get();
        }

    public:
        ref<this_type> operator++() noexcept {
            _iter = _iter->next;
            return *this;
        }

        this_type operator++(int) noexcept {
            const auto tmp { *this };
            ++*this;
            return tmp;
        }

        ref<this_type> operator+=(size_type distance_) noexcept {
            while (distance_--) {
                _iter = _iter->next;
            }
            return *this;
        }

        this_type operator+(const size_type distance_) const noexcept {
            auto tmp { *this };
            tmp += distance_;
            return tmp;
        }

        this_type operator[](const size_type distance_) const noexcept {
            return (*this) + distance_;
        }

    public:
        [[nodiscard]] bool operator==(cref<this_type> other_) const noexcept {
            return _iter == other_._iter;
        }

        [[nodiscard]] bool operator!=(cref<this_type> other_) const noexcept {
            return _iter != other_._iter;
        }
    };

    /** Dispatches on `kind` without virtual calls; a fixed switch, so the jump table survives large callbacks. */
    template <typename Fn_>
    decltype(auto) visit(const RenderCommand& cmd_, Fn_&& fn_) {
        static_assert(CommandSet::size <= 32uz);
        assert(cmd_.kind < CommandSet::size);
#define HG_RCMD_CASE(I) \
    case I: \
        if constexpr (I < CommandSet::size) { \
            return std::forward<Fn_>(fn_)(static_cast<const CommandSet::at<(I < CommandSet::size ? I : 0)>&>(cmd_)); \
        } \
        std::unreachable();
        switch (cmd_.kind) {
            HG_RCMD_CASE(0)
            HG_RCMD_CASE(1)
            HG_RCMD_CASE(2)
            HG_RCMD_CASE(3)
            HG_RCMD_CASE(4)
            HG_RCMD_CASE(5)
            HG_RCMD_CASE(6)
            HG_RCMD_CASE(7)
            HG_RCMD_CASE(8)
            HG_RCMD_CASE(9)
            HG_RCMD_CASE(10)
            HG_RCMD_CASE(11)
            HG_RCMD_CASE(12)
            HG_RCMD_CASE(13)
            HG_RCMD_CASE(14)
            HG_RCMD_CASE(15)
            HG_RCMD_CASE(16)
            HG_RCMD_CASE(17)
            HG_RCMD_CASE(18)
            HG_RCMD_CASE(19)
            HG_RCMD_CASE(20)
            HG_RCMD_CASE(21)
            HG_RCMD_CASE(22)
            HG_RCMD_CASE(23)
            HG_RCMD_CASE(24)
            HG_RCMD_CASE(25)
            HG_RCMD_CASE(26)
            HG_RCMD_CASE(27)
            HG_RCMD_CASE(28)
            HG_RCMD_CASE(29)
            HG_RCMD_CASE(30)
            HG_RCMD_CASE(31)
            default: std::unreachable();
        }
#undef HG_RCMD_CASE
    }
}
