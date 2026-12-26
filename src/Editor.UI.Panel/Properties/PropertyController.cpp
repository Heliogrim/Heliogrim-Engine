#include "PropertyController.hpp"

#include "PropertyModel.hpp"
#include "PropertyView.hpp"

using namespace hg::editor::ui;
using namespace hg;

PropertyController::PropertyController(ref<EditorUiModel> editor_) :
	_editor(editor_),
	_model(),
	_view(),
	_selectSubscribe(
		editor_.scene.selected.subscribe(
			[&](const auto& selection_) {
				if (_view != nullptr) {
					_model->changeSubject(selection_, _view->main);
				}
			}
		)
	) {}

PropertyController::~PropertyController() {
	::hg::move(_selectSubscribe).unsubscribe();
}

void PropertyController::setup(mref<PropertyOptions> options_) {
	_model = makePropertyModel(::hg::move(options_.service));
	_view = makePropertyView(*this, _model->sections());
}

ref<const PropertyModel> PropertyController::getModel() const noexcept {
	return *_model;
}

ref<const PropertyView> PropertyController::getView() const noexcept {
	return *_view;
}

UniquePtr<PropertyController> editor::ui::makeProperty(mref<PropertyOptions> options_) {
	auto controller = make_uptr<PropertyController>(options_.editorUiModel);
	controller->setup(::hg::move(options_));
	return controller;
}
