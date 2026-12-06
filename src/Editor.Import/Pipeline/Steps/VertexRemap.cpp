#include "VertexRemap.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	void remapStream(ref<Stream> stream_, ref<const Vector<u32>> source_);
}

void hg::editor::import::remapVertices(ref<Mesh::Primitive> p_, ref<const Vector<u32>> source_, mref<Vector<u32>> indices_) {
	for (auto& [attribute, stream] : p_.streams) {
		remapStream(stream, source_);
	}
	for (auto& morph : p_.morphs) {
		for (auto& [attribute, stream] : morph.streams) {
			remapStream(stream, source_);
		}
	}
	p_.indices = std::move(indices_);
}

void hg::editor::import::dropMorphShading(ref<Mesh::Primitive> p_) {
	// shortcut: dropped on recompute, regenerate when morphs are written (W49.5)
	for (auto& morph : p_.morphs) {
		morph.streams.erase(Attribute::eNormal);
		morph.streams.erase(Attribute::eTangent);
	}
}

/**/

namespace {
	void remapStream(ref<Stream> stream_, ref<const Vector<u32>> source_) {
		std::visit(
			[&](auto& data_) {
				auto out = std::decay_t<decltype(data_)> {};
				const auto n = static_cast<std::size_t>(stream_.components);
				out.reserve(source_.size() * n);
				for (const auto v : source_) {
					const auto from = data_.begin() + static_cast<std::ptrdiff_t>(v * n);
					out.insert(out.end(), from, from + static_cast<std::ptrdiff_t>(n));
				}
				data_ = std::move(out);
			},
			stream_.data
		);
	}
}
