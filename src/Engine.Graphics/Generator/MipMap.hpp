#pragma once

#include "../Command/CommandQueue.hpp"
#include "../Device/Device.hpp"
#include "../Texture/Texture.hpp"

namespace hg::engine::graphics::generator {
    class MipMapGenerator {
    public:
        MipMapGenerator() = default;

        ~MipMapGenerator() noexcept = default;

        void generate(IN OUT Texture& texture_, cref<sptr<Device>> device_, IN CommandQueue& queue_);

        [[nodiscard]] u32 calcMipLevel(const u32 extent_) const noexcept;

    private:
    };
}
