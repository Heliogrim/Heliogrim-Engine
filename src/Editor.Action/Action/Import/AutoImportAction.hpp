#pragma once

#include <Engine.Common/Sal.hpp>

#include "ImportAction.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Assets.Type;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Resource;
import Engine.Storage.Registry;
#endif

namespace hg::engine::storage::system {
	class PackageStorage;
}

namespace hg::editor {
	class AutoImportAction :
		public InheritMeta<AutoImportAction, ImportAction> {
	public:
		AutoImportAction() noexcept;

		AutoImportAction(
			_In_ mref<engine::storage::FileUrl> importFile_,
			_In_ mref<engine::res::ImportDestination> importDestination_
		) noexcept;

		~AutoImportAction() override;

	private:
		engine::storage::FileUrl _importFile;
		engine::res::ImportDestination _importDestination;

		Vector<Arci<engine::assets::Asset>> _generatedAssets;
		Arci<engine::storage::system::PackageStorage> _generatedPackage;

	public:
		[[nodiscard]] engine::storage::FileUrl getImportFile() const noexcept;

		[[nodiscard]] cref<decltype(_generatedAssets)> generatedAssets() const noexcept;

	private:
		std::atomic_flag _running;
		mutable Signal _finished;
		bool _failed;

	private:
		void setRunning();

		void setFinished();

	public:
		[[nodiscard]] bool isReversible() const noexcept override;

		[[nodiscard]] bool isPending() const noexcept override;

		[[nodiscard]] bool isRunning() const noexcept override;

		[[nodiscard]] bool isFinished() const noexcept override;

	public:
		Result<void, std::runtime_error> apply() override;

		Result<void, std::runtime_error> revoke() override;

		Result<void, std::runtime_error> undo() override;

	public:
		[[nodiscard]] ref<Signal> finished() const noexcept override;
	};

	/**
	 * Stores the assets as a new package next to `baseFileUrl_`; refuses (and emits to the sink) if an asset may not be stored.
	 */
	[[nodiscard]] Result<Arci<engine::storage::system::PackageStorage>, engine::diag::Diagnostics> autoStoreAssets(
		_In_ ref<const engine::storage::FileUrl> baseFileUrl_,
		_In_ ref<const Vector<Arci<engine::assets::Asset>>> assets_,
		_Inout_ ref<engine::diag::DiagnosticSink> sink_
	);
}
