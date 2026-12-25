#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::reflow {
	/* Fastest first. */
	enum class PollRate : u8 {
		eFrame,
		eHz30,
		eHz4,
		eHz1
	};

	class BindingBase;

	template <class T_>
	class SourceNode {
	public:
		virtual ~SourceNode() = default;

	public:
		/** Writes the value; returns false and leaves into_ alone when there is none. */
		[[nodiscard]] virtual bool read(ref<T_> into_) = 0;

		/** The poll rate, fallback_ when none was given; None when only signals feed it. */
		[[nodiscard]] virtual Opt<PollRate> rate(const PollRate fallback_) const noexcept = 0;

		/** Registers the binding at every signal below. */
		virtual void subscribe(ref<const sptr<BindingBase>> binding_) = 0;
	};

	template <class T_>
	class Source {
	public:
		using value_type = T_;

	public:
		explicit Source(sptr<SourceNode<T_>> node_) noexcept :
			_node(std::move(node_)) {}

	private:
		sptr<SourceNode<T_>> _node;

	public:
		[[nodiscard]] bool read(ref<T_> into_) const {
			return _node->read(into_);
		}

		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept {
			return _node->rate(fallback_);
		}

		void subscribe(ref<const sptr<BindingBase>> binding_) const {
			_node->subscribe(binding_);
		}
	};

	template <class T_, class Fn_>
	class PollNode final :
		public SourceNode<T_> {
	public:
		PollNode(Fn_ fn_, Opt<PollRate> rate_) :
			_fn(std::move(fn_)),
			_rate(std::move(rate_)) {}

	private:
		Fn_ _fn;
		Opt<PollRate> _rate;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			decltype(auto) result = std::invoke(_fn);
			if constexpr (IsOpt<std::remove_cvref_t<decltype(result)>>) {
				if (not result.has_value()) {
					return false;
				}

				into_ = *std::forward<decltype(result)>(result);

			} else {
				into_ = std::forward<decltype(result)>(result);
			}
			return true;
		}

		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept override {
			return SomeVal<PollRate>(_rate.has_value() ? *_rate : fallback_);
		}

		void subscribe(ref<const sptr<BindingBase>>) override {}
	};

	/* A node fed by other sources; it is polled as fast as its fastest input. */
	template <class T_, class... Inputs_>
	class InputNode :
		public SourceNode<T_> {
	protected:
		explicit InputNode(Source<Inputs_>... inputs_) :
			_inputs(std::move(inputs_)...) {}

	protected:
		std::tuple<Source<Inputs_>...> _inputs;

	public:
		[[nodiscard]] Opt<PollRate> rate(const PollRate fallback_) const noexcept override {
			Opt<PollRate> fastest = None;
			std::apply(
				[&](const auto&... inputs_) {
					const auto merge = [&fastest](const Opt<PollRate> rate_) {
						if (rate_.has_value() && (not fastest.has_value() || *rate_ < *fastest)) {
							fastest = rate_;
						}
					};
					(merge(inputs_.rate(fallback_)), ...);
				},
				_inputs
			);
			return fastest;
		}

		void subscribe(ref<const sptr<BindingBase>> binding_) override {
			std::apply([&binding_](const auto&... inputs_) { (inputs_.subscribe(binding_), ...); }, _inputs);
		}
	};

	template <class T_, class Fn_, class... Inputs_>
	class ComputedNode final :
		public InputNode<T_, Inputs_...> {
		static_assert(
			(not std::ranges::view<T_> && ... && not std::ranges::view<Inputs_>),
			"a computed source keeps its inputs and result across reads, so they must own their data"
		);

	public:
		explicit ComputedNode(Fn_ fn_, Source<Inputs_>... inputs_) :
			InputNode<T_, Inputs_...>(std::move(inputs_)...),
			_fn(std::move(fn_)) {}

	private:
		Fn_ _fn;

		/* Inputs are read into the scratch and swapped on change, so both keep their buffers. */
		std::tuple<Inputs_...> _scratch {};
		std::tuple<Inputs_...> _last {};
		T_ _result {};
		bool _valid = false;

	public:
		[[nodiscard]] bool read(ref<T_> into_) override {
			/* Every input is read, so that stateful ones do not miss a value while another has none. */
			const auto present = [this]<std::size_t... Idx_>(std::index_sequence<Idx_...>) {
				auto all = true;
				((all = std::get<Idx_>(this->_inputs).read(std::get<Idx_>(_scratch)) && all), ...);
				return all;
			}(std::index_sequence_for<Inputs_...> {});

			if (not present) {
				_valid = false;
				return false;
			}

			/* A NaN never equals itself, so it counts as changed on every read. */
			if (not _valid || _scratch != _last) {
				std::swap(_scratch, _last);
				_valid = false;
				_result = std::apply(_fn, std::as_const(_last));
				_valid = true;
			}

			into_ = _result;
			return true;
		}
	};

	/* T_ unless it is void, else what fn_ returns, unwrapped from Opt. */
	template <class T_, class Result_>
	struct PollValue :
		std::type_identity<T_> {};

	template <class Result_>
	struct PollValue<void, Result_> :
		std::type_identity<Result_> {};

	template <class Result_> requires IsOpt<Result_>
	struct PollValue<void, Result_> :
		std::type_identity<std::remove_cvref_t<typename Result_::value_type>> {};

	template <class T_, class Fn_>
	using PollValueType = typename PollValue<T_, std::remove_cvref_t<std::invoke_result_t<ref<std::decay_t<Fn_>>>>>::type;

	/* T_ = void deduces the value type; fn_ returns T, ref<const T> or Opt<T> (None = no value). */
	/* Sources keep values across reads, so value types must own their data. */
	template <class T_ = void, class Fn_> requires std::default_initializable<PollValueType<T_, Fn_>>
	[[nodiscard]] auto poll(Fn_&& fn_, Opt<PollRate> rate_ = None) {
		using fn_type = std::decay_t<Fn_>;
		using value_type = PollValueType<T_, Fn_>;

		return Source<value_type> { make_sptr<PollNode<value_type, fn_type>>(std::forward<Fn_>(fn_), std::move(rate_)) };
	}

	/* fn_ reruns only when an input differs from the last one; without every input there is no value. */
	template <class Fn_, class... Inputs_> requires ((std::default_initializable<Inputs_> && std::equality_comparable<Inputs_>) && ...)
		&& std::default_initializable<std::remove_cvref_t<std::invoke_result_t<ref<std::decay_t<Fn_>>, ref<const Inputs_>...>>>
	[[nodiscard]] auto computed(Fn_&& fn_, Source<Inputs_>... inputs_) {
		using fn_type = std::decay_t<Fn_>;
		using value_type = std::remove_cvref_t<std::invoke_result_t<ref<fn_type>, ref<const Inputs_>...>>;

		return Source<value_type> {
			make_sptr<ComputedNode<value_type, fn_type, Inputs_...>>(std::forward<Fn_>(fn_), std::move(inputs_)...)
		};
	}
}
