module Engine.Cell;

import Engine.Common;
import Engine.Diagnostics;
import std;

using namespace hg::engine::cell;
using namespace hg;

CellManifest::CellManifest(const f64 leafSize_, const CellManifestGuid guid_) :
	_leafSize(leafSize_),
	_guid(guid_) {
	::hg::assertd(validLeafSize(leafSize_));

	constexpr auto inf = std::numeric_limits<f32>::infinity();
	_layers.push_back(LayerDesc { surfaceLayer, "surface", -inf, inf });
}

void CellManifest::upsert(mref<ManifestRow> row_) {
	const auto key = row_.key;
	_rows.insert_or_assign(key, ::hg::move(row_));
}

bool CellManifest::erase(const CellKey key_) {
	return _rows.erase(key_) > 0uLL;
}

f64 CellManifest::leafSize() const noexcept {
	return _leafSize;
}

CellManifestGuid CellManifest::guid() const noexcept {
	return _guid;
}

ref<const DenseMap<CellKey, ManifestRow>> CellManifest::rows() const noexcept {
	return _rows;
}

Opt<ref<const ManifestRow>> CellManifest::row(const CellKey key_) const noexcept {
	const auto it = _rows.find(key_);
	if (it == _rows.end()) {
		return None;
	}

	return Some(it->second);
}

bool CellManifest::hasLayer(const LayerId id_) const noexcept {
	return std::ranges::any_of(_layers, [&](const auto& known_) { return known_.id == id_; });
}

Result<void, hg::engine::diag::Diagnostics> CellManifest::addLayer(mref<LayerDesc> layer_) {

	const auto refuse = [](String message_) {
		return engine::diag::Diagnostic::error(codes::wld("layer-rejected"), ::hg::move(message_));
	};

	if (static_cast<u8>(layer_.id) >= maxLayers) {
		return refuse("layer id exceeds the layer limit");
	}

	if (hasLayer(layer_.id)) {
		return refuse("layer id is already in use");
	}

	_layers.push_back(::hg::move(layer_));
	return {};
}

void CellManifest::setBand(mref<ColumnBand> band_) {
	_bands.insert_or_assign(band_.cell, std::pair<f32, f32> { band_.bandMin, band_.bandMax });
}

void CellManifest::addConnection(mref<LayerConnection> connection_) {
	_connections.push_back(::hg::move(connection_));
}

std::span<const LayerDesc> CellManifest::layers() const noexcept {
	return _layers;
}

std::pair<f32, f32> CellManifest::band(const CellKey key_) const noexcept {

	const auto overridden = _bands.find(key_);
	if (overridden != _bands.end()) {
		return overridden->second;
	}

	const auto layer = ::hg::FindIf(_layers, [&](ref<const LayerDesc> desc_) { return desc_.id == key_.layer; });
	if (layer != _layers.end()) {
		return { layer->bandMin, layer->bandMax };
	}

	constexpr auto inf = std::numeric_limits<f32>::infinity();
	return { -inf, inf };
}

std::span<const LayerConnection> CellManifest::connections() const noexcept {
	return _connections;
}
