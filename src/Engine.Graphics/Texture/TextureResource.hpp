#pragma once

#include <Engine.Graphics/Texture/TextureLikeObject.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Resource;
#endif

namespace hg::engine::graphics {
    typedef resource::Resource<mpt<TextureLikeObject>> TextureResource;

    /**
     * @details The resource owns the view: the retire queue deletes it (and its pointer cell) once the GPU is done.
     * @note Header-only on purpose (no TextureResource.cpp exists); the free function is captureless.
     */
    [[nodiscard]] inline smr<TextureResource> make_cow_texture_resource(
        sptr<resource::RetireSink> sink_,
        ptr<TextureLikeObject> view_
    ) {
        using derived_type = resource::CopyOnWriteResource<TextureResource::value_type>;
        return make_smr<TextureResource, derived_type>(
            new derived_type(
                ::std::move(sink_),
                new TextureResource::value_type(view_),
                [](ptr<TextureResource::value_type> value_) {
                    delete value_->get();
                    delete value_;
                }
            )
        );
    }
}
