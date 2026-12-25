module Engine.Cell.Package;

import Engine.ACS;
import Engine.Assets;
import Engine.Common;
import Engine.Core;
import Engine.Diagnostics;
import Engine.Resource.Archive;
import Engine.Resource.Package;
import Engine.Serialization;
import Engine.Serialization.Structures;
import Engine.Storage.Package;
import std;

using namespace ::hg::engine::cell;
using namespace ::hg::engine;
using namespace ::hg::engine::serialization;
using namespace ::hg::engine::resource;
using namespace ::hg;

namespace {
	[[nodiscard]] ArchiveGuid hashGuid(const std::string_view text_) noexcept;

	/*
	 * A fresh package gets a random header guid; deriving it from the manifest guid keeps rewrites byte-identical.
	 * A package that already holds archives keeps the guid it was persisted with.
	 */
	void stampPackageGuid(ref<ReadWritePackage> package_, const std::string_view text_);

	[[nodiscard]] std::string guidText(const CellManifestGuid guid_);

	[[nodiscard]] std::string cellText(const CellKey key_);

	[[nodiscard]] diag::DiagnosticBuilder malformed(String message_);

	/* shortcut: layout cell headers, manifests and groups are refused; the layout plan has no variable-length fields (LayoutField.hpp:21) and groups wait for W01.7 materialization, replace when W01.7 lands. */
	[[nodiscard]] constexpr bool isStructured(const ArchiveType type_) noexcept {
		return type_ == ArchiveType::eSerializedStructure;
	}

	constexpr auto manifestVersion = 0u;

	/* Version and class tag lead every header and manifest archive; a mismatch fails the read as malformed. */
	[[nodiscard]] bool checkFormat(ref<const StructScopedSlot> record_, const u32 version_, const ArchiveClass class_);

	[[nodiscard]] diag::DiagnosticBuilder refused(String message_);

	/* Checks what both the writer and the reader rely on: the cell total and the hierarchy indices. */
	[[nodiscard]] Opt<String> headerProblem(ref<const CellHeader> header_);

	template <typename Fn_>
	[[nodiscard]] uptr<BufferArchive> save(const ArchiveType type_, Fn_&& fn_);

	/* Loads `fn_(root)` and maps every read problem to one `package-malformed`. */
	template <typename Fn_>
	[[nodiscard]] Result<void, diag::Diagnostics> load(ref<Archive> archive_, const std::string_view what_, Fn_&& fn_);

	void insertArchiveGuid(ref<StructScopedSlot> slot_, const ArchiveGuid& guid_);

	[[nodiscard]] ArchiveGuid getArchiveGuid(ref<const StructScopedSlot> slot_);

	void insertGuids(ref<StructScopedSlot> record_, const StringView name_, const Vector<AssetGuid>& guids_);

	void getGuids(ref<const StructScopedSlot> record_, const StringView name_, ref<Vector<AssetGuid>> out_);

	void upsert(ref<ReadWritePackage> package_, const ArchiveGuid guid_, const ArchiveType type_, uptr<BufferArchive> buffer_, ref<Vector<uptr<BufferArchive>>> keep_);
}

ArchiveGuid cell::headerArchiveGuid(const CellManifestGuid guid_, const CellKey key_) {
	return hashGuid(guidText(guid_) + "/" + cellText(key_) + "/header");
}

ArchiveGuid cell::groupArchiveGuid(const CellManifestGuid guid_, const CellKey key_, const u32 groupId_) {
	return hashGuid(guidText(guid_) + "/" + cellText(key_) + "/g" + std::to_string(groupId_));
}

ArchiveGuid cell::manifestArchiveGuid(const CellManifestGuid guid_) {
	return hashGuid(guidText(guid_) + "/cell-manifest");
}

/**/

namespace {
	struct Splitter {
		std::span<const ActorSplitInput> actors;
		u32 maxActors;
		u32 maxBytes;
		Vector<Vector<u32>> out;

		void run(Vector<u32> indices_) {
			const auto bytes = std::ranges::fold_left(
				indices_ | std::views::transform([&](const u32 idx_) -> u64 { return actors[idx_].bytes; }), 0uLL, std::plus<> {}
			);

			if (indices_.size() <= 1uz || (indices_.size() <= maxActors && bytes <= maxBytes)) {
				std::ranges::sort(indices_);
				out.push_back(::hg::move(indices_));
				return;
			}

			auto lo = actors[indices_.front()].root;
			auto hi = lo;
			for (const auto idx : indices_) {
				const auto& p = actors[idx].root;
				lo = math::compMin<f32>(lo, p);
				hi = math::compMax<f32>(hi, p);
			}

			const auto dx = hi.x - lo.x;
			const auto dy = hi.y - lo.y;
			const auto dz = hi.z - lo.z;
			const auto axis = (dx >= dy && dx >= dz) ? 0 : (dy >= dz ? 1 : 2);

			const auto coord = [&](const u32 idx_) {
				const auto& p = actors[idx_].root;
				return axis == 0 ? p.x : (axis == 1 ? p.y : p.z);
			};
			std::ranges::sort(
				indices_,
				[&](const u32 a_, const u32 b_) {
					const auto ca = coord(a_);
					const auto cb = coord(b_);
					return ca < cb || (ca == cb && a_ < b_);
				}
			);

			const auto mid = indices_.size() / 2uz;
			run(Vector<u32> { indices_.begin(), indices_.begin() + mid });
			run(Vector<u32> { indices_.begin() + mid, indices_.end() });
		}
	};
}

Vector<Vector<u32>> cell::splitGroups(const std::span<const ActorSplitInput> actors_, const u32 groupMaxActors_, const u32 groupMaxBytes_) {
	if (actors_.empty()) {
		return {};
	}

	auto splitter = Splitter { actors_, groupMaxActors_, groupMaxBytes_, {} };
	auto all = Vector<u32> {};
	all.resize(actors_.size());
	std::iota(all.begin(), all.end(), 0u);
	splitter.run(::hg::move(all));
	return ::hg::move(splitter.out);
}

/**/

Result<void, diag::Diagnostics> cell::writeCell(
	ref<ReadWritePackage> package_,
	const CellManifestGuid guid_,
	ref<const CellHeader> header_,
	const std::span<const Vector<nmpt<Actor>>> groups_,
	const std::span<const u32> dirtyGroups_,
	ref<Vector<uptr<BufferArchive>>> keep_,
	const ArchiveType encoding_
) {
	/* Everything is checked and built before the first delta, so a refused write leaves the package untouched. */
	if (not isStructured(encoding_)) {
		return refused("cell headers and groups are only written structured");
	}

	if (not guid_) {
		return refused("cell write needs a manifest guid");
	}

	if (header_.groups.size() != groups_.size()) {
		return refused("cell header and group count differ");
	}

	if (auto problem = headerProblem(header_); problem.has_value()) {
		return refused(::hg::move(*problem));
	}

	for (auto id = 0u; id < header_.groups.size(); ++id) {
		if (header_.groups[id].id != id || not(header_.groups[id].archive == groupArchiveGuid(guid_, header_.key, id))) {
			return refused(std::format("cell group {} does not carry its derived id and archive guid", id));
		}
	}
	auto seen = Vector<bool> {};
	seen.resize(groups_.size());
	for (const auto id : dirtyGroups_) {
		if (id >= groups_.size()) {
			return refused(std::format("dirty group {} is out of range", id));
		}

		if (seen[id]) {
			return refused(std::format("dirty group {} is listed twice", id));
		}

		seen[id] = true;
	}

	auto header = save(
		encoding_,
		[&](mref<StructScopedSlot> root_) {
			root_.insertSlot<u32>("version") << static_cast<u32>(header_.version);
			root_.insertSlot<u32>("class") << static_cast<u32>(ArchiveClass::eCellHeader);
			access::Structure<CellKey>::serialize(header_.key, root_.insertStructSlot("key"));

			/* Each nested slot closes (and writes its size) when its scope ends, so it must end before the next sibling. */
			{
				auto nodes = root_.insertRecordSlot("hierarchy").intoSeq();
				for (const auto& node : header_.hierarchy) {
					auto slot = nodes.addRecordSlot().intoStruct();
					access::Structure<math::Bounding>::serialize(node.bounds, slot.insertStructSlot("bounds"));
					slot.insertSlot<u32>("left") << node.left;
					slot.insertSlot<u32>("right") << node.right;
					slot.insertSlot<u32>("group") << node.group;
				}
			}

			{
				auto groups = root_.insertRecordSlot("groups").intoSeq();
				for (const auto& group : header_.groups) {
					auto slot = groups.addRecordSlot().intoStruct();
					slot.insertSlot<u32>("id") << group.id;
					slot.insertSlot<u32>("actorCount") << group.actorCount;
					slot.insertSlot<u32>("renderInstanceCount") << group.renderInstanceCount;
					slot.insertSlot<u32>("bytes") << group.bytes;
					insertArchiveGuid(slot, group.archive);
				}
			}

			root_.insertSlot<u32>("renderInstanceCount") << header_.renderInstanceCount;
			root_.insertSlot<u32>("unknownData") << (header_.unknownData ? 1u : 0u);

			auto assets = root_.insertStructSlot("assets");
			insertGuids(assets, "render", header_.assets.render);
			insertGuids(assets, "physics", header_.assets.physics);
			insertGuids(assets, "navigation", header_.assets.navigation);
			insertGuids(assets, "other", header_.assets.other);
		}
	);

	const auto serial = engine::SerializationModule::get();
	if (serial == None) {
		return refused("cell write needs the serialization module");
	}

	auto built = Vector<std::pair<u32, uptr<BufferArchive>>> {};
	for (const auto id : dirtyGroups_) {
		auto missing = Opt<type_id> {};
		auto group = save(
			encoding_,
			[&](mref<StructScopedSlot> root_) {
				root_.insertSlot<u32>("class") << static_cast<u32>(ArchiveClass::eActors);

				auto sequence = root_.insertRecordSlot(Symbols::Components).intoSeq();
				for (const auto actor : groups_[id]) {
					const auto typeId = actor->getMetaClass()->typeId();
					auto fnSet = serial->getActorScheme(typeId);
					if (not fnSet.has_value()) {
						missing = typeId;
						return;
					}

					fnSet->serialize(*actor, sequence.addRecordSlot().intoStruct());
				}
			}
		);
		if (missing.has_value()) {
			return refused(std::format("cell group {} holds an actor type without a serialization scheme", id));
		}

		built.emplace_back(id, ::hg::move(group));
	}

	stampPackageGuid(package_, guidText(guid_) + "/" + cellText(header_.key) + "/package");
	upsert(package_, headerArchiveGuid(guid_, header_.key), encoding_, ::hg::move(header), keep_);
	for (auto& [id, group] : built) {
		upsert(package_, header_.groups[id].archive, encoding_, ::hg::move(group), keep_);
	}

	/* shortcut: group ids are contiguous, so stale archives are the ids past the end; upgrade when ids can have gaps. */
	for (auto id = static_cast<u32>(header_.groups.size());; ++id) {
		const auto guid = groupArchiveGuid(guid_, header_.key, id);
		if (not package_.getLinker().get(guid).has_value()) {
			break;
		}

		package_.getLinker().drop(guid);
	}

	return {};
}

Result<CellHeader, diag::Diagnostics> cell::readCellHeader(ref<Archive> archive_) {
	if (not isStructured(archive_.type())) {
		return malformed("cell header is not a structured archive");
	}

	auto header = CellHeader {};
	auto loaded = load(
		archive_, "cell header",
		[&](ref<const RootScopedSlot> root_) {
			const auto record = root_.asStruct();
			if (not checkFormat(record, CellHeader {}.version, ArchiveClass::eCellHeader)) {
				return;
			}

			auto version = 0u;
			record.getSlot<u32>("version") >> version;
			header.version = static_cast<u16>(version);
			access::Structure<CellKey>::hydrate(record.getStructSlot("key"), header.key);

			const auto nodes = record.getRecordSlot("hierarchy").asSeq();
			for (auto idx = 0LL; idx < nodes.getRecordCount(); ++idx) {
				const auto slot = nodes.getRecordSlot(static_cast<u64>(idx)).asStruct();
				auto node = GroupNode {};
				access::Structure<math::Bounding>::hydrate(slot.getStructSlot("bounds"), node.bounds);
				slot.getSlot<u32>("left") >> node.left;
				slot.getSlot<u32>("right") >> node.right;
				slot.getSlot<u32>("group") >> node.group;
				header.hierarchy.push_back(node);
			}

			const auto groups = record.getRecordSlot("groups").asSeq();
			for (auto idx = 0LL; idx < groups.getRecordCount(); ++idx) {
				const auto slot = groups.getRecordSlot(static_cast<u64>(idx)).asStruct();
				auto info = GroupInfo {};
				slot.getSlot<u32>("id") >> info.id;
				slot.getSlot<u32>("actorCount") >> info.actorCount;
				slot.getSlot<u32>("renderInstanceCount") >> info.renderInstanceCount;
				slot.getSlot<u32>("bytes") >> info.bytes;
				info.archive = getArchiveGuid(slot);
				header.groups.push_back(info);
			}

			auto unknown = 0u;
			record.getSlot<u32>("renderInstanceCount") >> header.renderInstanceCount;
			record.getSlot<u32>("unknownData") >> unknown;
			header.unknownData = unknown != 0u;

			const auto assets = record.getStructSlot("assets");
			getGuids(assets, "render", header.assets.render);
			getGuids(assets, "physics", header.assets.physics);
			getGuids(assets, "navigation", header.assets.navigation);
			getGuids(assets, "other", header.assets.other);
		}
	);
	if (not loaded.has_value()) {
		return Unexpected<diag::Diagnostics> { ::hg::move(loaded.error()) };
	}

	if (auto problem = headerProblem(header); problem.has_value()) {
		return malformed(::hg::move(*problem));
	}

	return header;
}

/**/

Result<void, diag::Diagnostics> cell::writeManifest(
	ref<ReadWritePackage> package_,
	ref<const CellManifest> manifest_,
	ref<Vector<uptr<BufferArchive>>> keep_,
	const ArchiveType encoding_
) {
	if (not isStructured(encoding_)) {
		return refused("cell manifests are only written structured");
	}

	if (not manifest_.guid()) {
		return refused("manifest write needs a manifest guid");
	}

	stampPackageGuid(package_, guidText(manifest_.guid()) + "/cell-manifest/package");
	auto buffer = save(
		encoding_,
		[&](mref<StructScopedSlot> root_) {
			root_.insertSlot<u32>("version") << manifestVersion;
			root_.insertSlot<u32>("class") << static_cast<u32>(ArchiveClass::eManifest);
			access::Structure<CellManifest>::serialize(manifest_, ::hg::move(root_));
		}
	);
	upsert(package_, manifestArchiveGuid(manifest_.guid()), encoding_, ::hg::move(buffer), keep_);
	return {};
}

Result<CellManifest, diag::Diagnostics> cell::readManifest(ref<Archive> archive_) {
	if (not isStructured(archive_.type())) {
		return malformed("cell manifest is not a structured archive");
	}

	auto manifest = CellManifest {};
	auto loaded = load(
		archive_, "cell manifest",
		[&](ref<const RootScopedSlot> root_) {
			const auto record = root_.asStruct();
			if (checkFormat(record, manifestVersion, ArchiveClass::eManifest)) {
				access::Structure<CellManifest>::hydrate(record, manifest);
			}
		}
	);
	if (not loaded.has_value()) {
		return Unexpected<diag::Diagnostics> { ::hg::move(loaded.error()) };
	}

	return manifest;
}

/**/

namespace {
	[[nodiscard]] ArchiveGuid hashGuid(const std::string_view text_) noexcept {
		return ArchiveGuid::from(guidFromName(text_));
	}

	void stampPackageGuid(ref<ReadWritePackage> package_, const std::string_view text_) {
		auto& guid = package_.getHeader().guid;
		const auto isNull = std::ranges::all_of(guid, [](const _::byte b_) { return b_ == _::byte {}; });
		if (package_.getLinker().count() != 0uz && not isNull) {
			return;
		}

		guidFromName(text_).hostToNetwork(guid);
	}

	[[nodiscard]] std::string guidText(const CellManifestGuid guid_) {
		return encodeGuid4228(guid_);
	}

	[[nodiscard]] std::string cellText(const CellKey key_) {
		return std::format("{}/{}/{}", key_.coord.x, key_.coord.z, static_cast<u32>(key_.layer));
	}

	[[nodiscard]] diag::DiagnosticBuilder malformed(String message_) {
		return diag::Diagnostic::error(engine::storage::package::codes::sto("package-malformed"), ::hg::move(message_));
	}

	[[nodiscard]] bool checkFormat(ref<const StructScopedSlot> record_, const u32 version_, const ArchiveClass class_) {
		auto version = ~0u;
		auto tag = ~0u;
		if (record_.hasRecordSlot("version") && record_.hasRecordSlot("class")) {
			record_.getSlot<u32>("version") >> version;
			record_.getSlot<u32>("class") >> tag;
		}
		if (version != version_ || tag != static_cast<u32>(class_)) {
			record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "unexpected archive version or class tag");
			return false;
		}

		return true;
	}

	[[nodiscard]] diag::DiagnosticBuilder refused(String message_) {
		return diag::Diagnostic::error(cell::codes::wld("cell-write-refused"), ::hg::move(message_));
	}

	[[nodiscard]] Opt<String> headerProblem(ref<const CellHeader> header_) {
		const auto sum = std::ranges::fold_left(
			header_.groups | std::views::transform(&GroupInfo::renderInstanceCount), 0uLL, std::plus<> {}
		);
		if (sum != header_.renderInstanceCount) {
			return String { "cell header render instance count is not the sum over its groups" };
		}

		for (const auto& node : header_.hierarchy) {
			const auto inRange = [](const u32 index_, const size_t size_) { return index_ == ~0u || index_ < size_; };
			if (not inRange(node.left, header_.hierarchy.size()) || not inRange(node.right, header_.hierarchy.size()) ||
				not inRange(node.group, header_.groups.size())) {
				return String { "cell header hierarchy index out of range" };
			}
		}

		/* At most one parent per node, and every node reachable from a parentless one, rules out cycles. */
		auto parents = Vector<u32> {};
		parents.resize(header_.hierarchy.size());
		for (const auto& node : header_.hierarchy) {
			for (const auto child : { node.left, node.right }) {
				if (child != ~0u && ++parents[child] > 1u) {
					return String { "cell header hierarchy node has two parents" };
				}
			}
		}
		auto open = Vector<u32> {};
		for (auto idx = 0u; idx < header_.hierarchy.size(); ++idx) {
			if (parents[idx] == 0u) {
				open.push_back(idx);
			}
		}
		for (auto head = 0uz; head < open.size(); ++head) {
			const auto& node = header_.hierarchy[open[head]];
			for (const auto child : { node.left, node.right }) {
				if (child != ~0u) {
					open.push_back(child);
				}
			}
		}
		if (open.size() != header_.hierarchy.size()) {
			return String { "cell header hierarchy has a cycle" };
		}

		return {};
	}

	template <typename Fn_>
	[[nodiscard]] uptr<BufferArchive> save(const ArchiveType type_, Fn_&& fn_) {
		auto archive = BufferArchive {};
		{
			auto structured = StructuredArchive { archive };
			fn_(structured.insertRootSlot().intoStruct());
		}

		/* Detach into an owned buffer, the structured archive is gone by now. */
		auto out = make_uptr<BufferArchive>();
		const auto size = static_cast<std::size_t>(archive.totalSize());
		auto bytes = Vector<_::byte> {};
		bytes.resize(size);
		archive.seek(0);
		archive.serializeBytes(bytes.data(), size, ArchiveStreamMode::eLoad);
		out->reserve(size);
		out->serializeBytes(bytes.data(), size, ArchiveStreamMode::eStore);
		out->seek(0);
		out->setType(type_);
		return out;
	}

	template <typename Fn_>
	[[nodiscard]] Result<void, diag::Diagnostics> load(ref<Archive> archive_, const std::string_view what_, Fn_&& fn_) {
		archive_.seek(0);

		auto sink = diag::CollectingSink {};
		auto ctx = LoadContext { static_cast<u64>(archive_.totalSize()), String { what_ } };
		{
			const auto root = RootScopedSlot { archive_, ScopedSlotStateFlag::eClean, &ctx };
			fn_(root);
		}

		auto finished = ctx.finish(sink, std::format("while loading {}", what_));
		if (not finished.has_value()) {
			for (auto& d : finished.error()) {
				sink.emit(::hg::move(d));
			}
		}

		if (sink.hasErrors()) {
			auto text = String { what_ };
			for (const auto& item : sink.items()) {
				text.append(": ").append(item.message());
				break;
			}
			return malformed(::hg::move(text));
		}

		return {};
	}

	void insertArchiveGuid(ref<StructScopedSlot> slot_, const ArchiveGuid& guid_) {
		auto lo = 0uLL;
		auto hi = 0uLL;
		for (auto idx = 0uz; idx < 8uz; ++idx) {
			lo |= static_cast<u64>(guid_[idx]) << (idx * 8uz);
		}
		for (auto idx = 8uz; idx < 15uz; ++idx) {
			hi |= static_cast<u64>(guid_[idx]) << ((idx - 8uz) * 8uz);
		}
		slot_.insertSlot<u64>("lo") << lo;
		slot_.insertSlot<u64>("hi") << hi;
	}

	[[nodiscard]] ArchiveGuid getArchiveGuid(ref<const StructScopedSlot> slot_) {
		auto lo = 0uLL;
		auto hi = 0uLL;
		slot_.getSlot<u64>("lo") >> lo;
		slot_.getSlot<u64>("hi") >> hi;

		auto guid = ArchiveGuid {};
		for (auto idx = 0uz; idx < 15uz; ++idx) {
			guid[idx] = static_cast<_::byte>((idx < 8uz ? lo >> (idx * 8uz) : hi >> ((idx - 8uz) * 8uz)) & 0xFFuLL);
		}
		return guid;
	}

	void insertGuids(ref<StructScopedSlot> record_, const StringView name_, const Vector<AssetGuid>& guids_) {
		auto seq = record_.insertRecordSlot(String { name_ }).intoSeq();
		for (const auto& guid : guids_) {
			auto slot = seq.addRecordSlot().intoStruct();
			insert_guid_slot<AssetGuid>(slot, guid);
		}
	}

	void getGuids(ref<const StructScopedSlot> record_, const StringView name_, ref<Vector<AssetGuid>> out_) {
		const auto seq = record_.getRecordSlot(String { name_ }).asSeq();
		const auto count = seq.getRecordCount();
		for (auto idx = 0LL; idx < count; ++idx) {
			out_.push_back(get_guid_slot<AssetGuid>(seq.getRecordSlot(static_cast<u64>(idx)).asStruct()));
		}
	}

	void upsert(ref<ReadWritePackage> package_, const ArchiveGuid guid_, const ArchiveType type_, uptr<BufferArchive> buffer_, ref<Vector<uptr<BufferArchive>>> keep_) {
		auto& linker = package_.getLinker();
		auto& buffer = *buffer_;

		if (auto linked = linker[guid_]; linked.has_value()) {
			linked->header.type = type_;
			linked->changes.emplace_back(
				package::ArchiveDeltaReplace { .where = std::streamoff {}, .byteCount = linked->data.size, .withSizedData = buffer }
			);

		} else {
			auto& added = linker.add({ .type = type_, .guid = guid_ });
			added.changes.emplace_back(package::ArchiveDeltaAdd { .where = std::streamoff {}, .sizedData = buffer });
		}

		keep_.push_back(::hg::move(buffer_));
	}
}
