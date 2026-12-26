#include "WindowManager.hpp"

#include <Engine.Common/__macro.hpp>

#include "BoundWindow.hpp"
#include "Reflow.hpp"
#include "Window.hpp"
#include "Module/Reflow.hpp"

import Engine.Common;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.Render;
import Engine.Graphics.Scene;
import Engine.Input;
import Engine.Logging;
import Engine.Platform;
import Engine.Render.Scene;
import Engine.Scene;

using namespace hg::engine::reflow;
using namespace hg;

cref<sptr<WindowManager::this_type>> WindowManager::get() {
	return _instance;
}

cref<sptr<WindowManager::this_type>> WindowManager::make() {
	if (!_instance) {
		_instance = sptr<WindowManager>(new WindowManager());
		_instance->setup();
	}
	return _instance;
}

void WindowManager::destroy() {
	_instance.reset();
}

sptr<WindowManager> WindowManager::_instance = nullptr;

WindowManager::WindowManager() = default;

WindowManager::~WindowManager() {
	tidy();
}

void WindowManager::setup() {

	auto input = engine::Input::get();
	auto& emitter = input->emitter();

	/**/

	auto listen = [this, &emitter]<typename Event_>(auto&& fnc_) {
		const auto handle = emitter.on<Event_>(std::forward<decltype(fnc_)>(fnc_));
		_unsubscribeEvents.emplace_back(
			[handle] {
				auto& emitter = engine::Input::get()->emitter();
				emitter.remove<Event_>(handle);
				emitter.waitIdle<Event_>(handle);
			}
		);
	};

	listen.operator()<input::event::MouseButtonEvent>(
		[this](const auto& event_) {
			auto wnd { resolveWindow(event_._pointer) };
			// route() redirects to the capture's window; outside every window the capture or press still owns the release.
			if (wnd == nullptr) {
				wnd = pointerOwner();
			}
			if (wnd) {
				route(wnd, event_);
			}
		}
	);
	listen.operator()<input::event::MouseMoveEvent>(
		[this](const auto& event_) {
			// route() redirects to the capture's window; route once so the capturer does not see the move twice.
			if (const auto capturer = captured(); capturer != nullptr && capturer->root() != nullptr) {
				route(std::static_pointer_cast<Window>(capturer->root()), event_);
				return;
			}

			const auto prevWnd { resolveWindow(event_._pointer - event_._delta) };
			const auto nextWnd { resolveWindow(event_._pointer) };

			if (prevWnd && prevWnd != nextWnd) {
				route(prevWnd, event_);
			}

			if (nextWnd) {
				route(nextWnd, event_);
			}
		}
	);
	listen.operator()<platform::PlatformMouseLeaveEvent>(
		[this](const auto& event_) {
			const auto left = FindIf(
				_windows,
				[&event_](const auto& entry_) { return entry_->window->nativeWindow() == event_.window; }
			);
			if (left != _windows.end()) {
				// A copy, a leave handler may close the window.
				const auto wnd = (*left)->window;
				clearHover(wnd);
			}
		}
	);
	listen.operator()<input::event::MouseWheelEvent>(
		[this](const auto& event_) {
			const auto wnd { resolveWindow(event_._pointer) };
			if (wnd) {
				route(wnd, event_);
			}
		}
	);
	listen.operator()<input::event::DragDropEvent>(
		[this](const auto& event_) {
			const auto wnd { resolveWindow(event_._pointer) };
			if (wnd) {
				route(wnd, event_);
			}
		}
	);

	const auto routeToFocused = [this](const auto& event_) {

		sptr<Window> wnd { nullptr };
		for (const auto& entry : _focusOrder) {
			if (not entry.expired()) {
				wnd = entry.lock();
				break;
			}
		}

		if (wnd != nullptr) {
			route(wnd, event_);
		}
	};
	listen.operator()<input::event::KeyboardEvent>(routeToFocused);
	listen.operator()<input::event::TextInputEvent>(routeToFocused);
}

void WindowManager::tidy() {

	if (const auto input = engine::Input::get(); input.has_value()) {
		for (const auto& unlisten : _unsubscribeEvents) {
			unlisten();
		}
	}
	_unsubscribeEvents.clear();

	_focusOrder.clear();

	if (_windows.empty()) {
		return;
	}

	/**/

	Vector<sptr<Window>> left {};
	left.reserve(_windows.size());

	for (const auto& bound : _windows) {
		left.push_back(bound->window);
	}

	/**/

	for (auto&& entry : left) {
		destroyWindow(std::move(entry));
	}

}

sptr<Window> WindowManager::resolveWindow(cref<math::ivec2> position_) const noexcept {

	const math::vec2 pos { static_cast<float>(position_.x), static_cast<float>(position_.y) };
	for (const auto& entry : _windows) {

		const auto* const wnd { entry->window.get() };
		if (intersects(wnd->getLayoutState().layoutOffset, wnd->getLayoutState().layoutSize, pos)) {
			return entry->window;
		}
	}

	return nullptr;
}

nmpt<engine::render::RenderSceneSystem> WindowManager::resolveRenderSystem(cref<sptr<Window>> window_) {

	const auto iter = std::ranges::find_if(
		_windows,
		[window_](cref<uptr<BoundWindow>> entry_) {
			return entry_->window == window_;
		}
	);

	if (iter == _windows.end()) {
		return nullptr;
	}

	return iter->get()->renderTarget->getSceneView()->getRenderSceneSystem();
}

void WindowManager::handleWindowResize(const ptr<BoundWindow> wnd_, cref<math::ivec2> nextSize_) const {

	if (
		math::ivec2 { wnd_->window->getClientSize() } == nextSize_ &&
		math::ivec2 { wnd_->surface->swapchain()->extent() } == nextSize_
	) {
		return;
	}

	/**/

	// Attention: Vulkan requires that a single surface can only be bound by exactly one swapchain, so we need to cleanup before re-creating
	auto graphics = engine::Graphics::get();
	const auto transitioned = graphics->getSceneManager()->transitionToTarget(
		*wnd_->surface,
		clone(wnd_->surface->swapchain()),
		[wnd_, graphics](mref<smr<graphics::Swapchain>> prev_) {
			::hg::move(prev_)->destroy();

			auto next = make_smr<graphics::VkSurfaceSwapchain>(wnd_->surface);
			next->setup(graphics->getCurrentDevice());

			wnd_->surface->setSwapchain(clone(next));
			wnd_->window->setClientSize(math::vec2 { next->extent() });

			return next;
		}
	);

	// The previous resize is still being picked up by the render passes: retry next input tick. The rebuilt swapchain takes the surface's
	// current extent, so the retry converges on the final size even if this one is stale.
	if (not transitioned) {
		engine::Input::get()->bufferEvent(
			platform::PlatformResizeEvent::typeId,
			make_uptr<platform::PlatformResizeEvent>(wnd_->surface->getNativeWindow().get(), nextSize_)
		);
	}
}

void WindowManager::onWindowFocusChanged(ref<const sptr<Window>> window_) {

	if (not _focusOrder.empty()) {

		if (not _focusOrder.back().expired() && _focusOrder.back().lock() == window_) {
			return;
		}

		auto where = std::ranges::remove_if(
			_focusOrder,
			[window_](const auto& entry_) {
				if (entry_.expired()) {
					return true;
				}

				const auto wnd { entry_.lock() };
				return wnd == window_;
			}
		);

		_focusOrder.erase(where.begin(), where.end());
	}

	_focusOrder.push_back(window_);
}

void WindowManager::destroyWindow(mref<sptr<Window>> window_) {

	const auto wnd = std::move(window_);
	wnd->setDataWatcher(None);
	wnd->setBindingScheduler(nullptr);

	const auto iter {
		std::find_if(
			_windows.begin(),
			_windows.end(),
			[wnd](const auto& entry_) {
				return entry_.get()->window == wnd;
			}
		)
	};

	if (iter == _windows.end()) {
		// Shared pointer will destroy itself and we don't hold a reference
		::hg::breakpoint();
		return;
	}

	auto bound = std::move(*iter);
	_windows.erase(iter);
	unregisterWindow(wnd.get());
	// The native window dies with the surface below, a later raise must not reach it.
	wnd->setNativeWindow(nullptr);

	/**/

	auto& resizeEmitter = bound->surface->getNativeWindow()->resizeEmitter();
	resizeEmitter.remove(bound->resizeListen);
	resizeEmitter.waitIdle(bound->resizeListen);

	/**/

	auto platform = engine::Platform::get();
	auto gfx = engine::Graphics::get();

	#ifdef _DEBUG
	if (wnd.use_count() > 2) {
		// We have 2 references, one is incoming and one at the bound object
		IM_DEBUG_LOG("Trying to destroy window which is still referenced multiple times.");
	}
	#endif

	bound->renderTarget->setActive(false);
	gfx->getSceneManager()->dropPrimaryTarget(bound->renderTarget);

	bound->renderTarget.reset();
	gfx->getSurfaceManager()->destroySurface(std::move(bound->surface));

	bound.reset();

	/**/
	#ifdef _DEBUG
	if (wnd.use_count() > 1) {
		// We should just have one instance, which is incoming
		IM_DEBUG_LOG("Trying to destroy window which is still referenced multiple times.");
	}
	#endif
}

sptr<Window> WindowManager::requestWindow(
	string_view title_,
	cref<math::ivec2> size_,
	const platform::WindowFrame frame_,
	const wptr<Window> parent_,
	string_view renderer_,
	nmpt<scene::SceneBase> renderableScene_
) {

	nmpt<engine::render::RenderSceneSystem> renderSystem = nullptr;

	if (renderableScene_ != nullptr) {
		renderSystem = renderableScene_->getSceneSystem<render::RenderSceneSystem>();

	} else {
		renderSystem = resolveRenderSystem(parent_.lock());
	}

	if (renderSystem == nullptr) {
		IM_CORE_ERROR("Tried to create new window without providing any resolvable scene.");
		return nullptr;
	}

	/**/

	auto platform = engine::Platform::get();
	auto gfx = engine::Graphics::get();
	auto& reflow = *static_cast<const ptr<Reflow>>(Engine::getEngine()->getModules().getSubModule(ReflowDepKey));

	auto window = await(platform->makeNativeWindow(title_, math::Extent2i32 { size_.x, size_.y }, frame_));
	::hg::assertrt(window.has_value() && *window != nullptr);
	auto nativeWindow = std::move(*window);

	/**/

	auto surface = gfx->getSurfaceManager()->makeSurface(std::move(nativeWindow));
	surface->setup();

	auto swapchain = make_smr<graphics::VkSurfaceSwapchain>(surface);
	swapchain->setup(gfx->getCurrentDevice());

	surface->setSwapchain(clone(swapchain));
	const auto surfaceExtent = swapchain->extent();

	/**/

	auto device = gfx->getCurrentDevice();
	auto driver = gfx->getDriver(renderer_, std::nothrow);

	if (driver.empty()) {

		swapchain->destroy();
		surface->destroy();
		(void)await(platform->destroyNativeWindow(std::move(nativeWindow)));

		IM_CORE_ERROR("Requested new window with invalid renderer.");
		return nullptr;
	}

	auto sceneView = make_smr<graphics::scene::SceneView>(nullptr, renderSystem);

	/**/

	auto renderTarget = make_smr<graphics::RenderTarget>(std::move(device), std::move(driver));

	renderTarget->transitionToSceneView(std::move(sceneView));
	[[maybe_unused]] auto targetTransition = renderTarget->transitionToTarget(
		*surface,
		[swapchain]([[maybe_unused]] mref<smr<graphics::Swapchain>> prev_) { return ::hg::move(swapchain); }
	);

	renderTarget->setup();
	renderTarget->setActive(true);

	/**/

	gfx->getSceneManager()->addPrimaryTarget(clone(renderTarget));

	/**/

	auto wnd { make_sptr<Window>() };
	wnd->setNativeWindow(surface->getNativeWindow().get());
	auto bound {
		make_uptr<BoundWindow>(
			std::move(renderTarget),
			surface,
			wnd,
			~0
		)
	};

	/**/

	bound->resizeListen = surface->getNativeWindow()->resizeEmitter().on(
		[this, wnd = bound.get()](cref<engine::platform::PlatformResizeEvent> event_) {
			handleWindowResize(wnd, event_.getNextSize());
		}
	);

	wnd->setClientSize(math::vec2 { surfaceExtent });
	wnd->setDataWatcher(Some(reflow.getDataWatcher()));
	wnd->setBindingScheduler(std::addressof(reflow.getBindingScheduler()));

	/**/

	_windows.emplace_back(std::move(bound));
	registerWindow(wnd);
	return wnd;
}
