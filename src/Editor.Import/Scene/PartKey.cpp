#include "PartKey.hpp"

import Engine.Common;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	String segmentOf(ref<const String> name_, const u32 index_, const bool repeated_);

	Vector<String> nodeSegments(ref<const NeutralScene> s_);

	String nodePath(ref<const NeutralScene> s_, ref<const Vector<String>> segments_, const u32 node_);

	template <typename Element_>
	String ownPath(ref<const Vector<Element_>> list_, const u32 index_);

	template <typename Element_>
	void keysOwn(ref<Vector<PartKey>> out_, ref<const Vector<Element_>> list_, const StringView prefix_);

	template <typename Element_>
	void keysByNode(
		ref<Vector<PartKey>> out_,
		ref<const NeutralScene> s_,
		ref<const Vector<Element_>> list_,
		const StringView prefix_,
		const std::span<const u32> nodeOfPart_
	);
}

Vector<PartKey> hg::editor::import::makePartKeys(
	const PartKind kind_,
	ref<const NeutralScene> scene_,
	const std::span<const u32> nodeOfPart_
) {
	auto keys = Vector<PartKey> {};
	switch (kind_) {
		case PartKind::eMesh: keysByNode(keys, scene_, scene_.meshes, "mesh:", nodeOfPart_); break;
		case PartKind::eSkin: keysByNode(keys, scene_, scene_.skins, "skin:", nodeOfPart_); break;
		case PartKind::eMaterial: keysOwn(keys, scene_.materials, "material:"); break;
		case PartKind::eImage: keysOwn(keys, scene_.images, "image:"); break;
		case PartKind::eAnimation: keysOwn(keys, scene_.animations, "animation:"); break;
		case PartKind::eNode: {
			const auto segments = nodeSegments(scene_);
			for (u32 i = 0; i < scene_.nodes.size(); ++i) {
				keys.push_back("node:" + nodePath(scene_, segments, i));
			}
			break;
		}
	}
	return keys;
}

/**/

namespace {
	// a name starting with '#' is escaped to `##...`, so generated segments (`#<index>`, `#merged`) never collide with real names
	String segmentOf(ref<const String> name_, const u32 index_, const bool repeated_) {
		if (name_.empty() || repeated_) {
			return std::format("#{}", index_);
		}
		return name_.starts_with('#') ? "#" + name_ : name_;
	}

	/** Segment of every node, built with one pass over the siblings of each parent. */
	Vector<String> nodeSegments(ref<const NeutralScene> s_) {
		auto children = DenseMap<u32, Vector<u32>> {};
		for (u32 c = 0; c < s_.nodes.size(); ++c) {
			children[s_.nodes[c].parent].push_back(c);
		}
		auto segments = Vector<String>(s_.nodes.size());
		for (const auto& [parent, siblings] : children) {
			auto counts = DenseMap<String, u32> {};
			for (const auto c : siblings) {
				++counts[s_.nodes[c].name];
			}
			for (u32 i = 0; i < siblings.size(); ++i) {
				const auto& name = s_.nodes[siblings[i]].name;
				segments[siblings[i]] = segmentOf(name, i, counts[name] > 1u);
			}
		}
		return segments;
	}

	String nodePath(ref<const NeutralScene> s_, ref<const Vector<String>> segments_, const u32 node_) {

		auto chain = Vector<u32> {};
		auto n = node_;
		// the bound stops a parent cycle from file data
		while (n != noParent && n < s_.nodes.size() && chain.size() <= s_.nodes.size()) {
			chain.push_back(n);
			n = s_.nodes[n].parent;
		}

		auto path = String {};
		for (const auto at : chain | std::views::reverse) {
			path += '/';
			path += segments_[at];
		}
		return path.empty() ? String { "/" } : path;
	}

	template <typename Element_>
	String ownPath(ref<const Vector<Element_>> list_, const u32 index_) {
		const auto& name = list_[index_].name;
		const auto repeated = std::ranges::count(list_, name, &Element_::name) > 1;
		return "/" + segmentOf(name, index_, repeated);
	}

	template <typename Element_>
	void keysOwn(ref<Vector<PartKey>> out_, ref<const Vector<Element_>> list_, const StringView prefix_) {
		for (u32 i = 0; i < list_.size(); ++i) {
			out_.push_back(String { prefix_ } + ownPath(list_, i));
		}
	}

	// a part without a node keys as `kind:#/name`, so it never collides with a root node of the same name
	template <typename Element_>
	void keysByNode(
		ref<Vector<PartKey>> out_,
		ref<const NeutralScene> s_,
		ref<const Vector<Element_>> list_,
		const StringView prefix_,
		const std::span<const u32> nodeOfPart_
	) {
		const auto segments = nodeSegments(s_);
		for (u32 i = 0; i < list_.size(); ++i) {
			const auto node = i < nodeOfPart_.size() ? nodeOfPart_[i] : noIndex;
			out_.push_back(String { prefix_ } + (node < s_.nodes.size() ? nodePath(s_, segments, node) : "#" + ownPath(list_, i)));
		}
	}
}
