#include "PropertyService.hpp"

import Engine.Common;
import Engine.Reflect;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg;

PropertyService::PropertyService() = default;

PropertyService::~PropertyService() = default;

void PropertyService::registerProperty(mref<Property> property_) {
	_registered.emplace_back(make_uptr<Property>(::hg::move(property_)));
}

void PropertyService::appendPropertiesFor(nmpt<const Actor> actor_, ref<Vector<nmpt<const Property>>> into_) const {

	const auto actorClass = actor_->getMetaClass();
	const auto actorClassId = actorClass->typeId();

	for (const auto& property : _registered) {
		if (property->selector.is<nmpt<const MetaClass>>()) {
			if (property->selector.as<nmpt<const MetaClass>>()->exact(actorClassId)) {
				into_.emplace_back(property.get());
			}
			continue;
		}

		if (property->selector.is<Property::selector_fn>()) {
			if (property->selector.as<Property::selector_fn>()(actor_)) {
				into_.emplace_back(property.get());
			}
			continue;
		}
	}
}

void PropertyService::appendPropertiesFor(nmpt<const HierarchyComponent> component_, ref<Vector<nmpt<const Property>>> into_) const {

	const auto componentTypeId = component_->getTypeId();

	for (const auto& property : _registered) {
		if (property->selector.is<ComponentTypeId>()) {
			if (property->selector.as<ComponentTypeId>() == componentTypeId) {
				into_.emplace_back(property.get());
			}
			continue;
		}

		if (property->selector.is<Property::selector_fn>()) {
			if (property->selector.as<Property::selector_fn>()(component_)) {
				into_.emplace_back(property.get());
			}
			continue;
		}
	}
}
