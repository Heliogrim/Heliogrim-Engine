#include "NativeWindow.hpp"

using namespace hg::engine::platform;
using namespace hg;

NativeWindow::NativeWindow() = default;

ref<const decltype(NativeWindow::_geometryEmitter)> NativeWindow::geometryEmitter() const noexcept {
	return _geometryEmitter;
}

ref<decltype(NativeWindow::_geometryEmitter)> NativeWindow::geometryEmitter() noexcept {
	return _geometryEmitter;
}

cref<decltype(NativeWindow::_resizeEmitter)> NativeWindow::resizeEmitter() const noexcept {
	return _resizeEmitter;
}

ref<decltype(NativeWindow::_resizeEmitter)> NativeWindow::resizeEmitter() noexcept {
	return _resizeEmitter;
}
