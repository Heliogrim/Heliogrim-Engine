#pragma once

#include "BindingBase.hpp"
#include "PollRate.hpp"
#include "Source.hpp"
#include "../Widget/Widget.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	/* A binding without a slot: it hands each changed value to a function. */
	template <class Ty_, class Fn_>
		requires std::default_initializable<Ty_> && std::equality_comparable<Ty_>
	class WatchBinding final :
		public BindingBase {
	public:
		WatchBinding(ref<Widget> widget_, const StringView name_, Source<Ty_> source_, Fn_ fn_) :
			BindingBase(widget_, name_),
			_source(std::move(source_)),
			_fn(std::move(fn_)) {}

	private:
		Source<Ty_> _source;
		Fn_ _fn;

		/* Read into the scratch and swapped on change, so both keep their buffers. A NaN never
		 * equals itself, so it counts as changed at every read. */
		Ty_ _scratch {};
		Ty_ _last {};
		bool _valid = false;

	protected:
		void evaluate() override {
			/* The read may have replaced or unmounted the binding; a remount reads again. */
			if (not _source.read(_scratch) || not isAttached()) {
				return;
			}

			if (_valid && _scratch == _last) {
				return;
			}

			std::swap(_scratch, _last);
			_valid = true;
			std::invoke(_fn, std::as_const(_last));
		}

		[[nodiscard]] Opt<PollRate> rate() const noexcept override {
			return _source.rate(PollRate::eHz4);
		}
	};

	/**
	 * Runs fn_ for the first value and every change; replaces the binding of the same name.
	 * name_ must outlive the binding (a literal) and shares the namespace of the slot names of widget_.
	 */
	template <class Ty_, class Fn_>
		requires std::default_initializable<Ty_> && std::equality_comparable<Ty_>
	void watch(ref<Widget> widget_, const StringView name_, Source<Ty_> source_, Fn_ fn_) {
		auto binding = make_sptr<WatchBinding<Ty_, Fn_>>(widget_, name_, source_, std::move(fn_));
		source_.subscribe(binding);
		widget_.setBinding(std::move(binding));
	}
}
