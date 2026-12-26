#pragma once

#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	template <class Key_, class Item_>
	class ListSource {
	public:
		virtual ~ListSource() = default;

	public:
		/** Pulls the list; the version changes only if an item, its key or the order did. No value counts as empty. */
		virtual void refresh() = 0;

		[[nodiscard]] virtual u64 version() const noexcept = 0;

		[[nodiscard]] virtual u32 count() const noexcept = 0;

		[[nodiscard]] virtual Key_ key(const u32 index_) const = 0;

		[[nodiscard]] virtual ref<const Item_> item(const u32 index_) const = 0;

		[[nodiscard]] virtual Opt<PollRate> rate(const PollRate fallback_) const noexcept = 0;

		virtual void subscribe(ref<const sptr<BindingBase>> binding_) = 0;
	};

	template <class Item_, class KeyFn_>
	class KeyedList final :
		public ListSource<std::remove_cvref_t<std::invoke_result_t<ref<const KeyFn_>, ref<const Item_>>>, Item_> {
	public:
		using key_type = std::remove_cvref_t<std::invoke_result_t<ref<const KeyFn_>, ref<const Item_>>>;

	public:
		KeyedList(Source<Vector<Item_>> source_, KeyFn_ keyOf_) :
			_source(std::move(source_)),
			_keyOf(std::move(keyOf_)) {}

	private:
		Source<Vector<Item_>> _source;
		KeyFn_ _keyOf;

		Vector<Item_> _scratch {};
		Vector<Item_> _items {};
		u64 _version = 0u;

	public:
		void refresh() override {
			if (not _source.read(_scratch)) {
				_scratch.clear();
			}

			if (_scratch != _items) {
				std::swap(_scratch, _items);
				++_version;
			}
		}

		[[nodiscard]] u64 version() const noexcept override {
			return _version;
		}

		[[nodiscard]] u32 count() const noexcept override {
			return static_cast<u32>(_items.size());
		}

		[[nodiscard]] key_type key(const u32 index_) const override {
			return std::invoke(_keyOf, _items[index_]);
		}

		[[nodiscard]] ref<const Item_> item(const u32 index_) const override {
			return _items[index_];
		}

		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept override {
			return _source.rate(fallback_);
		}

		void subscribe(ref<const sptr<BindingBase>> binding_) override {
			_source.subscribe(binding_);
		}
	};

	/*
	 * Key_ = what keyOf_(ref<const Item_>) returns. Keeps the last list and reuses its buffers.
	 * An item must compare equal to its own copy: a NaN never does, so the version would rise on every refresh.
	 */
	template <class Item_, class KeyFn_>
	[[nodiscard]] auto listOf(Source<Vector<Item_>> source_, KeyFn_ keyOf_) {
		using list_type = KeyedList<Item_, KeyFn_>;
		return sptr<ListSource<typename list_type::key_type, Item_>> {
			make_sptr<list_type>(std::move(source_), std::move(keyOf_))
		};
	}
}
