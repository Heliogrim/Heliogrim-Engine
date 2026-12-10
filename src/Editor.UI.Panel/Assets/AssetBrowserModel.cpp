#include "AssetBrowserModel.hpp"

#include "AssetBrowserView.hpp"

#include <Engine.Common/String/Utf8String.hpp>

import Editor.UI.Service;
import Engine.Assets.Type;
import std;

using namespace hg::editor::ui;
using namespace hg;

namespace {
	[[nodiscard]] Opt<String> textOf(ref<const std::filesystem::path> path_);

	[[nodiscard]] Opt<fs::Path> pathOfText(ref<const String> text_);
}

/**/

static const auto defaultFilterData = Array {
	service::AssetBrowserFilterEntry { "All", None, {} },
	service::AssetBrowserFilterEntry {
		"Geometry", None,
		{ engine::assets::LandscapeGeometry::typeId, engine::assets::SkeletalGeometry::typeId, engine::assets::StaticGeometry::typeId }
	},
	service::AssetBrowserFilterEntry { "Image", None, { engine::assets::ImageAsset::typeId } },
	service::AssetBrowserFilterEntry { "Material", None, { engine::assets::GraphicsMaterial::typeId } },
	service::AssetBrowserFilterEntry { "Texture", None, { engine::assets::TextureAsset::typeId } }
};

/**/

AssetBrowserModel::AssetBrowserModel(
	ref<AssetBrowserView> view_,
	SharedPtr<service::AssetBrowserService> service_,
	fs::Path basePath_,
	fs::Path currentPath_
) :
	_view(view_),
	service(::hg::move(service_)),
	basePath(::hg::move(basePath_)),
	currentPath(::hg::move(currentPath_)),
	baseFilterData { std::from_range, defaultFilterData },
	currentFilters {} {}

AssetBrowserModel::~AssetBrowserModel() = default;

void AssetBrowserModel::changeFilters(Opt<std::span<const service::AssetBrowserFilterEntry>> nextFilters_) {

	const auto empty = nextFilters_.map_or(
		[](const auto& filters_) {
			return std::ranges::all_of(
				filters_,
				[](const auto& filterEntry_) {
					return filterEntry_.tag == None && filterEntry_.types.empty();
				}
			);
		},
		true
	);

	if (empty) {
		currentFilters = {};
		return changeDirectory(currentPath);
	}

	/**/

	currentFilters = { std::from_range, nextFilters_.value() };
	return changeDirectory(currentPath);
}

void AssetBrowserModel::changeDirectory(ref<const fs::Path> nextPath_) {

	auto entries = Vector<service::AssetBrowserEntry> {};
	service->fetchAll(
		{
			.url = fs::Url { StringView {}, nextPath_ },
			.typeAndTag = std::span { currentFilters }
		},
		entries
	);

	_view.displayItems(entries);

	/**/

	_view.displayFilterItems(
		baseFilterData,
		[](ref<const service::AssetBrowserFilterEntry> parent_, ref<Vector<service::AssetBrowserFilterEntry>> children_) {
			if (parent_.tag != None)
				return;
			children_.emplace_back("Tag", Some(service::AssetTag { "Tag" }), clone(parent_.types));
		}
	);

	/**/

	const auto basePathText = basePath.toUtf8();
	if (not basePathText.has_value()) {
		IM_CORE_WARNF("Asset browser base path is not valid UTF-8; navigation is not displayed.");
		return;
	}

	const auto baseText = toByteString(*basePathText);

	auto proxyUrl = std::filesystem::path { nextPath_ };
	Vector<string> proxyParts {};
	auto hidden = false;

	while (not proxyUrl
		.
		empty() && proxyUrl != proxyUrl.parent_path()
	) {
		auto part = textOf(proxyUrl.filename());
		if (not part.has_value()) {
			hidden = true;
			break;
		}

		proxyParts.emplace_back(::hg::move(part).value());
		proxyUrl = proxyUrl.parent_path();
	}

	if (not hidden && proxyUrl.has_root_name() && proxyUrl.root_name().native().size() != basePath.nativeName().size()) {
		const auto root = textOf(proxyUrl.root_name());
		const auto skip = baseText.size() + 1/* Separator Size */;
		if (not root.has_value()) {
			hidden = true;

		} else {
			proxyParts.push_back(root->size() > skip ? root->substr(skip) : String {});
		}
	}

	if (hidden) {
		return;
	}

	proxyParts.emplace_back(baseText);

	/**/

	auto navItemData = Vector<BrowserNavEntry> {};

	auto fwd = fs::Path {};
	for (auto it { proxyParts.rbegin() }; it != proxyParts.rend(); ++it) {

		const auto& part { *it };
		if (part == baseText) {
			fwd = basePath;
		} else {
			auto partPath = pathOfText(part);
			if (not partPath.has_value()) {
				IM_CORE_WARNF("Asset browser path part is not valid UTF-8; navigation is not displayed.");
				return;
			}

			if (fwd == basePath) {
				fwd = ::hg::move(partPath).value();

			} else {
				fwd = fs::Path { fwd }.push(partPath.value());
			}
		}

		const string title { (part == baseText) ? "Root" : part };

		navItemData.emplace_back(title, fwd);
	}

	/**/

	_view.displayNav(navItemData);

	currentPath = nextPath_;
}

UniquePtr<AssetBrowserModel> editor::ui::makeAssetBrowserModel(
	ref<AssetBrowserView> view_,
	SharedPtr<service::AssetBrowserService> service_,
	fs::Path basePath_,
	fs::Path currentPath_
) {
	return make_uptr<AssetBrowserModel>(
		view_,
		::hg::move(service_),
		::hg::move(basePath_),
		::hg::move(currentPath_)
	);
}

/**/

namespace {
	Opt<String> textOf(ref<const std::filesystem::path> path_) {
		const auto text = toUtf8(path_);
		if (not text.has_value()) {
			IM_CORE_WARNF("Asset browser path is not valid UTF-8 and is hidden.");
			return None;
		}

		return Some(toByteString(*text));
	}

	Opt<fs::Path> pathOfText(ref<const String> text_) {
		const auto text = fromByteString(text_);
		return text.has_value() ? fs::Path::fromUtf8(*text) : None;
	}
}
