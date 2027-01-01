#pragma once
#include "SectionRegistry.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;
#endif

namespace hg::editor::ui {
	/* Filters the live sections by a text. Shared by the widgets of the view, which it holds weakly. */
	class PropertySearch {
	private:
		friend void attachSearch(
			ref<const sptr<PropertySearch>> search_,
			ref<engine::reflow::uikit::VScrollBox> area_,
			ref<const sptr<engine::reflow::uikit::FilterColumn>> body_,
			ref<const sptr<engine::reflow::uikit::SearchField>> field_,
			ref<const sptr<engine::reflow::Widget>> noMatch_
		);

	private:
		class Binding;

	public:
		explicit PropertySearch(sptr<SectionRegistry> sections_);

	private:
		sptr<SectionRegistry> _sections;
		wptr<engine::reflow::Widget> _area;
		/* The sections. */
		wptr<engine::reflow::uikit::FilterColumn> _list;
		wptr<Binding> _binding;
		wptr<engine::reflow::uikit::SearchField> _field;
		/* Says that nothing matches, shown by the list's parent. */
		wptr<engine::reflow::Widget> _noMatch;

		string _text;
		/* The ticks in a row that still filter. */
		u32 _runs = 0u;
		/* Set until the first run after a new text. */
		bool _newText = false;
		/* The hits which the field shows. */
		u32 _total = 0u;

	private:
		/* A polled run follows no new text: it keeps the row under the pointer and may say that nothing matches. */
		void filter(const bool polled_);

		void tick();

		/* Filters on the next ticks. */
		void rerun();

		[[nodiscard]] bool isActive() const noexcept;

	public:
		/* Drops blanks at both ends; the same text does nothing. */
		void setText(const StringView text_);

		/* Other rows or values: filter on the next ticks. Takes the message and "0 hits" down until then. */
		void refresh();
	};

	/* Wires the field and a binding "search" on area_. body_ holds the list of sections and the message. */
	extern void attachSearch(
		ref<const sptr<PropertySearch>> search_,
		ref<engine::reflow::uikit::VScrollBox> area_,
		ref<const sptr<engine::reflow::uikit::FilterColumn>> body_,
		ref<const sptr<engine::reflow::uikit::SearchField>> field_,
		ref<const sptr<engine::reflow::Widget>> noMatch_
	);
}
