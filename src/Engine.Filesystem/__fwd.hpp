#pragma once

namespace hg::engine::fs {
    class Path;
    class Url;
}

namespace hg::fs {
    using Path = ::hg::engine::fs::Path;
    using Url = ::hg::engine::fs::Url;
}
