#pragma once
#include "TextureFactory.hpp"

namespace hg::engine::graphics {
    class VkTextureFactory final :
        public TextureFactory {
    public:
        static ptr<TextureFactory> make(cref<sptr<Device>> device_);

    private:
        VkTextureFactory(cref<sptr<Device>> device_);

        ~VkTextureFactory() noexcept override;

    public:
        [[nodiscard]] Texture build(
            const TextureBuildPayload& payload_
        ) const override;

        Texture& buildView(
            Texture& texture_,
            TextureViewBuildOptions options_ = {}
        ) const override;

        ref<TextureView> buildView(
            ref<TextureView> texture_,
            TextureViewBuildOptions options_
        ) const override;

        ref<SparseTexture> buildView(
            ref<SparseTexture> texture_,
            TextureViewBuildOptions options_
        ) const override;

        ref<SparseTextureView> buildView(
            ref<SparseTextureView> texture_,
            TextureViewBuildOptions options_
        ) const override;

        [[nodiscard]] ptr<SparseTexture> buildVirtual(
            const SparseTextureBuildPayload& payload_
        ) const override;
    };
}
