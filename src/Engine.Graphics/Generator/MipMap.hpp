#pragma once

#include "../Command/CommandQueue.hpp"
#include "../Device/Device.hpp"
#include "../Texture/Texture.hpp"

namespace hg::engine::graphics::generator {
    class MipMapGenerator {
    public:
        MipMapGenerator() = default;

        ~MipMapGenerator() noexcept = default;

        /**
         * Generates
         *
         * @param [in,out] texture_ The texture.
         * @param 		   device_ The device.
         * @param [in]	   queue_ The queue.
         */
        void generate(IN OUT Texture& texture_, cref<sptr<Device>> device_, IN CommandQueue& queue_);

        /**
         * Calculates the mip level
         *
         * @param  extent_ The extent.
         *
         * @returns The calculated mip level.
         */
        [[nodiscard]] u32 calcMipLevel(const u32 extent_) const noexcept;

    private:
    };
}
