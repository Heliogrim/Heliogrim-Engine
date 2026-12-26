#pragma once

#include "../Atom/Layout/VerticalLayout.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Asserts;
import Engine.Common;
import Engine.Reflow;
import std;
#endif

namespace hg::engine::reflow::uikit {
	template <class Key_, class Item_, class Make_>
	class ListBinding final :
		public BindingBase {
	private:
		struct Row {
			Key_ key;
			sptr<Signal<Item_>> signal;
			sptr<Widget> widget;
		};

	public:
		ListBinding(ref<VerticalLayout> host_, sptr<ListSource<Key_, Item_>> source_, Make_ make_) :
			BindingBase(host_, "children"),
			_host(host_),
			_source(std::move(source_)),
			_make(std::move(make_)) {}

	private:
		ref<VerticalLayout> _host;
		sptr<ListSource<Key_, Item_>> _source;
		Make_ _make;

		Vector<Row> _rows {};
		Vector<Row> _nextRows {};
		Vector<sptr<Widget>> _nextChildren {};
		Opt<u64> _seen = None;

	protected:
		void evaluate() override {
			_source->refresh();
			const auto version = _source->version();
			if (not isAttached() || _seen == version) {
				return;
			}

			const auto count = _source->count();
			auto from = std::size_t { 0u };
			for (auto idx = 0u; idx < count; ++idx) {
				auto key = _source->key(idx);
				::hg::assertd([this, &key] { return std::ranges::find(_nextRows, key, &Row::key) == _nextRows.end(); });
				takeRow(std::move(key), _source->item(idx), from);
				_nextChildren.push_back(_nextRows.back().widget);
			}

			std::swap(_rows, _nextRows);
			_nextRows.clear();

			if (isAttached()) {
				_host.replaceChildren(std::move(_nextChildren));
				/* Only now, so a host unmounted by make_ gets the list after its remount. */
				_seen = version;
			}
			_nextChildren.clear();
		}

	private:
		/* Moves the row of the key over to the next list, or makes it. */
		void takeRow(Key_ key_, ref<const Item_> item_, ref<std::size_t> from_) {
			/* shortcut: linear lookup, an index once lists get large (virtualiser) */
			for (auto step = std::size_t { 0u }; step < _rows.size(); ++step) {
				const auto at = (from_ + step) % _rows.size();
				auto& row = _rows[at];
				if (row.widget == nullptr || not (row.key == key_)) {
					continue;
				}

				if (not (row.signal->value() == item_)) {
					row.signal->set(item_);
				}
				from_ = at + 1u;
				_nextRows.push_back(std::move(row));
				return;
			}

			auto signal = make_sptr<Signal<Item_>>(item_);
			const auto version = _source->version();
			auto widget = sptr<Widget> { std::invoke(_make, std::as_const(key_), signal) };
			::hg::assertd(_source->version() == version);
			::hg::assertd(widget != nullptr);
			_nextRows.push_back(Row { .key = std::move(key_), .signal = std::move(signal), .widget = std::move(widget) });
		}

	protected:
		[[nodiscard]] Opt<PollRate> rate() const noexcept override {
			return _source->rate(PollRate::eHz4);
		}
	};

	/** make_(ref<const Key_>, sptr<Signal<Item_>>) -> sptr<Widget> runs once per key; a kept row gets its new item through the signal. make_ must not refresh the source. */
	template <class Key_, class Item_, class Make_>
	void bindChildren(ref<VerticalLayout> host_, sptr<ListSource<Key_, Item_>> source_, Make_ make_) {
		const auto source = source_;
		auto binding = sptr<BindingBase> {
			make_sptr<ListBinding<Key_, Item_, Make_>>(host_, std::move(source_), std::move(make_))
		};
		source->subscribe(binding);
		host_.setBinding(std::move(binding));
	}
}
