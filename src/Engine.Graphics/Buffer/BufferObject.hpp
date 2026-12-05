#pragma once

#include <Engine.Common/__macro.hpp>

#include "BufferLikeObject.hpp"

namespace hg::engine::graphics {
    class macro_novtable BufferObject :
        public InheritMeta<BufferObject, BufferLikeObject> {
    public:
        using this_type = BufferObject;

    public:
        constexpr BufferObject() noexcept = default;

        constexpr ~BufferObject() noexcept override = default;

    protected:
        /** Carries the generation of `other_`, like the rest of a moved-from buffer's state. */
        constexpr BufferObject(mref<this_type> other_) noexcept :
            _generation(other_._generation) {}

        /** Takes the generation of `other_`. */
        constexpr ref<this_type> operator=(mref<this_type> other_) noexcept {
            _generation = other_._generation;
            return *this;
        }

        /** Exchanges generations with `other_`, for swap-based move assignment. */
        constexpr void swapGeneration(ref<this_type> other_) noexcept {
            std::swap(_generation, other_._generation);
        }

    private:
        u64 _generation = 0uLL;

    public:
        /**
         * Content serial of the current allocation; 0 until stamped.
         */
        [[nodiscard]] u64 generation() const noexcept {
            return _generation;
        }

        /**
         * Draw a fresh generation; call whenever the backing VkBuffer is (re)allocated.
         */
        void stamp() noexcept;

    };
}
