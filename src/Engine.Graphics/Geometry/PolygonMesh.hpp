#pragma once

#include "Mesh.hpp"
#include "../Buffer/SparseBufferView.hpp"

namespace hg::engine::graphics {
    class PolygonMesh :
        public Mesh {
    public:
        using vertex_buffer_type = uptr<SparseBufferView>;
        using index_buffer_type = uptr<SparseBufferView>;

    public:
        constexpr PolygonMesh() noexcept = default;

        PolygonMesh(mref<vertex_buffer_type> vertices_, mref<index_buffer_type> indices_) noexcept;

        ~PolygonMesh();

    protected:
        vertex_buffer_type _vertices;

    public:
        [[nodiscard]] cref<vertex_buffer_type> vertices() const noexcept;

        [[nodiscard]] ref<vertex_buffer_type> vertices() noexcept;

    protected:
        index_buffer_type _indices;

    public:
        [[nodiscard]] cref<index_buffer_type> indices() const noexcept;

        [[nodiscard]] ref<index_buffer_type> indices() noexcept;
    };
}
