#include "CellViewModel.hpp"

#include <Engine.Async/Lock/WithLock.hpp>

import Engine.Cell;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::cell;
using namespace hg;

void CellViewModel::setCellStreaming(const ptr<CellStreaming> cellStreaming_) {
	withLock(_cellStreamingMtx, [&] { _cellStreaming = cellStreaming_; });
	_layer = surfaceLayer;
	refresh();
}

void CellViewModel::forgetUniverse(ref<const engine::core::Universe> universe_) {
	concurrent::SpinLock lock { _cellStreamingMtx };
	if (_cellStreaming != nullptr && universe_.hasCellStreaming() && std::addressof(universe_.getCellStreaming()) == _cellStreaming) {
		_cellStreaming = nullptr;
		_rows.clear();
	}
}

void CellViewModel::refresh() {
	concurrent::SpinLock lock { _cellStreamingMtx };
	_rows.clear();
	if (_cellStreaming == nullptr) {
		return;
	}

	_rows = *_cellStreaming->snapshot();
	std::erase_if(_rows, [this](const auto& row_) { return row_.key.layer != _layer; });

	std::ranges::sort(
		_rows,
		[](const auto& l_, const auto& r_) { return std::tie(l_.key.coord.z, l_.key.coord.x) < std::tie(r_.key.coord.z, r_.key.coord.x); }
	);
}

void CellViewModel::selectLayer(const LayerId layer_) {
	_layer = layer_;
	refresh();
}

void CellViewModel::setInspect(const bool inspect_) {
	_viewportTarget = inspect_ ? StreamTarget::eLoaded : StreamTarget::eActive;
}

void CellViewModel::pin(const CellKey key_) {
	concurrent::SpinLock lock { _cellStreamingMtx };
	if (_cellStreaming != nullptr) {
		_cellStreaming->pin(key_);
	}
}

void CellViewModel::unpin(const CellKey key_) {
	concurrent::SpinLock lock { _cellStreamingMtx };
	if (_cellStreaming != nullptr) {
		_cellStreaming->unpin(key_);
	}
}

ptr<CellStreaming> CellViewModel::cellStreaming() const {
	concurrent::SpinLock lock { _cellStreamingMtx };
	return _cellStreaming;
}

f64 CellViewModel::leafSize() const {
	concurrent::SpinLock lock { _cellStreamingMtx };
	return _cellStreaming != nullptr ? _cellStreaming->leafSizeSnapshot() : defaultLeafSize;
}

Vector<LayerDesc> CellViewModel::layers() const {
	concurrent::SpinLock lock { _cellStreamingMtx };
	if (_cellStreaming == nullptr) {
		return {};
	}

	return *_cellStreaming->layersSnapshot();
}

LayerId CellViewModel::layer() const noexcept {
	return _layer;
}

StreamTarget CellViewModel::viewportTarget() const noexcept {
	return _viewportTarget;
}

Vector<CellViewRow> CellViewModel::rows() const {
	return withLock(_cellStreamingMtx, [this] { return _rows; });
}

Opt<StreamStats> CellViewModel::stats() const {
	concurrent::SpinLock lock { _cellStreamingMtx };
	if (_cellStreaming == nullptr) {
		return None;
	}

	return Some(_cellStreaming->statsSnapshot());
}

Opt<StreamingBudgets> CellViewModel::budgets() const {
	concurrent::SpinLock lock { _cellStreamingMtx };
	if (_cellStreaming == nullptr) {
		return None;
	}

	return Some(_cellStreaming->streamer().budgets());
}
