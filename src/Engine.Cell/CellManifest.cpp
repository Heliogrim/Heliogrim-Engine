module Engine.Cell;

using namespace hg::engine::cell;
using namespace hg;

CellManifest::CellManifest(const f64 leafSize_) :
	_leafSize(leafSize_) {
	::hg::assertd(validLeafSize(leafSize_));
}

f64 CellManifest::leafSize() const noexcept {
	return _leafSize;
}

ref<const DenseMap<CellKey, ManifestRow>> CellManifest::rows() const noexcept {
	return _rows;
}

void CellManifest::upsert(mref<ManifestRow> row_) {
	const auto key = row_.key;
	_rows.insert_or_assign(key, ::hg::move(row_));
}

bool CellManifest::erase(const CellKey key_) {
	return _rows.erase(key_) > 0uLL;
}

Opt<ref<const ManifestRow>> CellManifest::row(const CellKey key_) const noexcept {
	const auto it = _rows.find(key_);
	if (it == _rows.end()) {
		return None;
	}

	return Some(it->second);
}
