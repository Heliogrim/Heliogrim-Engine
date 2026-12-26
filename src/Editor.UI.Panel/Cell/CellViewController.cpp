#include "CellViewController.hpp"

#include "CellViewModel.hpp"
#include "CellViewView.hpp"

import Editor.UI.Main;
import Engine.Cell;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Reflow;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

CellViewController::CellViewController(ref<EditorUiModel> editor_) :
	_editor(editor_),
	_model(),
	_view() {
	if (const auto engine = engine::Engine::getEngine(); engine != nullptr) {
		_universeRemoveHook = engine->getEmitter().on<engine::core::UniverseRemoveEvent>(
			[this](ref<const engine::core::UniverseRemoveEvent> event_) {
				if (_model != nullptr && event_.getUniverse() != nullptr) {
					_model->forgetUniverse(*event_.getUniverse());
				}
			}
		);
	}
}

CellViewController::~CellViewController() {
	if (const auto engine = engine::Engine::getEngine(); engine != nullptr && _universeRemoveHook != 0uLL) {
		engine->getEmitter().remove<engine::core::UniverseRemoveEvent>(_universeRemoveHook);
	}

	/* The panel may outlive the controller, so the watch which refers to it is replaced. */
	if (_view != nullptr) {
		watch(*_view->main, "instance", _editor.scene.instance.source(), [](const auto&) {});
	}
}

void CellViewController::setup(mref<CellViewOptions>) {
	_view = makeCellViewView(*this);
	_model = make_uptr<CellViewModel>();
	watch(*_view->main, "instance", _editor.scene.instance.source(), [this](const auto&) { bindCellStreaming(); });
	bindCellStreaming();
}

void CellViewController::onSelectLayer(const engine::cell::LayerId layer_) {
	_model->selectLayer(layer_);
	redraw();
}

void CellViewController::onInspect(const bool inspect_) {
	_model->setInspect(inspect_);
	redraw();
}

void CellViewController::onPin(const engine::cell::CellKey key_) {
	_model->pin(key_);
}

void CellViewController::onUnpin(const engine::cell::CellKey key_) {
	_model->unpin(key_);
}

void CellViewController::onRefresh() {
	_model->refresh();
	bindCellStreaming();
}

ref<const CellViewModel> CellViewController::getModel() const noexcept {
	return *_model;
}

ref<const CellViewView> CellViewController::getView() const noexcept {
	return *_view;
}

void CellViewController::bindCellStreaming() {
	const auto& scene = _editor.scene.instance.value();
	auto cellStreaming = ptr<engine::cell::CellStreaming> { nullptr };
	if (scene.is<nmpt<engine::core::Universe>>()) {
		const auto universe = scene.as<nmpt<engine::core::Universe>>();
		if (universe != nullptr && universe->hasCellStreaming()) {
			cellStreaming = std::addressof(universe->getCellStreaming());
		}
	}

	/* Setting it again would drop the selected layer. */
	if (cellStreaming != _model->cellStreaming()) {
		_model->setCellStreaming(cellStreaming);
	}

	redraw();
}

void CellViewController::redraw() {
	_view->display(*_model);
}

UniquePtr<CellViewController> editor::ui::makeCellView(CellViewOptions options_) {
	auto controller = make_uptr<CellViewController>(options_.editorUiModel);
	controller->setup(::hg::move(options_));
	return controller;
}
