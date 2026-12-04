#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::graphics {
    class StorageBufferView;
    class UniformBufferView;
    class Buffer;
    class SparseBuffer;
    class SparseBufferView;
    class Texture;
    class TextureView;
    class SparseTexture;
    class SparseTextureView;
    class TextureLikeObject;
    class TextureSampler;
}

namespace hg::driver::vk {
    class VkBindingWriter {
    public:
        using index_type = u32;

    public:
        VkBindingWriter(cref<::vk::DescriptorSet> vkSet_);

    private:
        ::vk::DescriptorSet _vkSet;

        bool _addressPatched;
        Vector<::vk::DescriptorBufferInfo> _descriptorBufferInfos;
        Vector<::vk::DescriptorImageInfo> _descriptorImageInfos;
        Vector<::vk::DescriptorImageInfo> _descriptorSamplerInfos;
        Vector<::vk::WriteDescriptorSet> _writes;

    private:
        ptrdiff_t emplaceBufferInfo(mref<::vk::DescriptorBufferInfo> info_);

        ptrdiff_t emplaceImageInfo(mref<::vk::DescriptorImageInfo> info_);

        ptrdiff_t emplaceSamplerInfo(mref<::vk::DescriptorImageInfo> info_);

        void patchInfoAddress();

    public:
        void update(cref<::vk::Device> device_);

        void reset(cref<::vk::DescriptorSet> nextVkSet_);

    public:
        void storeUniform(index_type idx_, cref<engine::graphics::Buffer> buffer_);

        void storeUniform(index_type idx_, cref<engine::graphics::SparseBuffer> buffer_);

        void storeUniform(index_type idx_, cref<engine::graphics::SparseBufferView> view_);

        void storeUniform(index_type idx_, nmpt<const engine::graphics::UniformBufferView> view_);

    public:
        void storeStorage(index_type idx_, cref<engine::graphics::Buffer> buffer_);

        void storeStorage(index_type idx_, cref<engine::graphics::SparseBuffer> buffer_);

        void storeStorage(index_type idx_, cref<engine::graphics::SparseBufferView> view_);

        void storeStorage(index_type idx_, nmpt<const engine::graphics::StorageBufferView> view_);

    public:
        void storeTexture(index_type idx_, nmpt<const engine::graphics::TextureLikeObject> texture_);

        void storeTextureSampler(index_type idx_, nmpt<const engine::graphics::TextureSampler> sampler_);

    public:
        void store(index_type idx_, cref<engine::graphics::Texture> texture_, cref<::vk::Sampler> sampler_);

        void storeAs(
            index_type idx_,
            cref<engine::graphics::Texture> texture_,
            cref<::vk::Sampler> sampler_,
            cref<::vk::ImageLayout> layout_
        );

    public:
        void store(index_type idx_, const ptr<const engine::graphics::SparseTexture> texture_, cref<::vk::Sampler> sampler_);

        void storeAs(
            index_type idx_,
            const ptr<const engine::graphics::SparseTexture> texture_,
            cref<::vk::Sampler> sampler_,
            cref<::vk::ImageLayout> layout_
        );

        void store(index_type idx_, const ptr<const engine::graphics::SparseTextureView> texture_, cref<::vk::Sampler> sampler_);
    };
}
