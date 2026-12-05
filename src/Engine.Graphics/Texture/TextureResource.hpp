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
     */
    [[nodiscard]] smr<TextureResource> make_cow_texture_resource(
        sptr<resource::RetireSink> sink_,
        ptr<TextureLikeObject> view_
    );
}
