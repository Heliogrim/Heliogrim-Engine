#include "Url.hpp"

import Engine.Serialization;

namespace hg::engine::serialization {
    template <>
    void DataLayout<fs::Url>::describe() {

        using namespace ::hg::engine::serialization::layout;

        const auto u8Layout = make_sptr<DataLayout<u8>>();
        u8Layout->reflect().storeType<u8>();
        u8Layout->describe();

        /**/
    }
}
