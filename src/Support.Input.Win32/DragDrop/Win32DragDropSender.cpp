#include "Win32DragDropSender.hpp"

#include <Engine.Common/__macro.hpp>

#include "Win32DragDropObject.hpp"

import Engine.Async;
import Engine.Core;
import Engine.Logging;
import Engine.Platform;
import Engine.Scheduler;

using namespace hg::engine::input;
using namespace hg;

Win32DragDropSender::Win32DragDropSender() :
	DragDropSender(),
	_grfKeyState(NULL),
	_cur(nullptr),
	_useCount(1uL) {}

Win32DragDropSender::~Win32DragDropSender() noexcept = default;

void Win32DragDropSender::setup() {}

void Win32DragDropSender::destroy() {}

void Win32DragDropSender::dispatchDragDrop() {
	// startDragDrop tidies on every path; the guard only releases `_cur` when a stopped thread destroys the item unrun.
	using tidy_guard = std::unique_ptr<this_type, decltype([](ptr<this_type> self_) { self_->tidyDragDrop(); })>;
	engine::Platform::get()->platformThread().postDetached(
		[guard = tidy_guard { this }]() mutable {
			// Disarm first: a later destruction must not tidy a `_cur` set by a newer send.
			guard.release()->startDragDrop();
		}
	);
}

void Win32DragDropSender::startDragDrop() {

	#define IS_DOWN(Key_) (GetKeyState(Key_) & 0x8000)
	#define IS_DOT(Key_) (GetKeyState(Key_) & 0x8001)
	#define IS_TOGGLE(Key_) (GetKeyState(Key_) & 0x0001)
	#define IS_UP(Key_) (GetKeyState(Key_) == 0x0)

	// We need to capture current grfKeyState to track changes
	decltype(_grfKeyState) baseState {};
	if (IS_DOWN(VK_CONTROL)) {
		baseState |= MK_CONTROL;
	}

	if (IS_DOWN(VK_SHIFT)) {
		baseState |= MK_SHIFT;
	}

	if (GetKeyState(VK_MENU) & 0x8000/* ALT */) {
		baseState |= MK_ALT;
	}

	if (IS_DOWN(VK_LBUTTON)) {
		baseState |= MK_LBUTTON;
	}

	if (IS_DOWN(VK_MBUTTON)) {
		baseState |= MK_MBUTTON;
	}

	if (IS_DOWN(VK_RBUTTON)) {
		baseState |= MK_RBUTTON;
	}

	_grfKeyState = baseState;

	#undef IS_DOWN
	#undef IS_DOT
	#undef IS_TOGGLE
	#undef IS_UP

	/**/

	DWORD resEffect { NULL };
	platform::dragActive().store(true);
	// pairs with the fence in nudgeDragCapture: either stop() sees the flag or this load sees the close
	std::atomic_thread_fence(std::memory_order_seq_cst);
	// stop() before capture: its wake found no capture window to nudge
	if (async::AffineThread::current()->stopping()) {
		platform::dragActive().store(false, std::memory_order_release);
		tidyDragDrop();
		return;
	}

	const auto result = DoDragDrop(static_cast<ptr<Win32DragDropObject>>(_cur), this, DROPEFFECT_COPY, &resEffect);
	platform::dragActive().store(false, std::memory_order_release);

	if (result == DRAGDROP_S_CANCEL) {
		tidyDragDrop();
		return;
	}

	if (result == S_OK || result == DRAGDROP_S_DROP) {
		tidyDragDrop();
		return;
	}

	if (result == E_UNEXPECTED || result) {
		tidyDragDrop();
		return;
	}
}

void Win32DragDropSender::tidyDragDrop() {

	if (not _cur) {
		return;
	}

	if (static_cast<ptr<Win32DragDropObject>>(_cur)->useCount() >= 1uL) {
		IM_CORE_WARN("Cannot cleanup drag-drop process due so missing resource usage releases");
		// TODO: The object is deleted although COM may still hold references to it.
	}

	delete _cur;
	_cur = nullptr;
}

void Win32DragDropSender::sendDragFiles(Vector<string> paths_) {

	if (_cur != nullptr) {
		IM_CORE_ERROR("Cannot send another file(set) via drag/clipboard sender while still in progress.");
		return;
	}

	_cur = new Win32DragDropObject();
	_cur->storeFiles(paths_);
	static_cast<ptr<Win32DragDropObject>>(_cur)->AddRef();

	/**/
	dispatchDragDrop();
}

void Win32DragDropSender::sendDragText(cref<string> text_) {

	if (_cur != nullptr) {
		IM_CORE_ERROR("Cannot send another text via drag/clipboard sender while still in progress.");
		return;
	}

	_cur = new Win32DragDropObject();
	_cur->storeText(text_);
	static_cast<ptr<Win32DragDropObject>>(_cur)->AddRef();

	/**/
	dispatchDragDrop();
}

HRESULT Win32DragDropSender::QueryInterface(const IID& riid, void** ppvObject_) {

	if (riid == IID_IUnknown) {
		*ppvObject_ = static_cast<ptr<IUnknown>>(this);
		return S_OK;
	}

	if (riid == IID_IDropSource) {
		*ppvObject_ = static_cast<ptr<IDropSource>>(this);
		return S_OK;
	}

	return E_NOINTERFACE;
}

ULONG Win32DragDropSender::AddRef() {
	return ++_useCount;
}

ULONG Win32DragDropSender::Release() {
	return --_useCount;
}

HRESULT Win32DragDropSender::QueryContinueDrag(const BOOL fEscapePressed_, const DWORD grfKeyState_) {

	if (fEscapePressed_ || async::AffineThread::current()->stopping()) {
		return DRAGDROP_S_CANCEL;
	}

	if (_grfKeyState != grfKeyState_) {
		_grfKeyState = NULL;
		return DRAGDROP_S_DROP;
	}

	return S_OK;
}

HRESULT Win32DragDropSender::GiveFeedback([[maybe_unused]] DWORD dwEffect_) {
	return DRAGDROP_S_USEDEFAULTCURSORS;
}
