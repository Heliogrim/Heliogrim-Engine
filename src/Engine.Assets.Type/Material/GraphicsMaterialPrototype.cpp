#include "GraphicsMaterialPrototype.hpp"

using namespace hg::engine::assets;
using namespace hg;

GraphicsMaterialPrototype::GraphicsMaterialPrototype() :
	InheritMeta(
		clone(invalid_asset_guid),
		GraphicsMaterialPrototype::typeId,
		StringView {},
		AssetReferenceUrl {},
		AssetUrl {}
	) {}

GraphicsMaterialPrototype::GraphicsMaterialPrototype(
	mref<AssetGuid> guid_,
	mref<StringView> name_,
	mref<AssetReferenceUrl> storageUrl_,
	mref<AssetUrl> vfsUrl_
) :
	InheritMeta(::hg::move(guid_), GraphicsMaterialPrototype::typeId, ::hg::move(name_), ::hg::move(storageUrl_), ::hg::move(vfsUrl_)) {}

void GraphicsMaterialPrototype::setModule(mref<string> module_) noexcept {
	_module = ::hg::move(module_);
}

void GraphicsMaterialPrototype::setInputs(mref<Vector<graphics::material::MaterialInput>> inputs_) noexcept {
	_inputs = ::hg::move(inputs_);
}

void GraphicsMaterialPrototype::setStaticSets(mref<Vector<MaterialStaticSet>> staticSets_) noexcept {
	_staticSets = ::hg::move(staticSets_);
}

ref<const string> GraphicsMaterialPrototype::module() const noexcept {
	return _module;
}

ref<const Vector<hg::engine::graphics::material::MaterialInput>> GraphicsMaterialPrototype::inputs() const noexcept {
	return _inputs;
}

ref<const Vector<MaterialStaticSet>> GraphicsMaterialPrototype::staticSets() const noexcept {
	return _staticSets;
}
