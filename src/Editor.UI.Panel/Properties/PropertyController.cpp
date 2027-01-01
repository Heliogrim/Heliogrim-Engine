#include "PropertyController.hpp"

#include "HeadMenu.hpp"
#include "PropertyModel.hpp"
#include "PropertyView.hpp"
#include "SectionRegistry.hpp"

import Engine.ACS;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

PropertyController::PropertyController(mref<PropertyOptions> options_) :
	_editor(options_.editorUiModel),
	_model(makePropertyModel(::hg::move(options_.service))),
	_more(make_sptr<HeadMenu>()),
	_view(makePropertyView(
		*this,
		_model->sections(),
		_model->actorName(),
		_model->actorType(),
		_model->locked(),
		/* The button may outlive the controller, so the model is held weakly. */
		[model = std::weak_ptr { _model }, selected = &_editor.scene.selected](ref<const sptr<Widget>> panel_) {
			const auto held = model.lock();
			auto locked = false;
			if (held != nullptr && held->locked().read(locked)) {
				held->setLocked(not locked, *selected, panel_);
			}
		},
		[more = std::weak_ptr { _more }](ref<const sptr<Widget>> button_) { openMoreMenu(more, button_); },
		_model->components(),
		_model->shown(),
		[model = std::weak_ptr { _model }](ref<const engine::acs::ComponentKey> key_, ref<const sptr<Widget>> panel_) {
			if (const auto held = model.lock(); held != nullptr) {
				held->show(key_, panel_);
			}
		},
		::hg::move(options_.tooltips)
	)) {
	_more->model = _model;
	_more->sections = _view->sections;
	_more->panel = _view->main;

	watch(
		*_view->main,
		"selected",
		_editor.scene.selected.source(),
		[this](ref<const engine::acs::ComponentKey>) { _model->changeSubject(_editor.scene.selected, _view->main); }
	);
	/* The key is watched too: another component may go before the state was polled again. */
	watch(
		*_view->main,
		"state",
		_model->state() | combine(
			_model->shown(),
			[](ref<const SubjectState> state_, ref<const engine::acs::ComponentKey> key_) {
				return std::pair { state_, key_ };
			}
		),
		[this](ref<const std::pair<SubjectState, engine::acs::ComponentKey>> subject_) {
			if (subject_.first == SubjectState::eComponentGone) {
				_model->show(service::actorKeyOf(subject_.second), _view->main);

			} else if (subject_.first == SubjectState::eActorGone) {
				/* The lock ends with its actor. */
				_model->setLocked(false, _editor.scene.selected, _view->main);
			}
		}
	);
}

PropertyController::~PropertyController() {
	/* The manager is gone at shutdown. */
	if (const auto& manager = WindowManager::get(); manager != nullptr) {
		if (_more->menu.has_value()) {
			manager->closePopup(*_more->menu);
		}
		/* Taken out first, closing calls back. */
		if (const auto dialog = std::exchange(_more->dialog, None); dialog.has_value()) {
			uikit::closeDialog(*manager, *dialog);
		}
	}

	/* The panel may outlive the controller, so the watch which refers to it is replaced. */
	if (_view != nullptr) {
		watch(*_view->main, "selected", _editor.scene.selected.source(), [](ref<const engine::acs::ComponentKey>) {});
		watch(*_view->main, "state", _model->state(), [](ref<const SubjectState>) {});
	}
}

ref<PropertyModel> PropertyController::getModel() noexcept {
	return *_model;
}

ref<const PropertyModel> PropertyController::getModel() const noexcept {
	return *_model;
}

ref<const PropertyView> PropertyController::getView() const noexcept {
	return *_view;
}

UniquePtr<PropertyController> editor::ui::makeProperty(mref<PropertyOptions> options_) {
	return make_uptr<PropertyController>(::hg::move(options_));
}
