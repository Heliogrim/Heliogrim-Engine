module Engine.Cell.Package;

import Engine.Common;
import Engine.Level;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace ::hg::engine::cell;
using namespace ::hg::engine;
using namespace ::hg::engine::serialization;
using namespace ::hg;

// Members of declarations that stay attached to the global module.
extern "C++" {
	template <>
	void access::Structure<CellManifest>::serialize(const CellManifest& self_, mref<StructScopedSlot> record_) {
		record_.insertSlot<f64>("leafSize") << self_._leafSize;
		insert_named_guid_slot<CellManifestGuid>(record_, "guid", self_._guid);

		/* Each sequence slot writes its size when its scope ends, so it must end before the next sibling. */
		{
			/* The surface layer is created by the constructor. */
			auto layers = record_.insertRecordSlot("layers").intoSeq();
			for (const auto& layer : self_._layers) {
				if (layer.id == surfaceLayer) {
					continue;
				}

				auto slot = layers.addRecordSlot().intoStruct();
				slot.insertSlot<u32>("id") << static_cast<u32>(layer.id);
				slot.insertSlot<String>("name") << String { layer.name };
				slot.insertSlot<f32>("bandMin") << layer.bandMin;
				slot.insertSlot<f32>("bandMax") << layer.bandMax;
			}
		}

		auto bandKeys = self_._bands | std::views::keys | std::ranges::to<Vector<CellKey>>();
		std::ranges::sort(bandKeys);

		{
			auto bands = record_.insertRecordSlot("bands").intoSeq();
			for (const auto& key : bandKeys) {
				const auto& band = self_._bands.at(key);
				auto slot = bands.addRecordSlot().intoStruct();
				Structure<CellKey>::serialize(key, slot.insertStructSlot("cell"));
				slot.insertSlot<f32>("bandMin") << band.first;
				slot.insertSlot<f32>("bandMax") << band.second;
			}
		}

		{
			auto connections = record_.insertRecordSlot("connections").intoSeq();
			for (const auto& connection : self_._connections) {
				auto slot = connections.addRecordSlot().intoStruct();
				Structure<CellKey>::serialize(connection.a, slot.insertStructSlot("a"));
				Structure<CellKey>::serialize(connection.b, slot.insertStructSlot("b"));
				Structure<math::fvec3>::serialize(connection.portalMin, slot.insertStructSlot("portalMin"));
				Structure<math::fvec3>::serialize(connection.portalMax, slot.insertStructSlot("portalMax"));
			}
		}

		auto rowKeys = self_._rows | std::views::keys | std::ranges::to<Vector<CellKey>>();
		std::ranges::sort(rowKeys);

		auto rows = record_.insertRecordSlot("rows").intoSeq();
		for (const auto& key : rowKeys) {
			const auto& row = self_._rows.at(key);
			auto slot = rows.addRecordSlot().intoStruct();
			Structure<CellKey>::serialize(row.key, slot.insertStructSlot("key"));
			insert_named_guid_slot<LevelGuid>(slot, "level", row.level);
			slot.insertSlot<String>("locator") << String { row.locator };
			slot.insertSlot<u64>("packageBytes") << row.packageBytes;
			slot.insertSlot<u32>("actorCount") << row.actorCount;
			slot.insertSlot<f32>("yMin") << row.yMin;
			slot.insertSlot<f32>("yMax") << row.yMax;
		}
	}

	template <>
	void access::Structure<CellManifest>::hydrate(ref<const StructScopedSlot> record_, CellManifest& target_) {
		/* No default: a missing or off-grid leaf size makes every cell coordinate meaningless. */
		auto leafSize = 0.0;
		if (not record_.hasRecordSlot("leafSize")) {
			record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "manifest has no leafSize");
			return;
		}

		record_.getSlot<f64>("leafSize") >> leafSize;
		if (not validLeafSize(leafSize)) {
			record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "manifest leafSize is not valid");
			return;
		}

		target_._leafSize = leafSize;
		target_._guid = get_named_guid_slot<CellManifestGuid>(record_, "guid");

		const auto layers = record_.getRecordSlot("layers").asSeq();
		for (auto idx = 0LL; idx < layers.getRecordCount(); ++idx) {
			const auto slot = layers.getRecordSlot(static_cast<u64>(idx)).asStruct();
			auto id = 0u;
			auto name = String {};
			auto desc = LayerDesc {};
			slot.getSlot<u32>("id") >> id;
			slot.getSlot<String>("name") >> name;
			if (id >= maxLayers) {
				record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "manifest layer id is out of range");
				return;
			}

			desc.id = static_cast<LayerId>(id);
			desc.name = ::hg::move(name);
			slot.getSlot<f32>("bandMin") >> desc.bandMin;
			slot.getSlot<f32>("bandMax") >> desc.bandMax;
			if (not target_.addLayer(::hg::move(desc)).has_value()) {
				record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "manifest layer refused");
				return;
			}
		}

		const auto known = [&](const LayerId layer_) {
			return target_.hasLayer(layer_);
		};
		const auto unknownLayer = [&]() {
			record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "manifest names a layer it does not declare");
		};

		const auto bands = record_.getRecordSlot("bands").asSeq();
		for (auto idx = 0LL; idx < bands.getRecordCount(); ++idx) {
			const auto slot = bands.getRecordSlot(static_cast<u64>(idx)).asStruct();
			auto band = ColumnBand {};
			Structure<CellKey>::hydrate(slot.getStructSlot("cell"), band.cell);
			slot.getSlot<f32>("bandMin") >> band.bandMin;
			slot.getSlot<f32>("bandMax") >> band.bandMax;
			if (not known(band.cell.layer)) {
				unknownLayer();
				return;
			}

			target_.setBand(::hg::move(band));
		}

		const auto connections = record_.getRecordSlot("connections").asSeq();
		for (auto idx = 0LL; idx < connections.getRecordCount(); ++idx) {
			const auto slot = connections.getRecordSlot(static_cast<u64>(idx)).asStruct();
			auto connection = LayerConnection {};
			Structure<CellKey>::hydrate(slot.getStructSlot("a"), connection.a);
			Structure<CellKey>::hydrate(slot.getStructSlot("b"), connection.b);
			Structure<math::fvec3>::hydrate(slot.getStructSlot("portalMin"), connection.portalMin);
			Structure<math::fvec3>::hydrate(slot.getStructSlot("portalMax"), connection.portalMax);
			if (connection.a == connection.b || not known(connection.a.layer) || not known(connection.b.layer)) {
				record_.slot()->fail(ReadError::Kind::eMalformed, record_.slot()->getState().offset, 0LL, "manifest connection names an unknown layer or the same cell twice");
				return;
			}

			target_.addConnection(::hg::move(connection));
		}

		const auto rows = record_.getRecordSlot("rows").asSeq();
		for (auto idx = 0LL; idx < rows.getRecordCount(); ++idx) {
			const auto slot = rows.getRecordSlot(static_cast<u64>(idx)).asStruct();
			auto row = ManifestRow {};
			Structure<CellKey>::hydrate(slot.getStructSlot("key"), row.key);
			row.level = get_named_guid_slot<LevelGuid>(slot, "level");
			slot.getSlot<String>("locator") >> row.locator;
			slot.getSlot<u64>("packageBytes") >> row.packageBytes;
			slot.getSlot<u32>("actorCount") >> row.actorCount;
			slot.getSlot<f32>("yMin") >> row.yMin;
			slot.getSlot<f32>("yMax") >> row.yMax;
			if (not known(row.key.layer)) {
				unknownLayer();
				return;
			}

			target_.upsert(::hg::move(row));
		}
	}
}
