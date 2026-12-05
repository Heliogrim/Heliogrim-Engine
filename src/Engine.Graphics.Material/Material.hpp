#pragma once

#include "MaterialParameter.hpp"
#include "MaterialPrototype.hpp"
#include "MaterialPrototypeParameter.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics::material {
	class Material {
	public:
		using this_type = Material;

	public:
		Material() noexcept;

		Material(
			mref<Guid> guid_,
			mref<smr<MaterialPrototype>> prototype_,
			mref<Vector<MaterialParameter>> parameters_
		) noexcept;

		~Material();

	private:
		Guid _guid;

	public:
		[[nodiscard]] Guid getGuid() const noexcept;

	private:
		smr<MaterialPrototype> _prototype;

	public:
		[[nodiscard]] smr<MaterialPrototype> getPrototype() const noexcept;

	private:
		Vector<MaterialParameter> _parameters;

	public:
		[[nodiscard]] cref<Vector<MaterialParameter>> getParameters() const noexcept;

		[[nodiscard]] bool hasParam(string_view name_) const noexcept;

		/** Call on a staged copy (see clone), never on a published value. One writer per material per frame: a clone of peek() taken while another value is staged loses that staged value. */
		template <typename Type_>
		[[nodiscard]] bool setParam(string_view name_, Type_&& value_);

		template <typename Type_>
		Opt<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> getParam(
			ParameterIdentifier identifier_,
			nothrow_t
		) const noexcept;

		template <typename Type_>
		typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type getParam(
			ParameterIdentifier identifier_
		) const;

		template <typename Type_>
		Opt<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> getParam(
			string_view name_,
			nothrow_t
		) const noexcept;

		template <typename Type_>
		typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type getParam(string_view name_) const;

	public:
		/** Deep copy for staging: parameters are copied, smr values share their target. */
		[[nodiscard]] uptr<Material> clone() const;

	private:
		[[nodiscard]] Opt<ParameterIdentifier> findParam(const string_view name_) const noexcept;
	};

	/**/

	template <typename Type_>
	bool Material::setParam(string_view name_, Type_&& value_) {

		using value_type = std::remove_cvref_t<Type_>;

		const auto identifier = findParam(name_);
		if (identifier == None || not _parameters[identifier->data].template holds<value_type>()) {
			return false;
		}

		// a copy, so an lvalue of a non-trivially-copyable type (e.g. a texture handle) binds to the rvalue setter
		_parameters[identifier->data].template set<value_type>(value_type { std::forward<Type_>(value_) });
		return true;
	}

	template <typename Type_>
	Opt<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> Material::getParam(
		ParameterIdentifier identifier_,
		nothrow_t
	) const noexcept {

		if (identifier_.data >= _parameters.size() || not _parameters[identifier_.data].template holds<Type_>()) {
			return None;
		}

		return Some(_parameters[identifier_.data].template get<Type_>());
	}

	template <typename Type_>
	typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type Material::getParam(
		ParameterIdentifier identifier_
	) const {
		::hg::assertrt(identifier_.data < _parameters.size() && _parameters[identifier_.data].template holds<Type_>());
		return _parameters[identifier_.data].template get<Type_>();
	}

	template <typename Type_>
	Opt<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> Material::getParam(
		string_view name_,
		const nothrow_t tag_
	) const noexcept {

		const auto identifier = findParam(name_);
		if (identifier == None) {
			return None;
		}

		return getParam<Type_>(*identifier, tag_);
	}

	template <typename Type_>
	typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type Material::getParam(string_view name_) const {

		const auto identifier = findParam(name_);
		::hg::assertrt(identifier != None);

		return getParam<Type_>(*identifier);
	}
}
