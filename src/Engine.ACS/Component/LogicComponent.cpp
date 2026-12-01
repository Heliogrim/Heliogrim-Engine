#include "LogicComponent.hpp"

import Engine.Common;

using namespace hg;

LogicComponent::LogicComponent(mref<ComponentGuid> guid_, mref<ComponentTypeId> typeId_) noexcept :
	_typeId(::hg::move(typeId_)),
	_guid(::hg::move(guid_)),
	_label() {}

engine::acs::ComponentSerial LogicComponent::serial() const noexcept {
	return _serial;
}

cref<ComponentTypeId> LogicComponent::getTypeId() const noexcept {
	return _typeId;
}

ref<const ComponentGuid> LogicComponent::guid() const noexcept {
	return _guid;
}

ref<const ComponentLabel> LogicComponent::label() const noexcept {
	return _label;
}

void LogicComponent::setLabel(mref<ComponentLabel> label_) {
	_label = ::hg::move(label_);
}
