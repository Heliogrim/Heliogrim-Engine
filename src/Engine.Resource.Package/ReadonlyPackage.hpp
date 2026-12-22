#pragma once

#include "Package.hpp"
#include "Footer/PackageFooter.hpp"
#include "Header/PackageHeader.hpp"
#include "Header/PackageSlot.hpp"
#include "Linker/ReadonlyPackageLinker.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg::engine::resource {
	class ReadonlyPackage :
		public InheritMeta<ReadonlyPackage, Package> {
	public:
		using this_type = ReadonlyPackage;

	public:
		ReadonlyPackage() = delete;

		ReadonlyPackage(
			_In_ mref<PackageHeader> header_,
			_In_ mref<ReadonlyPackageLinker> linker_,
			_In_ mref<PackageFooter> footer_,
			_In_ ref<const package::SlotState> slot_ = {}
		) noexcept :
			InheritMeta(),
			_header(::hg::move(header_)),
			_linker(::hg::move(linker_)),
			_footer(::hg::move(footer_)),
			_slot(slot_) {}

		ReadonlyPackage(cref<this_type>) = delete;

		ReadonlyPackage(mref<this_type>) noexcept = default;

		~ReadonlyPackage() noexcept override = default;

	private:
		PackageHeader _header;
		ReadonlyPackageLinker _linker;
		PackageFooter _footer;
		package::SlotState _slot;

	public:
		[[nodiscard]] constexpr cref<PackageHeader> getHeader() const noexcept {
			return _header;
		}

		[[nodiscard]] constexpr cref<ReadonlyPackageLinker> getLinker() const noexcept {
			return _linker;
		}

		[[nodiscard]] constexpr cref<PackageFooter> getFooter() const noexcept {
			return _footer;
		}

		[[nodiscard]] constexpr ref<const package::SlotState> getSlotState() const noexcept {
			return _slot;
		}
	};
}
