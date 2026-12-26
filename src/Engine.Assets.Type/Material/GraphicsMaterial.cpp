#include "GraphicsMaterial.hpp"

using namespace hg::engine::assets;
using namespace hg;

GraphicsMaterial::GraphicsMaterial() :
	InheritMeta(clone(invalid_asset_guid), GraphicsMaterial::typeId, StringView {}, AssetReferenceUrl {}, AssetUrl {}),
	_prototype(invalid_asset_guid),
	_parent(invalid_asset_guid) {}

GraphicsMaterial::GraphicsMaterial(
	mref<AssetGuid> guid_,
	mref<StringView> name_,
	mref<AssetReferenceUrl> storageUrl_,
	mref<AssetUrl> vfsUrl_,
	mref<AssetGuid> prototypeGuid_
) :
	InheritMeta(std::move(guid_), GraphicsMaterial::typeId, ::hg::move(name_), ::hg::move(storageUrl_), ::hg::move(vfsUrl_)),
	_prototype(std::move(prototypeGuid_)),
	_parent(invalid_asset_guid) {}

void GraphicsMaterial::setPrototype(mref<AssetGuid> prototype_) noexcept {
	_prototype = ::hg::move(prototype_);
}

void GraphicsMaterial::setParent(mref<AssetGuid> parent_) noexcept {
	_parent = ::hg::move(parent_);
}

void GraphicsMaterial::setStaticSet(mref<string> staticSet_) noexcept {
	_staticSet = ::hg::move(staticSet_);
}

void GraphicsMaterial::setOverrides(mref<Vector<graphics::material::MaterialNamedValue>> overrides_) noexcept {
	_overrides = ::hg::move(overrides_);
}

AssetGuid GraphicsMaterial::prototype() const noexcept {
	return _prototype;
}

AssetGuid GraphicsMaterial::parent() const noexcept {
	return _parent;
}

ref<const string> GraphicsMaterial::staticSet() const noexcept {
	return _staticSet;
}

ref<const Vector<hg::engine::graphics::material::MaterialNamedValue>> GraphicsMaterial::overrides() const noexcept {
	return _overrides;
}
