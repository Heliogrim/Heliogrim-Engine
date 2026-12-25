module Engine.Cell;

import std;

using namespace hg::engine::cell;
using namespace hg;

namespace {
	[[nodiscard]] f64 axisGap(const f64 p_, const f64 lo_, const f64 hi_) noexcept;

	/** Metres of a node's X or Z extent: [lo, hi] of the `2^level` leaves starting at `coord`. */
	[[nodiscard]] std::pair<f64, f64> extent(const s32 coord_, const u8 level_, const f64 leafSize_) noexcept;
}

f64 engine::cell::cellDistance(ref<const math::WorldPosition> position_, const CellCoord coord_, const f64 leafSize_) noexcept {
	const auto& p = position_.asDouble();
	const auto [loX, hiX] = extent(coord_.x, 0u, leafSize_);
	const auto [loZ, hiZ] = extent(coord_.z, 0u, leafSize_);
	const auto dx = axisGap(p.x, loX, hiX);
	const auto dz = axisGap(p.z, loZ, hiZ);
	return std::sqrt(dx * dx + dz * dz);
}

CellIndex::CellIndex(const f64 leafSize_) noexcept :
	_leafSize(leafSize_) {}

void CellIndex::add(ref<const ManifestRow> row_) {

	::hg::assertd(static_cast<u8>(row_.key.layer) < 64u);

	_leaves.insert_or_assign(
		row_.key,
		Leaf { row_.packageBytes, row_.actorCount, row_.yMin, row_.yMax, _leaves.contains(row_.key) && _leaves.at(row_.key).resident }
	);

	/* Grow the quadtree upwards when a coordinate is farther out than any before. */
	const auto reach = std::max(std::abs(static_cast<s64>(row_.key.coord.x)), std::abs(static_cast<s64>(row_.key.coord.z)));
	const auto needed = std::min(std::bit_width(static_cast<u64>(reach)) + 1, 32);
	const auto known = static_cast<s32>(_levels.size());
	if (needed > known) {
		_levels.resize(static_cast<size_t>(needed));
		for (auto level = std::max(known, 1); level < needed; ++level) {
			for (const auto& [coord, _] : DenseMap<CellCoord, CellAggregate> { _levels[level - 1] }) {
				refreshNode(static_cast<u8>(level), CellCoord { coord.x >> 1, coord.z >> 1 });
			}
		}
	}

	refresh(row_.key.coord);
}

void CellIndex::remove(ref<const ManifestRow> row_) {
	if (_leaves.erase(row_.key) > 0uLL) {
		refresh(row_.key.coord);
	}
}

void CellIndex::setResident(const CellKey key_, const bool resident_) {
	const auto it = _leaves.find(key_);
	if (it == _leaves.end()) {
		return;
	}

	it->second.resident = resident_;
	refresh(key_.coord);
}

Opt<ref<const CellAggregate>> CellIndex::node(const u8 level_, const CellCoord coord_) const noexcept {
	if (level_ >= _levels.size()) {
		return None;
	}

	const auto it = _levels[level_].find(coord_);
	if (it == _levels[level_].end()) {
		return None;
	}

	return Some(it->second);
}

void CellIndex::forEachInRadius(ref<const math::WorldPosition> centre_, const f64 radius_, const FnRef<void(CellKey, f64)> fn_) const {

	if (_levels.empty()) {
		return;
	}

	const auto top = static_cast<u8>(_levels.size() - 1uz);
	for (const auto& [coord, _] : _levels[top]) {
		walkRadius(top, coord, centre_, radius_, fn_);
	}
}

void CellIndex::forEachInBox(const CellCoord anchor_, const math::fvec3 min_, const math::fvec3 max_, const FnRef<void(CellKey)> fn_) const {

	if (_levels.empty()) {
		return;
	}

	const auto origin = cellOrigin(anchor_, _leafSize).asDouble();
	const auto min = origin + math::dvec3 { min_ };
	const auto max = origin + math::dvec3 { max_ };

	const auto top = static_cast<u8>(_levels.size() - 1uz);
	for (const auto& [coord, _] : _levels[top]) {
		walkBox(top, coord, min, max, fn_);
	}
}

void CellIndex::refresh(const CellCoord coord_) {
	for (auto level = 0uz; level < _levels.size(); ++level) {
		refreshNode(static_cast<u8>(level), CellCoord { coord_.x >> level, coord_.z >> level });
	}
}

void CellIndex::refreshNode(const u8 level_, const CellCoord coord_) {

	auto merged = CellAggregate {};
	const auto merge = [&merged](const u64 bytes_, const u32 actors_, const u32 resident_, const u64 mask_, const f32 yMin_, const f32 yMax_, const u32 cells_) {
		merged.cellCount += cells_;
		merged.packageBytes += bytes_;
		merged.actorCount += actors_;
		merged.residentCount += resident_;
		merged.layerMask |= mask_;
		merged.yMin = std::min(merged.yMin, yMin_);
		merged.yMax = std::max(merged.yMax, yMax_);
	};

	if (level_ == 0u) {
		for (auto layer = 0u; layer < 64u; ++layer) {
			const auto it = _leaves.find(CellKey { coord_, LayerId { static_cast<u8>(layer) } });
			if (it != _leaves.end()) {
				const auto& leaf = it->second;
				merge(leaf.packageBytes, leaf.actorCount, leaf.resident ? 1u : 0u, 1uLL << layer, leaf.yMin, leaf.yMax, 1u);
			}
		}

	} else {
		for (auto dz = 0; dz < 2; ++dz) {
			for (auto dx = 0; dx < 2; ++dx) {
				const auto it = _levels[level_ - 1u].find(CellCoord { coord_.x * 2 + dx, coord_.z * 2 + dz });
				if (it != _levels[level_ - 1u].end()) {
					const auto& agg = it->second;
					merge(agg.packageBytes, agg.actorCount, agg.residentCount, agg.layerMask, agg.yMin, agg.yMax, agg.cellCount);
				}
			}
		}
	}

	if (merged.cellCount == 0u) {
		_levels[level_].erase(coord_);
		return;
	}

	_levels[level_].insert_or_assign(coord_, merged);
}

void CellIndex::walkRadius(
	const u8 level_,
	const CellCoord coord_,
	ref<const math::WorldPosition> centre_,
	const f64 radius_,
	const FnRef<void(CellKey, f64)> fn_
) const {

	const auto it = _levels[level_].find(coord_);
	if (it == _levels[level_].end()) {
		return;
	}

	const auto& p = centre_.asDouble();
	const auto [loX, hiX] = extent(coord_.x, level_, _leafSize);
	const auto [loZ, hiZ] = extent(coord_.z, level_, _leafSize);
	const auto dx = axisGap(p.x, loX, hiX);
	const auto dz = axisGap(p.z, loZ, hiZ);
	const auto distance = std::sqrt(dx * dx + dz * dz);
	if (distance > radius_) {
		return;
	}

	if (level_ == 0u) {
		for (auto layer = 0u; layer < 64u; ++layer) {
			if ((it->second.layerMask >> layer) & 1uLL) {
				fn_(CellKey { coord_, LayerId { static_cast<u8>(layer) } }, distance);
			}
		}
		return;
	}

	for (auto cz = 0; cz < 2; ++cz) {
		for (auto cx = 0; cx < 2; ++cx) {
			walkRadius(level_ - 1u, CellCoord { coord_.x * 2 + cx, coord_.z * 2 + cz }, centre_, radius_, fn_);
		}
	}
}

void CellIndex::walkBox(
	const u8 level_,
	const CellCoord coord_,
	ref<const math::dvec3> min_,
	ref<const math::dvec3> max_,
	const FnRef<void(CellKey)> fn_
) const {

	const auto it = _levels[level_].find(coord_);
	if (it == _levels[level_].end()) {
		return;
	}

	const auto [loX, hiX] = extent(coord_.x, level_, _leafSize);
	const auto [loZ, hiZ] = extent(coord_.z, level_, _leafSize);
	const auto overlaps = loX <= max_.x && hiX >= min_.x && loZ <= max_.z && hiZ >= min_.z &&
		static_cast<f64>(it->second.yMin) <= max_.y && static_cast<f64>(it->second.yMax) >= min_.y;
	if (not overlaps) {
		return;
	}

	if (level_ == 0u) {
		for (auto layer = 0u; layer < 64u; ++layer) {
			if (not ((it->second.layerMask >> layer) & 1uLL)) {
				continue;
			}

			const auto key = CellKey { coord_, LayerId { static_cast<u8>(layer) } };
			const auto& leaf = _leaves.at(key);
			if (static_cast<f64>(leaf.yMin) <= max_.y && static_cast<f64>(leaf.yMax) >= min_.y) {
				fn_(key);
			}
		}
		return;
	}

	for (auto cz = 0; cz < 2; ++cz) {
		for (auto cx = 0; cx < 2; ++cx) {
			walkBox(level_ - 1u, CellCoord { coord_.x * 2 + cx, coord_.z * 2 + cz }, min_, max_, fn_);
		}
	}
}

CellIndex CellIndex::build(ref<const CellManifest> manifest_) {
	auto index = CellIndex { manifest_.leafSize() };
	for (const auto& [_, row] : manifest_.rows()) {
		index.add(row);
	}
	return index;
}

/**/

namespace {
	f64 axisGap(const f64 p_, const f64 lo_, const f64 hi_) noexcept {
		return std::max({ lo_ - p_, 0.0, p_ - hi_ });
	}

	std::pair<f64, f64> extent(const s32 coord_, const u8 level_, const f64 leafSize_) noexcept {
		const auto span = std::ldexp(1.0, level_) * leafSize_;
		const auto lo = coord_ * span - leafSize_ / 2.0;
		return { lo, lo + span };
	}
}
