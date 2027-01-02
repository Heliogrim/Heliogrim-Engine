#pragma once

#include <Engine.Reflow.Uikit/Atom/Text.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#if defined(HG_ALLOC_GATE)
import Engine.Memory.Gate;
#endif
#endif

namespace hg::test {
	/* The allocations of this thread, always zero without the gate. */
	[[nodiscard]] inline u64 allocations() noexcept {
		#if defined(HG_ALLOC_GATE)
		return engine::memory::gate::thisThread().totalAllocs;
		#else
		return 0u;
		#endif
	}

	[[nodiscard]] inline engine::reflow::theming::ComponentStyle sized(const f32 width_, const f32 height_) {

		using namespace engine::reflow;

		auto style = theming::ComponentStyle {};
		style.box.with<attr::BoxLayout::minWidth>(ReflowUnit { ReflowUnitType::eAbsolute, width_ });
		style.box.with<attr::BoxLayout::maxWidth>(ReflowUnit { ReflowUnitType::eAbsolute, width_ });
		style.box.with<attr::BoxLayout::minHeight>(ReflowUnit { ReflowUnitType::eAbsolute, height_ });
		style.box.with<attr::BoxLayout::maxHeight>(ReflowUnit { ReflowUnitType::eAbsolute, height_ });
		return style;
	}

	[[nodiscard]] inline math::vec2 centreOf(ref<const sptr<engine::reflow::Widget>> widget_) {
		const auto& state = widget_->getLayoutState();
		return state.layoutOffset + state.layoutSize * 0.5F;
	}

	/* The first text at or below from_ which shows text_, null without one. */
	[[nodiscard]] inline sptr<engine::reflow::uikit::Text> textIn(
		ref<const sptr<engine::reflow::Widget>> from_,
		const StringView text_
	) {
		if (const auto text = Cast<engine::reflow::uikit::Text>(from_); text != nullptr && text->getText() == text_) {
			return text;
		}

		if (const auto children = from_->children(); children != nullptr) {
			for (const auto& child : *children) {
				if (auto hit = textIn(child, text_)) {
					return hit;
				}
			}
		}

		return nullptr;
	}

	template <class Type_>
	void collect(ref<const sptr<engine::reflow::Widget>> from_, ref<std::vector<sptr<Type_>>> into_) {
		if (auto hit = Cast<Type_>(from_); hit != nullptr) {
			into_.push_back(std::move(hit));
		}
		if (const auto children = from_->children()) {
			for (const auto& child : *children) {
				collect(child, into_);
			}
		}
	}

	/* All widgets of the type at or below from_, in order. */
	template <class Type_>
	[[nodiscard]] std::vector<sptr<Type_>> allOf(ref<const sptr<engine::reflow::Widget>> from_) {
		auto result = std::vector<sptr<Type_>> {};
		collect(from_, result);
		return result;
	}
}
