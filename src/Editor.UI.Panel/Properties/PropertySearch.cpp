#include "PropertySearch.hpp"

#include "LiveSection.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Reflect;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	/**/

	[[nodiscard]] StringView trimmed(const StringView text_) noexcept;

	/* The row of a child, which a context menu may wrap. */
	[[nodiscard]] ptr<uikit::FieldRow> rowOf(ref<Widget> child_) noexcept;

	/* Shows the rows which have the text and marks it; true if one is shown. An empty text shows all,
	 * showAll_ shows every row. */
	bool filterRows(
		ref<uikit::FilterColumn> column_,
		const StringView text_,
		ref<const sptr<Collapse>> advanced_,
		ref<const sptr<uikit::FilterColumn>> advancedContent_,
		const bool showAll_
	);
}

/**/

class PropertySearch::Binding :
	public BindingBase {
public:
	Binding(ref<Widget> widget_, sptr<PropertySearch> search_) noexcept :
		BindingBase(widget_, "search"),
		_search(::hg::move(search_)) {}

private:
	sptr<PropertySearch> _search;

protected:
	void evaluate() override {
		_search->tick();
	}

	[[nodiscard]] Opt<PollRate> rate() const noexcept override {
		return PollRate::eHz4;
	}
};

PropertySearch::PropertySearch(sptr<SectionRegistry> sections_) :
	_sections(::hg::move(sections_)) {}

void PropertySearch::filter() {
	const auto list = _list.lock();
	if (list == nullptr) {
		return;
	}

	_sections->forEach([this, &list](ref<LiveSection> live_) {
		const auto section = live_.section.lock();
		if (section == nullptr || section->parent() != list) {
			return;
		}

		const auto content = live_.content.lock();
		const auto header = Cast<FoldHeader>((*section->children())[0]);
		/* Marked for any text, an empty one clears the mark. */
		const auto titleHit = header != nullptr && header->titleText()->highlight(_text);
		auto shown = _text.empty() || titleHit;
		if (content != nullptr) {
			shown |= filterRows(*content, _text, live_.advanced.lock(), live_.advancedContent.lock(), titleHit);
		}
		list->setShown(section, shown);
	});
}

void PropertySearch::tick() {
	if (_text.empty()) {
		return;
	}

	filter();

	if (_runs != 0u && --_runs != 0u) {
		if (const auto binding = _binding.lock()) {
			binding->markDue();
		}
	}
}

void PropertySearch::setText(const StringView text_) {
	const auto text = trimmed(text_);
	if (text == _text) {
		return;
	}

	const auto wasActive = isActive();
	_text = text;

	/* Hidden rows keep reading, so that a value which now matches brings its row back. */
	const auto area = _area.lock();
	if (area != nullptr && wasActive != isActive()) {
		area->setBindsHidden(isActive());
	}

	if (isActive()) {
		refresh();

	} else {
		_runs = 0u;
		filter();
	}
}

void PropertySearch::refresh() {
	/* A text input shows a value which was just set only after its next tick. */
	_runs = 3u;
	if (const auto binding = _binding.lock()) {
		binding->markDue();
	}
}

bool PropertySearch::isActive() const noexcept {
	return not _text.empty();
}

void hg::editor::ui::attachSearch(
	ref<const sptr<PropertySearch>> search_,
	ref<uikit::VScrollBox> area_,
	ref<const sptr<uikit::FilterColumn>> body_,
	ref<const sptr<uikit::SearchField>> field_
) {
	search_->_area = area_.weak_from_this();
	search_->_list = Cast<uikit::FilterColumn>((*body_->children())[0]);

	auto binding = make_sptr<PropertySearch::Binding>(area_, search_);
	search_->_binding = binding;
	area_.setBinding(::hg::move(binding));

	field_->onSearch = [search = search_](const StringView text_) { search->setText(text_); };
}

/**/

namespace {
	StringView trimmed(const StringView text_) noexcept {
		const auto first = text_.find_first_not_of(" \t");
		if (first == StringView::npos) {
			return {};
		}

		return text_.substr(first, text_.find_last_not_of(" \t") - first + 1u);
	}

	ptr<uikit::FieldRow> rowOf(ref<Widget> child_) noexcept {
		if (auto* const provider = Cast<ContextMenuProvider>(std::addressof(child_))) {
			return Cast<uikit::FieldRow>((*provider->children())[0].get());
		}

		return Cast<uikit::FieldRow>(std::addressof(child_));
	}

	bool filterRows(
		ref<uikit::FilterColumn> column_,
		const StringView text_,
		ref<const sptr<Collapse>> advanced_,
		ref<const sptr<uikit::FilterColumn>> advancedContent_,
		const bool showAll_
	) {
		auto any = false;
		for (const auto& child : *column_.children()) {
			auto shown = text_.empty() || showAll_;
			if (child == advanced_) {
				if (advancedContent_ != nullptr) {
					shown |= filterRows(*advancedContent_, text_, nullptr, nullptr, showAll_);
				}

			} else if (auto* const row = rowOf(*child)) {
				/* Marked even when shown anyway, an empty text clears the mark. */
				shown = row->highlight(text_) || shown;

			} else if (auto* const rows = Cast<uikit::FilterColumn>(child.get())) {
				shown |= filterRows(*rows, text_, nullptr, nullptr, showAll_);
			}
			column_.setShown(child, shown);
			any |= shown;
		}
		return any;
	}
}
