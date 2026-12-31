#include "PropertyController.hpp"

#include "PropertyModel.hpp"
#include "PropertyView.hpp"

import Engine.ACS;
import Engine.Reflow;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

PropertyController::PropertyController(mref<PropertyOptions> options_) :
	_editor(options_.editorUiModel),
	_model(makePropertyModel(::hg::move(options_.service))),
	_view(makePropertyView(
		*this,
		_model->sections(),
		_model->subjectName(),
		_model->subjectType(),
		::hg::move(options_.tooltips)
	)) {
	watch(
		*_view->main,
		"selected",
		_editor.scene.selected.source(),
		[this](ref<const engine::acs::ComponentKey>) { _model->changeSubject(_editor.scene.selected, _view->main); }
	);
}

PropertyController::~PropertyController() {
	/* The panel may outlive the controller, so the watch which refers to it is replaced. */
	if (_view != nullptr) {
		watch(*_view->main, "selected", _editor.scene.selected.source(), [](ref<const engine::acs::ComponentKey>) {});
	}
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
