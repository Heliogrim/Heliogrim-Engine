#pragma once

#include "ComputedNode.hpp"
#include "Source.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
#endif

namespace hg::engine::reflow {
	/* Applies a pipe to a source. */
	template <class T_, std::invocable<Source<T_>> Pipe_>
	[[nodiscard]] auto operator|(Source<T_> source_, Pipe_&& pipe_) {
		return std::invoke(std::forward<Pipe_>(pipe_), std::move(source_));
	}

	template <class Fn_>
	[[nodiscard]] auto map(Fn_ fn_) {
		return [fn = std::move(fn_)]<class T_>(Source<T_> source_) { return computed(fn, std::move(source_)); };
	}

	/* fn_ takes the piped value first, then the other. */
	template <class U_, class Fn_>
	[[nodiscard]] auto combine(Source<U_> other_, Fn_ fn_) {
		return [other = std::move(other_), fn = std::move(fn_)]<class T_>(Source<T_> source_) {
			return computed(fn, std::move(source_), other);
		};
	}
}
