#pragma once

#include "../../Exp/Button.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	struct CodeLinkOptions {
		String file;
		/** 0 shows no line number. */
		u32 line = 0u;
		SharedPtr<Widget> leading = nullptr;
		SharedPtr<Widget> trailing = nullptr;
		std::function<void()> onOpen;
	};

	/**
	 * Field showing a source file and line; a click, enter or space calls onOpen. It opens nothing by itself.
	 */
	class CodeLink final :
		public InheritMeta<CodeLink, Button> {
	public:
		using this_type = CodeLink;

	public:
		CodeLink();

		~CodeLink() override;

	public:
		[[nodiscard]] string getTag() const noexcept override;

	private:
		SharedPtr<Widget> _leading;
		SharedPtr<Widget> _trailing;

	public:
		std::function<void()> onOpen;

		void build(mref<CodeLinkOptions> options_);

	public:
		void onStyleStatesChanged() override;

	public:
		EventReply invokeOnKeyDown(ref<const KeyboardEvent> event_) override;

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override;

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override;
	};

	[[nodiscard]] extern SharedPtr<CodeLink> makeCodeLink(mref<CodeLinkOptions> options_);
}
