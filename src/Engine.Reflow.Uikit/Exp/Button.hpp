#pragma once

#include "../UikitComponentNames.hpp"
#include "../Atom/Image.hpp"
#include "../Atom/Text.hpp"
#include "../Molecule/Layout/Stack.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	class Button :
		public uikit::Stack,
		public theming::ThemeProvisioner {
	public:
		using this_type = Button;

	public:
		Button();

		~Button() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		[[nodiscard]] bool isFocusable() const noexcept override;

	public:
		[[nodiscard]] Opt<ref<const ThemeProvisioner>> findParentProvisioner() const noexcept override;

		[[nodiscard]] Opt<ref<const ThemeProvisioner>> cachedUpdateNearestProvisioner(
			bool localInvalidate_
		) noexcept override;

	public:
		void onStyleStatesChanged() override;
	};

	/**/

	struct TextButtonCreateOptions {
		StringView component = UikitComponentNames::button;
		SharedPtr<Text>&& text;
	};

	struct ImageButtonCreateOptions {
		StringView component = UikitComponentNames::button;
		SharedPtr<Image>&& image;
	};

	struct ButtonCreateOptions {
		StringView component = UikitComponentNames::button;
		SharedPtr<Widget>&& children;
	};

	[[nodiscard]] extern SharedPtr<Button> makeButton(
		mref<Variant<TextButtonCreateOptions, ImageButtonCreateOptions, ButtonCreateOptions>> options_
	);
}
