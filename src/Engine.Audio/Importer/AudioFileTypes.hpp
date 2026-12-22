#pragma once
#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Resource;
#endif

namespace hg::engine::audio {
    namespace AudioFileType {
        extern const res::FileTypeId Aac;
        extern const res::FileTypeId Flac;
        extern const res::FileTypeId M4a;
        extern const res::FileTypeId Mp3;
        extern const res::FileTypeId Ogg;
        extern const res::FileTypeId Opus;
        extern const res::FileTypeId Raw;
        extern const res::FileTypeId Wav;
    }
}
