module Engine.Cell;

import std;

using namespace hg::engine::cell;
using namespace hg;

LayerPicker::LayerPicker(ref<const CellManifest> manifest_) noexcept :
	_manifest(&manifest_) {}

LayerId LayerPicker::current(ref<const math::WorldPosition> position_, const Opt<LayerId> previous_) const noexcept {

	const auto leaf = _manifest->leafSize();
	const auto cell = cellOf(position_, leaf);
	const auto y = static_cast<f32>(position_.asDouble().y);

	/* A portal pass beats stickiness. Inside any portal box the result ignores `previous`, so repeated calls agree. */
	auto portal = Opt<LayerId> {};
	auto portalWidth = std::numeric_limits<f32>::infinity();
	auto inPortal = false;
	for (const auto& connection : _manifest->connections()) {
		const auto rel = position_.relativeTo(cellOrigin(connection.a.coord, leaf));
		if (rel.x < connection.portalMin.x || rel.x > connection.portalMax.x ||
			rel.y < connection.portalMin.y || rel.y > connection.portalMax.y ||
			rel.z < connection.portalMin.z || rel.z > connection.portalMax.z) {
			continue;
		}

		inPortal = true;
		for (const auto side : { connection.a.layer, connection.b.layer }) {
			const auto [bandMin, bandMax] = _manifest->band(CellKey { cell, side });
			const auto width = bandMax - bandMin;
			if (y < bandMin || y > bandMax) {
				continue;
			}

			if (not portal.has_value() || width < portalWidth || (width == portalWidth && side < portal.value())) {
				portal = Some(side);
				portalWidth = width;
			}
		}
	}

	if (portal.has_value()) {
		return portal.value();
	}

	if (inPortal && previous_.has_value()) {
		return previous_.value();
	}

	if (previous_.has_value()) {
		const auto previous = previous_.value();

		const auto [bandMin, bandMax] = _manifest->band(CellKey { cell, previous });
		if (y >= bandMin - layerMargin && y <= bandMax + layerMargin) {
			return previous;
		}
	}

	/* Narrowest band wins, ties go to the lowest id; the infinite surface band only wins by default. */
	auto best = surfaceLayer;
	auto bestWidth = std::numeric_limits<f32>::infinity();
	for (const auto& layer : _manifest->layers()) {
		const auto [bandMin, bandMax] = _manifest->band(CellKey { cell, layer.id });
		if (y < bandMin || y > bandMax) {
			continue;
		}

		const auto width = bandMax - bandMin;
		if (width < bestWidth || (width == bestWidth && layer.id < best)) {
			best = layer.id;
			bestWidth = width;
		}
	}

	return best;
}

void LayerPicker::pick(
	ref<const math::WorldPosition> position_,
	const LayerId current_,
	const f64 radius_,
	ref<const CellIndex> index_,
	const FnRef<void(CellKey, f64)> fn_
) const {

	const auto leaf = _manifest->leafSize();
	const auto cell = cellOf(position_, leaf);
	const auto y = position_.asDouble().y;

	auto picked = DenseMap<CellKey, f64> {};
	const auto priority = [&](const CellKey key_, const f64 planar_) {
		const auto [bandMin, bandMax] = _manifest->band(key_);
		return planar_ + std::max({ static_cast<f64>(bandMin) - y, 0.0, y - static_cast<f64>(bandMax) });
	};

	index_.forEachInRadius(
		position_,
		radius_,
		[&](const CellKey key_, const f64 planar_) {
			const auto onCurrent = key_.layer == current_;
			const auto onRing = current_ != surfaceLayer && key_.layer == surfaceLayer &&
				std::abs(key_.coord.x - cell.x) <= surfaceRingUnderground &&
				std::abs(key_.coord.z - cell.z) <= surfaceRingUnderground;

			if (onCurrent || onRing) {
				picked.insert_or_assign(key_, priority(key_, planar_));
			}
		}
	);

	/* Breadth-first over connections; cells outside the manifest or radius are traversed, not kept. */
	auto seen = DenseSet<CellKey> {};
	auto frontier = Vector<CellKey> { CellKey { cell, current_ } };
	seen.insert(frontier.front());

	for (auto depth = 0u; depth < connectionHops; ++depth) {
		auto next = Vector<CellKey> {};
		for (const auto& at : frontier) {
			for (const auto& connection : _manifest->connections()) {
				const auto other = connection.a == at ? connection.b : (connection.b == at ? connection.a : at);
				if (other == at || not seen.insert(other).second) {
					continue;
				}

				next.push_back(other);

				const auto planar = cellDistance(position_, other.coord, leaf);
				if (planar <= radius_ && _manifest->row(other).has_value()) {
					picked.insert_or_assign(other, priority(other, planar));
				}
			}
		}
		frontier = ::hg::move(next);
	}

	for (const auto& [key, distance] : picked) {
		fn_(key, distance);
	}
}
