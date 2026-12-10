#pragma once

#include <Engine.Common/Sal.hpp>

#include "EditorUiModel.hpp"
#include "EditorUiServices.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Core;
#endif

namespace hg {
	struct AssetGuid;
}

namespace hg::editor {
	class EditorEngine;
}

namespace hg::editor::ui {
	class SceneEditorController;
	class EditorShell;
	class PanelRegistry;
}

namespace hg::engine::reflow::uikit {
	class NotificationCenter;
	class NotificationHost;
}

namespace hg::engine::assets {
	class FontAsset;
}

namespace hg::editor {
	class EditorUI final :
		public engine::core::SubModule {
	public:
		using this_type = EditorUI;

	public:
		explicit EditorUI(_In_ ref<EditorEngine> engine_);

		~EditorUI() override;

	private:
		static Opt<ref<EditorUI>> _cached;
		CompactSet<engine::core::SubModuleDependency> _dependencies;

	public:
		[[nodiscard]] static Opt<ref<EditorUI>> getEditorUI();

		[[nodiscard]] engine::core::DependencyKey moduleKey() const noexcept override;

		[[nodiscard]] cref<CompactSet<engine::core::SubModuleDependency>> dependencies() const noexcept override;

	public:
		void setup() override;

		void start() override;

		void stop() override;

		void destroy() override;

	private:
		ui::EditorUiModel _uiModel;
		ui::EditorUiServices _uiServices;

	private:
	public:
		UniquePtr<ui::SceneEditorController> _sceneEditorController;
		sptr<engine::reflow::uikit::NotificationCenter> _notificationCenter;
		sptr<engine::reflow::uikit::NotificationHost> _notificationHost;
		UniquePtr<ui::PanelRegistry> _panelRegistry;
		UniquePtr<ui::EditorShell> _shell;

	public:
		[[nodiscard]] sptr<engine::reflow::uikit::NotificationCenter> notificationCenter() const noexcept;

	public:
		[[nodiscard]] ref<ui::EditorUiModel> getEditorModel() noexcept;

		[[nodiscard]] ref<const ui::EditorUiModel> getEditorModel() const noexcept;

		[[nodiscard]] ref<const ui::EditorUiServices> getEditorServices() const noexcept;

	public:
		[[nodiscard]] ref<const AssetGuid> getDefaultFontGuid() const noexcept;

		[[nodiscard]] nmpt<engine::assets::FontAsset> getDefaultFont() const noexcept;
	};
}
