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

		template <typename Type_>
		[[nodiscard]] bool setParam(string_view name_, Type_&& value_);

		template <typename Type_>
		std::optional<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> getParam(
			ParameterIdentifier identifier_,
			nothrow_t
		) const noexcept;

		template <typename Type_>
		typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type getParam(
			ParameterIdentifier identifier_
		) const;

		template <typename Type_>
		std::optional<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> getParam(
			string_view name_,
			nothrow_t
		) const noexcept;

		template <typename Type_>
		typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type getParam(string_view name_) const;

	public:
		[[nodiscard]] Material clone() const noexcept;
	};

	/**/

	template <typename Type_>
	bool Material::setParam(string_view name_, Type_&& value_) {

		const auto& mpp = _prototype->getParameters();
		const auto iter = std::ranges::find(
			mpp,
			name_,
			[](cref<MaterialPrototypeParameter> param_) {
				return param_.getName();
			}
		);

		if (iter == mpp.end()) {
			return false;
		}

		const auto diff = std::distance(mpp.begin(), iter);
		const auto it = _parameters.begin() + diff;

		using value_type = std::remove_cvref_t<Type_>;
		if (const auto storage = it->getStorageClass(); storage != nullptr && storage->template exact<
			MaterialParameter::mpts_t<value_type>>()) {
			// a copy, so an lvalue of a non-trivially-copyable type (e.g. a texture handle) binds to the rvalue setter
			it->template set<value_type>(value_type { std::forward<Type_>(value_) });
			return true;
		}

		return false;
	}

	template <typename Type_>
	std::optional<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> Material::getParam(
		ParameterIdentifier identifier_,
		nothrow_t
	) const noexcept {

		using result_type = std::optional<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type>;

		if (identifier_.data >= _parameters.size()) {
			return result_type {};
		}

		const auto it = _parameters.begin() + identifier_.data;
		return result_type { it->get<Type_>() };
	}

	template <typename Type_>
	typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type Material::getParam(
		ParameterIdentifier identifier_
	) const {
		return (_parameters.begin() + identifier_.data)->get<Type_>();
	}

	template <typename Type_>
	std::optional<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type> Material::getParam(
		string_view name_,
		nothrow_t
	) const noexcept {

		using result_type = std::optional<typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type>;

		const auto& mpp = _prototype->getParameters();
		const auto iter = std::ranges::find(
			mpp,
			name_,
			[](cref<MaterialPrototypeParameter> param_) {
				return param_.getName();
			}
		);

		if (iter == mpp.end()) {
			return result_type {};
		}

		const auto diff = std::distance(mpp.begin(), iter);
		const auto it = _parameters.begin() + diff;

		return result_type { it->template get<Type_>() };
	}

	template <typename Type_>
	typename MaterialParameter::mpts_t<Type_>::trait_type::cref_type Material::getParam(string_view name_) const {

		const auto& mpp = _prototype->getParameters();
		const auto iter = std::ranges::find(
			mpp,
			name_,
			[](cref<MaterialPrototypeParameter> param_) {
				return param_.getName();
			}
		);

		const auto diff = std::distance(mpp.begin(), iter);
		const auto it = _parameters.begin() + diff;

		return it->template get<Type_>();
	}
}
