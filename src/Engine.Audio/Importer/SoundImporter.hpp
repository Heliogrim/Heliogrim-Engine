#pragma once

#include "SoundImporterDescriptor.hpp"
#include "SoundImportType.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Resource;
#endif

namespace hg::engine::audio {
    class SoundImporter :
        public res::Importer<SoundImportType, SoundImporterDescriptor> {
    public:
        using base_type = Importer<SoundImportType, SoundImporterDescriptor>;

        using value_type = SoundImporter;
        using reference_type = ref<value_type>;
        using const_reference_type = cref<value_type>;

        using base_type::descriptor_type;
        using base_type::import_result_type;

    protected:
        /**
         * Default constructor
         */
        SoundImporter() noexcept = default;

    public:
        /**
         * Destructor
         */
        ~SoundImporter() noexcept override = default;
    };
}
