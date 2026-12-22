#pragma once

#include "Package.hpp"
#include "Footer/PackageFooter.hpp"
#include "Header/PackageHeader.hpp"
#include "Header/PackageSlot.hpp"
#include "Linker/ReadWritePackageLinker.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg::engine::resource {
	class ReadWritePackage :
		public InheritMeta<ReadWritePackage, Package> {
	public:
		using this_type = ReadWritePackage;

	public:
		ReadWritePackage() = delete;

		ReadWritePackage(
			_Inout_ mref<PackageHeader> header_,
			_Inout_ mref<ReadWritePackageLinker> linker_,
			_Inout_ mref<PackageFooter> footer_,
			_In_ ref<const package::SlotState> slot_ = {}
		) noexcept :
			InheritMeta(),
			_header(::hg::move(header_)),
			_linker(::hg::move(linker_)),
			_footer(::hg::move(footer_)),
			_slot(slot_) {}

		ReadWritePackage(cref<this_type>) = delete;

		ReadWritePackage(mref<this_type>) noexcept = default;

		~ReadWritePackage() noexcept override = default;

	private:
		PackageHeader _header;
		ReadWritePackageLinker _linker;
		PackageFooter _footer;
		package::SlotState _slot;

	public:
		[[nodiscard]] constexpr cref<PackageHeader> getHeader() const noexcept {
			return _header;
		}

		[[nodiscard]] constexpr ref<PackageHeader> getHeader() noexcept {
			return _header;
		}

		[[nodiscard]] constexpr cref<ReadWritePackageLinker> getLinker() const noexcept {
			return _linker;
		}

		[[nodiscard]] constexpr ref<ReadWritePackageLinker> getLinker() noexcept {
			return _linker;
		}

		[[nodiscard]] constexpr cref<PackageFooter> getFooter() const noexcept {
			return _footer;
		}

		[[nodiscard]] constexpr ref<PackageFooter> getFooter() noexcept {
			return _footer;
		}

		[[nodiscard]] constexpr ref<const package::SlotState> getSlotState() const noexcept {
			return _slot;
		}

		[[nodiscard]] constexpr ref<package::SlotState> getSlotState() noexcept {
			return _slot;
		}
	};
}
