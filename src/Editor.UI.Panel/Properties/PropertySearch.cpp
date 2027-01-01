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

	/* The header is the first child of a fold. */
	[[nodiscard]] bool isHeaderFocused(ref<const Collapse> fold_);

	/* Empty without a hit. */
	[[nodiscard]] string hitsText(const u32 hits_);

	/* Shows the rows which have the text or are in use, marks the text and adds the rows which have it to hits_; true
	 * if one is shown. An empty text shows all and counts none. keepHovered_ leaves the shown row under the pointer,
	 * showAll_ shows every row. */
	bool filterRows(
		ref<uikit::FilterColumn> column_,
		const StringView text_,
		ref<const sptr<Collapse>> advanced_,
		ref<const sptr<uikit::FilterColumn>> advancedContent_,
		ref<u32> hits_,
		ref<u32> advancedHits_,
		const bool keepHovered_,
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

void PropertySearch::filter(const bool polled_) {
	const auto list = _list.lock();
	if (list == nullptr) {
		return;
	}

	auto total = 0u;
	auto hasSections = false;
	auto hasRows = false;
	_sections->forEach([this, polled_, &list, &total, &hasSections, &hasRows](ref<LiveSection> live_) {
		const auto section = live_.section.lock();
		if (section == nullptr || section->parent() != list) {
			return;
		}

		hasSections = true;
		const auto content = live_.content.lock();
		const auto header = Cast<FoldHeader>((*section->children())[0]);
		/* Marked for any text, an empty one clears the mark. */
		const auto titleHit = header != nullptr && header->titleText()->highlight(_text);
		auto shown = _text.empty() || titleHit;
		auto hits = titleHit ? 1u : 0u;
		auto advancedHits = 0u;
		if (content != nullptr) {
			const auto advanced = live_.advanced.lock();
			const auto advancedContent = live_.advancedContent.lock();
			const auto rows = filterRows(
				*content,
				_text,
				advanced,
				advancedContent,
				hits,
				advancedHits,
				polled_,
				titleHit
			);
			hasRows |= rows;
			shown |= rows;
		}
		list->setShown(section, shown || isHeaderFocused(*section));

		total += hits;
		/* A title hit keeps the section shown, so what an earlier text opened has to close again. */
		if (_newText && titleHit && advancedHits == 0u) {
			_sections->applyAdvancedFold(live_);
		}

		/* Opened, not remembered. What the user closes stays closed until the hits are new. */
		if (const auto advanced = live_.advanced.lock();
			advanced != nullptr && advancedHits != 0u && (_newText || live_.advancedHits == 0u)) {
			advanced->setCollapsed(false);
		}
		if (hits != 0u && (_newText || live_.hits == 0u)) {
			section->setCollapsed(false);
		}

		live_.advancedHits = advancedHits;
		if (live_.hits != hits) {
			live_.hits = hits;
			if (header != nullptr) {
				header->setTrailing(hitsText(hits));
			}
		}
	});

	const auto message = _noMatch.lock();
	if (message == nullptr) {
		return;
	}

	/* Only a polled run says it, so that it does not flash while values arrive. */
	const auto wasNoMatch = message->state().isVisible();
	const auto noMatch = not _text.empty() && hasSections && not hasRows && (polled_ || wasNoMatch);
	if (noMatch == wasNoMatch && total == _total) {
		return;
	}

	_total = total;
	uikit::FilterColumn::setShown(message, noMatch);
	if (const auto field = _field.lock()) {
		field->setTrailing(noMatch ? string { "0 hits" } : hitsText(total));
	}
}

void PropertySearch::tick() {
	if (_text.empty()) {
		return;
	}

	filter(_runs == 0u);
	_newText = false;

	if (_runs != 0u && --_runs != 0u) {
		if (const auto binding = _binding.lock()) {
			binding->markDue();
		}
	}
}

void PropertySearch::rerun() {
	/* A text input shows a value which was just set only after its next tick. */
	_runs = 3u;
	if (const auto binding = _binding.lock()) {
		binding->markDue();
	}
}

bool PropertySearch::isActive() const noexcept {
	return not _text.empty();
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
		_sections->setSearching(isActive());
	}

	if (isActive()) {
		_newText = true;
		rerun();

	} else {
		_runs = 0u;
		filter(false);
	}
}

void PropertySearch::refresh() {
	/* The message and "0 hits" speak of the old rows until a polled run finds no match again. */
	if (const auto message = _noMatch.lock(); message != nullptr && message->state().isVisible()) {
		_total = 0u;
		uikit::FilterColumn::setShown(message, false);
		if (const auto field = _field.lock()) {
			field->setTrailing({});
		}
	}
	rerun();
}

void hg::editor::ui::attachSearch(
	ref<const sptr<PropertySearch>> search_,
	ref<uikit::VScrollBox> area_,
	ref<const sptr<uikit::FilterColumn>> body_,
	ref<const sptr<uikit::SearchField>> field_,
	ref<const sptr<Widget>> noMatch_
) {
	search_->_area = area_.weak_from_this();
	search_->_field = field_;
	search_->_list = Cast<uikit::FilterColumn>((*body_->children())[0]);
	search_->_noMatch = noMatch_;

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

	bool isHeaderFocused(ref<const Collapse> fold_) {
		return isFocusInside(*(*fold_.children())[0]);
	}

	string hitsText(const u32 hits_) {
		if (hits_ == 0u) {
			return {};
		}

		return std::format("{} hit{}", hits_, hits_ == 1u ? "" : "s");
	}

	bool filterRows(
		ref<uikit::FilterColumn> column_,
		const StringView text_,
		ref<const sptr<Collapse>> advanced_,
		ref<const sptr<uikit::FilterColumn>> advancedContent_,
		ref<u32> hits_,
		ref<u32> advancedHits_,
		const bool keepHovered_,
		const bool showAll_
	) {
		auto any = false;
		for (const auto& child : *column_.children()) {
			auto shown = text_.empty() || showAll_;
			if (child == advanced_) {
				if (advancedContent_ != nullptr) {
					auto hits = 0u;
					shown |= filterRows(
						*advancedContent_,
						text_,
						nullptr,
						nullptr,
						hits,
						advancedHits_,
						keepHovered_,
						showAll_
					);
					hits_ += hits;
					advancedHits_ += hits;
				}
				shown |= isHeaderFocused(*advanced_);

			} else if (auto* const row = rowOf(*child)) {
				/* Marked even when shown anyway, an empty text clears the mark. */
				const auto hit = row->highlight(text_) && not text_.empty();
				hits_ += hit ? 1u : 0u;
				/* Hover changes only when the pointer moves, a row which slides under a resting one does not count. */
				const auto hovered = keepHovered_ && child->state().isVisible() && row->state().isHover();
				shown = hit || hovered || row->isInUse() || shown;

			} else if (auto* const rows = Cast<uikit::FilterColumn>(child.get())) {
				shown |= filterRows(*rows, text_, nullptr, nullptr, hits_, advancedHits_, keepHovered_, showAll_);
			}
			column_.setShown(child, shown);
			any |= shown;
		}
		return any;
	}
}
