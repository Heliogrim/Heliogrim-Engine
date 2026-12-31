#include "CameraComponent.hpp"

import Engine.Common;

using namespace hg;

CameraComponent::CameraComponent(mref<ComponentGuid> guid_, mref<CachedActorPointer> owner_, mref<ptr<HierarchyComponent>> parent_) :
	InheritMeta(::hg::move(guid_), ComponentTypeId { typeId }, std::move(owner_), std::move(parent_)),
	_fov(70.F),
	_aspectRation(16.F / 9.F),
	_lockedAspect(false),
	_visibleFrustum(false),
	_offset(math::vec3 { 0.F }),
	_projectMode(CameraProjectMode::ePerspective),
	_viewMode(CameraViewMode::eFirstPerson) {}

CameraComponent::~CameraComponent() = default;

float CameraComponent::getFov() const noexcept {
	return _fov;
}

void CameraComponent::setFov(const float fov_) {
	if (_fov == fov_) {
		return;
	}

	_fov = fov_;
	mark<engine::acs::ChangeKind::eValue>();
}

float CameraComponent::getAspectRatio() const noexcept {
	return _aspectRation;
}

void CameraComponent::setAspectRatio(const float aspectRatio_) {
	if (_aspectRation == aspectRatio_) {
		return;
	}

	_aspectRation = aspectRatio_;
	mark<engine::acs::ChangeKind::eValue>();
}

bool CameraComponent::isAspectLocked() const noexcept {
	return _lockedAspect;
}

void CameraComponent::lockAspectRatio(const bool lock_) {
	if (_lockedAspect == lock_) {
		return;
	}

	_lockedAspect = lock_;
	mark<engine::acs::ChangeKind::eValue>();
}

bool CameraComponent::isFrustumVisible() const noexcept {
	return _visibleFrustum;
}

void CameraComponent::setFrustumVisible(const bool visible_) {
	if (_visibleFrustum == visible_) {
		return;
	}

	_visibleFrustum = visible_;
	mark<engine::acs::ChangeKind::eValue>();
}

cref<math::vec3> CameraComponent::offset() const noexcept {
	return _offset;
}

void CameraComponent::setOffset(cref<math::vec3> offset_) {
	if (_offset == offset_) {
		return;
	}

	_offset = offset_;
	mark<engine::acs::ChangeKind::eValue>();
}

CameraComponent::CameraProjectMode CameraComponent::getProjectMode() const noexcept {
	return _projectMode;
}

void CameraComponent::setProjectMode(const CameraProjectMode mode_) {
	if (_projectMode == mode_) {
		return;
	}

	_projectMode = mode_;
	mark<engine::acs::ChangeKind::eValue>();
}

CameraComponent::CameraViewMode CameraComponent::getViewMode() const noexcept {
	return _viewMode;
}

void CameraComponent::setViewMode(const CameraViewMode mode_) {
	if (_viewMode == mode_) {
		return;
	}

	_viewMode = mode_;
	mark<engine::acs::ChangeKind::eValue>();
}
