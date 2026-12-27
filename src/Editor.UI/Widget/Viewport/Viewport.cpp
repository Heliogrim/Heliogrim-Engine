#include "Viewport.hpp"

#if TRUE
#endif

#include <Engine.Common/__macro.hpp>

import Engine.Asserts;
import Engine.Common;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.Render;
import Engine.Graphics.Scene;
import Engine.Logging;
import Engine.Reflow;
import Engine.Render.Scene;
import Engine.Render.Scene.Model;
import Engine.Scene;
import Heliogrim;
import Heliogrim.Actors;

using namespace hg::engine::reflow;
using namespace hg;

Viewport::Viewport() :
	Widget(),
	Atom(
		{},
		{
			BoxLayoutAttributes {
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				ReflowUnit { ReflowUnitType::eAuto, 0.F },
				0.F, 1.F,
				/**/
				Padding { 0.F },
				ReflowPlacement::eMiddleCenter
			}
		},
		{}
	),
	_swapChain(nullptr),
	_renderTarget(nullptr),
	_currentSwapChainImage(),
	_currentImageSignal(nullptr),
	_currentImageWaits(),
	_renderer(),
	_cameraActor(),
	_uvs(
		{
			math::vec2 { 0.F, 0.F },
			math::vec2 { 1.F, 0.F },
			math::vec2 { 1.F, 1.F },
			math::vec2 { 0.F, 1.F }
		}
	),
	_viewSize(),
	_viewListen(),
	_aspectRatio(0.F),
	_aspectPending(false) {
	bindAttributeOwner(this);
}

Viewport::~Viewport() {
	tidy();
}

string Viewport::getTag() const noexcept {
	return std::format(R"(Viewport <{:#x}>)", reinterpret_cast<u64>(this));
}

bool Viewport::shouldTick() const noexcept {
	return true;
}

void Viewport::tick() {
	Widget::tick();

	if (_cameraUniverse != nullptr && getCameraActor() != nullptr) {
		updateCameraWithCtrl();
	}

	/**/

	if (auto* const camera = getCameraActor(); _aspectPending && camera != nullptr) {
		camera->getCameraComponent()->setAspectRatio(_aspectRatio);
		_aspectPending = false;
	}

	/**/

	if (_currentImageSignal != nullptr) {
		::hg::breakpoint();
	}

	/**/

	smr<graphics::Texture> image {};
	vk::Semaphore imageSignal {};
	Vector<vk::Semaphore> imageWaits {};

	const auto result { _swapChain->consumeNext(image, imageSignal, imageWaits) };
	if (not result) {
		IM_CORE_ERROR("Skipping viewport draw due to missing next swapchain frame.");

		_currentSwapChainImage = nullptr;
		_currentImageSignal = nullptr;
		_currentImageWaits.clear();
		return;
	}

	/**/

	_currentSwapChainImage = std::move(image);
	_currentImageSignal = reinterpret_cast<_::VkSemaphore>(imageSignal.operator VkSemaphore());

	_currentImageWaits.clear();
	for (auto&& wait : imageWaits) {
		_currentImageWaits.emplace_back(reinterpret_cast<_::VkSemaphore>(wait.operator VkSemaphore()));
	}
}

void Viewport::tidy() {
	// Runs between frames at stop, else inside CorePipeline::Teardown, so no other stage uses the RenderSceneManager.
	if (_renderTarget != nullptr) {
		const auto gfx = engine::Graphics::get();
		const auto sceneManager = gfx.has_value() ? gfx->getSceneManager() : nullptr;
		if (sceneManager != nullptr) {
			const auto targets = sceneManager->selectPrimaryTargets(
				[this](ref<const smr<engine::graphics::RenderTarget>> target_) {
					return target_.get() == _renderTarget.get();
				}
			);
			for (auto&& target : targets) {
				target->setActive(false);
				sceneManager->dropPrimaryTarget(target);
			}
		}
		_renderTarget = nullptr;
	}

	// The image and semaphores belong to the swapchain; drop them before it may die.
	_currentSwapChainImage = nullptr;
	_currentImageSignal = nullptr;
	_currentImageWaits.clear();
	_swapChain.reset();

	/**/

	_viewListen.clear();
	_viewListen.shrink_to_fit();
}

smr<engine::graphics::Swapchain> Viewport::getSwapchain() const noexcept {
	return clone(_swapChain);
}

bool Viewport::hasMountedRenderTarget() const noexcept {
	return _renderTarget != nullptr;
}

const non_owning_rptr<CameraActor> Viewport::getCameraActor() const noexcept {
	auto camera = _cameraActor.get();
	return camera.has_value() ? std::addressof(camera.value()) : nullptr;
}

void Viewport::setViewportTarget(StringView renderer_, Universe universe_, const ActorRef<CameraActor> camera_) {
	_renderer = std::move(renderer_);
	_cameraUniverse = universe_.unwrap();
	_cameraActor = camera_;
	// A camera set after the last resize needs the current ratio too.
	_aspectPending = _aspectRatio > 0.F;
}

void Viewport::updateCameraWithCtrl() {

	auto* const camera = getCameraActor();
	// shortcut: writes the camera actor from the UI/input stage, move camera control into the actor tick
	auto rtf = camera->getRootComponent()->getLocalTransform();
	ref<const Transform> ctf = camera->getCameraComponent()->getLocalTransform();
	const auto factor = (_cameraControls.boost ? 20.F : 5.F) * core::Timing::getDeltaTime();

	auto delta = math::fvec3 { 0.F };

	/**/

	if (_cameraControls.forward && not _cameraControls.backward) {

		const auto rotator = math::Rotator::combine(rtf.rotator(), ctf.rotator());
		auto rfwd = rotator.into().__forward();
		rfwd.x *= -1.F;

		delta += rfwd.normalize();
	}

	if (_cameraControls.left && not _cameraControls.right) {

		auto rlwd = -rtf.rotator().into()._left();
		delta += rlwd.normalize();
	}

	if (not _cameraControls.forward && _cameraControls.backward) {

		const auto rotator = math::Rotator::combine(rtf.rotator(), ctf.rotator());
		auto rbwd = -rotator.into().__forward();
		rbwd.x *= -1.F;

		delta += rbwd.normalize();
	}

	if (not _cameraControls.left && _cameraControls.right) {

		auto rrwd = rtf.rotator().into()._left();

		delta += rrwd.normalize();
	}

	if (_cameraControls.up && not _cameraControls.down) {
		delta += math::vec3_up;
	}

	if (not _cameraControls.up && _cameraControls.down) {
		delta += math::vec3_down;
	}

	/**/

	if (not delta.zero()) {
		rtf.setLocation(math::Location(rtf.location().into() + delta.normalize() * factor));
		camera->getRootComponent()->setLocalTransform(rtf);
	}
}

math::uivec2 Viewport::actualViewExtent() const noexcept {
	if (_viewSize.allZero()) {
		const auto padding = getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		return math::uivec2 {
			static_cast<u32>(_layoutState.layoutSize.x - (padding.x + padding.z)),
			static_cast<u32>(_layoutState.layoutSize.y - (padding.y + padding.w))
		};
	}

	return _viewSize;
}

bool Viewport::viewHasChanged() const noexcept {
	if (!_swapChain) {
		return true;
	}

	const auto size = math::compMax<u32>(actualViewExtent(), math::uivec2 { 1uL });
	return _swapChain->extent() != size;
}

void Viewport::handleViewListener(cref<smr<graphics::VkSwapchain>> prev_, cref<smr<graphics::VkSwapchain>> next_) {
	for (const auto& fnc : _viewListen) {
		fnc(clone(prev_), clone(next_));
	}
}

smr<engine::graphics::VkSwapchain> Viewport::buildNextView(cref<math::uivec2> extent_) const {

	auto next = make_smr<graphics::VkSwapchain>();

	next->setExtent(extent_);
	next->setFormat(graphics::TextureFormat::eB8G8R8A8Unorm);
	next->setDesiredImages(2uL);

	const auto device = engine::Graphics::get()->getCurrentDevice();
	next->setup(device);

	return next;
}

void Viewport::remountRenderTarget() {

	// Warning: Temporary Internal Linking

	auto gfx = engine::Graphics::get();
	auto* const manager = gfx->getSceneManager();

	auto driver = gfx->getDriver(_renderer, std::nothrow);
	if (driver.empty()) {
		IM_CORE_ERROR("Viewport requested a render target with an invalid renderer.");
		return;
	}

	const auto* const coreUniverse = _cameraUniverse.get();
	const auto coreScene = coreUniverse->getScene();

	auto view = smr<const hg::engine::graphics::scene::SceneView> { nullptr };

	auto* const camera = getCameraActor();
	if (camera == nullptr) {
		return;
	}

	const auto renderSystem = coreScene->getSceneSystem<render::RenderSceneSystem>();
	renderSystem->getRegistry().forEach<render::CameraModel>(
		[owner = camera->getCameraComponent(), &view](const auto& model_) {
			if (model_.owner() == owner) {
				view = model_.getSceneView();
			}
		}
	);

	/**/

	if (view.empty()) {
		return;
	}

	/**/

	auto renderTarget = make_smr<graphics::RenderTarget>(gfx->getCurrentDevice(), std::move(driver));
	[[maybe_unused]] const auto targetTransition = renderTarget->transitionToTarget(clone(_swapChain));
	renderTarget->transitionToSceneView(std::move(view));

	renderTarget->setup();
	renderTarget->setActive(true);

	/**/

	_renderTarget = renderTarget.get();
	manager->addPrimaryTarget(std::move(renderTarget));
}

void Viewport::rebuildView() {

	// Error: Will cause nullpointer exceptions
	// TODO: Introduce Empty/Null-Swapchain or deal with zero-dimension case
	auto extent { actualViewExtent() };
	if (extent.anyZero()) {
		IM_CORE_WARNF(
			"Tried to rebuild Swapchain for Viewport (`{:#x}`) with zero dimension.",
			reinterpret_cast<volatile ptrdiff_t>(this)
		);
		extent = math::compMax<u32>(extent, math::uivec2 { 1uL });
	}

	auto next = buildNextView(extent);

	/**/

	// Plain members: tick runs in ReflowFlowStage, before RenderTickStage, and frames do not overlap.
	// The call at editor start runs before the viewport is attached.
	_aspectRatio = static_cast<float>(extent.x) / static_cast<float>(extent.y);
	_aspectPending = true;

	/**/

	handleViewListener(_swapChain, next);
	_swapChain = std::move(next);
}

void Viewport::resizeView(cref<math::uivec2> extent_) {
	_viewSize = extent_;
}

void Viewport::addResizeListener(
	mref<std::function<void(mref<smr<graphics::VkSwapchain>>, mref<smr<graphics::VkSwapchain>>)>> fnc_
) {
	_viewListen.push_back(std::move(fnc_));
}

void Viewport::removeResizeListener() {
	::hg::todo_panic();
}

const ptr<const NullChildren> Viewport::children() const {
	return get_null_children();
}

void Viewport::render(const ptr<ReflowCommandBuffer> cmd_) {

	if (_layoutState.layoutSize.anyZero()) {
		return;
	}

	// Warning: We need the actual layout size, so hoisting into the tick function is not possible
	auto& mutSelf = const_cast<ref<this_type>>(*this);

	if (viewHasChanged()) {
		// the held image and semaphores belong to the old swapchain, which may die in rebuildView()
		mutSelf._currentSwapChainImage = nullptr;
		mutSelf._currentImageSignal = nullptr;
		mutSelf._currentImageWaits.clear();
		mutSelf.rebuildView();

		/*
		if (gfx->_renderTarget->ready()) {
		    gfx->_renderTarget->rebuildPasses(_swapChain.get());
		} else {
		    gfx->_renderTarget->use(_swapChain.get());
		    gfx->_renderTarget->buildPasses(_camera.get());
		}
		 */
	}

	if (_renderTarget == nullptr) {
		mutSelf.remountRenderTarget();
	}

	/**/

	const auto& box = getLayoutAttributes();
	const auto padding = box.valueOf<attr::BoxLayout::padding>();

	const auto offset = _layoutState.layoutOffset + math::fvec2 { padding.x, padding.y };
	const auto size = _layoutState.layoutSize - math::fvec2 { padding.x + padding.z, padding.y + padding.w };

	if (_currentSwapChainImage.empty()) {
		return;
	}

	/**/

	_currentSwapChainImage->buffer()._vkLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

	cmd_->drawImageAsync(
		math::vec2 { offset.x, offset.y },
		_uvs[0],
		math::vec2 { offset.x + size.x, offset.y },
		_uvs[1],
		math::vec2 { offset.x + size.x, offset.y + size.y },
		_uvs[2],
		math::vec2 { offset.x, offset.y + size.y },
		_uvs[3],
		_currentSwapChainImage.get(),
		_currentImageWaits.empty() ? nullptr : _currentImageWaits.back(),
		_currentImageSignal,
		{
			ReflowAlphaMode::eNone,
			engine::color { 255.F, 255.F, 255.F, 255.F }
		}
	);

	// Error: This will break any asynchronous processing
	mutSelf._currentImageWaits.clear();
	mutSelf._currentImageSignal = nullptr;
}

PrefetchSizing Viewport::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {

	const auto& box = getLayoutAttributes();

	return algorithm::prefetch(
		axis_,
		{
			.mainAxis = ReflowAxis::eXAxis,
			.min = algorithm::unitAbsMin(box.valueOf<attr::BoxLayout::minWidth>(), box.valueOf<attr::BoxLayout::minHeight>()),
			.max = algorithm::unitAbsMax(box.valueOf<attr::BoxLayout::maxWidth>(), box.valueOf<attr::BoxLayout::maxHeight>()),
			.gapping = { 0.F, 0.F },
			.padding = box.valueOf<attr::BoxLayout::padding>()
		},
		get_null_children()
	);
}

PassPrefetchSizing Viewport::passPrefetchSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) const {

	const auto& box = getLayoutAttributes();
	return {
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::minWidth>(),
			box.valueOf<attr::BoxLayout::minHeight>(),
			passState_.referenceSize,
			passState_.prefetchMinSize
		),
		math::compMax(
			algorithm::nextUnit(
				box.valueOf<attr::BoxLayout::minWidth>(),
				box.valueOf<attr::BoxLayout::minHeight>(),
				passState_.referenceSize,
				passState_.prefetchSize
			),
			passState_.prefetchSize
		),
		algorithm::nextUnit(
			box.valueOf<attr::BoxLayout::maxWidth>(),
			box.valueOf<attr::BoxLayout::maxHeight>(),
			passState_.referenceSize,
			algorithm::unitAbsMax(
				box.valueOf<attr::BoxLayout::maxWidth>(),
				box.valueOf<attr::BoxLayout::maxHeight>()
			)
		)
	};
}

math::fvec2 Viewport::computeReferenceSize(ReflowAxis axis_) const {
	return math::vec2_zero;
}

void Viewport::computeSizing(ReflowAxis axis_, ref<const ReflowPassState> passState_) {}

void Viewport::applyLayout(ref<ReflowState> state_) {}

math::fvec2 Viewport::getShrinkFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>()
	};
}

math::fvec2 Viewport::getGrowFactor() const noexcept {
	return {
		getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(),
		getLayoutAttributes().valueOf<attr::BoxLayout::heightGrow>()
	};
}

bool Viewport::isFocusable() const noexcept {
	return true;
}

EventReply Viewport::invokeOnFocus(cref<FocusEvent> event_) {
	_state.set(WidgetStateFlagBits::eFocus);
	markAsPending(false, true);
	return EventResponse::eConsumed;
}

EventReply Viewport::invokeOnBlur(cref<FocusEvent> event_) {

	_cameraControls.forward = false;
	_cameraControls.left = false;
	_cameraControls.backward = false;
	_cameraControls.right = false;
	_cameraControls.up = false;
	_cameraControls.down = false;
	_cameraControls.boost = false;

	/**/

	_state.unset(WidgetStateFlagBits::eFocus);
	markAsPending(false, true);
	return EventResponse::eConsumed;
}

EventReply Viewport::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	// Viewport is a leaf, so focus state means it is the window's focus target.
	if (not _state.isFocus()) {
		return EventResponse::eUnhandled;
	}

	// Early exit on ESC Key to drop focus and ctrl
	if (event_._key == '\x1B') {
		// Blur through the router so its focus target matches; invokeOnBlur clears eFocus and the camera controls.
		WindowManager::get()->blur(std::static_pointer_cast<Window>(root()));
		return EventResponse::eConsumed;
	}

	if (getCameraActor() == nullptr) {
		return EventResponse::eHandled;
	}

	auto response { EventResponse::eHandled };
	switch (engine::input::key::lowerKey(event_._key)) {
		case 'a': {
			_cameraControls.left = true;
			response = EventResponse::eConsumed;
			break;
		}
		case 'd': {
			_cameraControls.right = true;
			response = EventResponse::eConsumed;
			break;
		}
		case 's': {
			_cameraControls.backward = true;
			response = EventResponse::eConsumed;
			break;
		}
		case 'w': {
			_cameraControls.forward = true;
			response = EventResponse::eConsumed;
			break;
		}
		case 'q': {
			_cameraControls.down = true;
			response = EventResponse::eConsumed;
			break;
		}
		case 'c': {
			_cameraControls.up = true;
			response = EventResponse::eConsumed;
			break;
		}
		default: {}
	}

	if ((event_._modifier & 0x3) != 0x0) {
		_cameraControls.boost = true;
	}

	return response;
}

EventReply Viewport::invokeOnKeyUp(ref<const KeyboardEvent> event_) {
	if (not _state.isFocus()) {
		return EventResponse::eUnhandled;
	}

	// Early exit on ESC Key to drop focus and ctrl
	if (event_._key == '\x1B') {
		return EventResponse::eConsumed;
	}

	if (getCameraActor() == nullptr) {
		return EventResponse::eHandled;
	}

	auto response { EventResponse::eHandled };
	switch (engine::input::key::lowerKey(event_._key)) {
		case 'a': {
			_cameraControls.left = false;
			response = EventResponse::eConsumed;
			break;
		}
		case 'd': {
			_cameraControls.right = false;
			response = EventResponse::eConsumed;
			break;
		}
		case 's': {
			_cameraControls.backward = false;
			response = EventResponse::eConsumed;
			break;
		}
		case 'w': {
			_cameraControls.forward = false;
			response = EventResponse::eConsumed;
			break;
		}
		case 'q': {
			_cameraControls.down = false;
			response = EventResponse::eConsumed;
			break;
		}
		case 'c': {
			_cameraControls.up = false;
			response = EventResponse::eConsumed;
			break;
		}
		default: {}
	}

	if ((event_._modifier & 0x3) == 0x0) {
		_cameraControls.boost = false;
	}

	return response;
}

EventReply Viewport::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	// Right button drives the camera rotation; capture keeps the drag on the viewport until the button is released.
	if (event_._button == 3u) {
		return EventReply { EventResponse::eConsumed }.withCapture();
	}
	return Widget::invokeOnMouseButtonDown(event_);
}

EventReply Viewport::invokeOnMouseEnter(ref<const MouseMoveEvent> event_) {
	return Widget::invokeOnMouseEnter(event_);
}

EventReply Viewport::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {
	const auto isShift { (event_._modifier & 0x3) != 0x0 };
	const auto rbtn { (event_._button & 0x4) != 0x0 };

	auto* const camera = getCameraActor();
	if (!rbtn || camera == nullptr) {
		return EventResponse::eConsumed;
	}

	constexpr float deltaTime { (1000.F / 60.F) / 1000.F };
	constexpr float speed { 4.F };

	math::vec2 dxdy {
		math::vec2 {
			static_cast<float>(event_._delta.x),
			static_cast<float>(event_._delta.y)
		}
		* speed
		* deltaTime
	};

	dxdy.x = glm::radians(dxdy.x);
	dxdy.y = glm::radians(dxdy.y);

	// shortcut: writes the camera actor from the UI/input stage, move camera control into the actor tick
	auto rtf = camera->getRootComponent()->getLocalTransform();
	auto ctf = camera->getCameraComponent()->getLocalTransform();

	rtf.setRotator(rtf.rotator() + math::Rotator { 0.F, dxdy.x, 0.F });
	ctf.setRotator(ctf.rotator() + math::Rotator { dxdy.y, 0.F, 0.F });
	camera->getRootComponent()->setLocalTransform(rtf);
	camera->getCameraComponent()->setLocalTransform(ctf);

	return EventResponse::eConsumed;
}

EventReply Viewport::invokeOnMouseLeave(ref<const MouseMoveEvent> event_) {
	return Widget::invokeOnMouseLeave(event_);
}
