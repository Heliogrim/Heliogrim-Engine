#pragma once

#include "InputText.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Reflow;
#endif

namespace hg::engine::reflow::uikit {
	/** A text field whose text is a search, not a value: every edit is reported, Escape empties it. */
	class SearchField :
		public InheritMeta<SearchField, InputText> {
	public:
		using this_type = SearchField;

	public:
		SearchField(
			mref<SharedPtr<engine::reflow::uikit::Stack>> content_,
			mref<SharedPtr<engine::reflow::uikit::Text>> text_,
			SharedPtr<engine::reflow::uikit::Text> trailing_,
			const StringView textKey_
		);

		~SearchField() override;

	private:
		SharedPtr<engine::reflow::uikit::Text> _trailing;

	public:
		// Called with the whole text after every edit; may destroy the field
		std::function<void(StringView text_)> onSearch;

	public:
		[[nodiscard]] string getTag() const noexcept override;

		void clear();

		/* A text at the right end, for a total. */
		void setTrailing(const StringView text_);

		void disable() override;

		void setReadOnly(const bool readOnly_) override;

		engine::reflow::EventReply invokeOnKeyDown(ref<const engine::reflow::KeyboardEvent> event_) override;

	protected:
		void onEdited() override;

	private:
		// Call last, the listener may destroy the field
		void report();
	};

	/**/

	[[nodiscard]] extern SharedPtr<SearchField> makeSearchField(String placeholder_, SharedPtr<Widget> icon_ = nullptr);
}
