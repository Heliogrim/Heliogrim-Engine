#include "PassState.hpp"

import Engine.Accel.Effect;
import Engine.Diagnostics;
import Engine.Graphics.Types;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	struct Attachment {
		ref<const DeclaredAccess> access;
		ref<const ImageDesc> desc;
	};

	[[nodiscard]] u32 layerCount(ref<const DeclaredAccess> access_, ref<const ImageDesc> desc_) noexcept;
}

Result<Vector<engine::accel::FixedState>, Vector<engine::diag::Diagnostic>> engine::render::graph::derivePassStates(
	ref<const Vector<PassHandle>> ordered_,
	ref<const ExpandedGraph> graph_
) {
	using result_type = Result<Vector<accel::FixedState>, Vector<diag::Diagnostic>>;

	const auto& decl = graph_.declaration;
	auto states = Vector<accel::FixedState> {};
	auto diags = Vector<diag::Diagnostic> {};
	states.reserve(ordered_.size());

	for (const auto handle : ordered_) {
		const auto& pass = decl.passes[handle.index];
		auto& state = states.emplace_back();
		// Raster/blend state is effect-specific; views, formats and samples apply to every pass.
		if (pass.effect) {
			state.raster = pass.raster;
		}

		state.viewMask = pass.views;

		auto attachments = Vector<Attachment> {};
		const auto collect = [&](ref<const DeclaredAccess> access_) -> ptr<const ImageDesc> {
			const auto* desc = std::get_if<ImageDesc>(&decl.resources[access_.view.handle.index].desc);
			if (desc != nullptr) {
				attachments.push_back(Attachment { access_, *desc });
			}

			return desc;
		};

		const auto format = [&](ref<const DeclaredAccess> access_, ref<const ImageDesc> desc_) {
			const auto mapped = graphics::api::vkTranslateFormat(desc_.format);
			if (mapped == graphics::TextureFormat::eUndefined) {
				diags.push_back(
					diag::Diagnostic::error(
						codes::rg("unmapped-attachment-format"),
						std::format(
							"pass '{}' uses '{}' in a format without an engine equivalent",
							pass.name,
							decl.resources[access_.view.handle.index].name
						)
					).at(locate(access_.where))
				);
			}

			return mapped;
		};

		/**/

		auto depthFound = false;
		const auto depth = [&](ref<const DeclaredAccess> access_) {
			if (depthFound || not(access_.access & (AccessFlags { Access::eDepthWrite } | Access::eDepthRead))) {
				return;
			}

			if (const auto* desc = collect(access_); desc != nullptr) {
				depthFound = true;
				state.depthFormat = format(access_, *desc);
				if (graphics::isStencilFormat(state.depthFormat)) {
					state.stencilFormat = state.depthFormat;
				}
			}
		};

		for (const auto& write : pass.writes) {
			// shortcut: a resolve target is declared eColorWrite and joins the sample-count check, add a resolve access when MSAA resolves go through the graph
			if (write.access & Access::eColorWrite) {
				if (const auto* desc = collect(write); desc != nullptr) {
					state.colorFormats.push_back(format(write, *desc));
				}
			}

			depth(write);
		}

		for (const auto& read : pass.reads) {
			depth(read);
		}

		/**/

		if (not pass.raster.blend.empty() && pass.raster.blend.size() != state.colorFormats.size()) {
			diags.push_back(
				diag::Diagnostic::error(
					codes::rg("blend-count-mismatch"),
					std::format(
						"pass '{}' declares {} blend entries for {} colour attachments",
						pass.name,
						pass.raster.blend.size(),
						state.colorFormats.size()
					)
				).at(locate(pass.where))
			);
		}

		auto sampled = false;
		for (const auto& [access, desc] : attachments) {
			const auto samples = static_cast<u8>(static_cast<u32>(desc.samples));
			if (not sampled) {
				state.samples = samples;
				sampled = true;

			} else if (state.samples != samples) {
				diags.push_back(
					diag::Diagnostic::error(
						codes::rg("mixed-attachment-samples"),
						std::format("pass '{}' mixes attachment sample counts {} and {}", pass.name, state.samples, samples)
					).at(locate(access.where))
				);
				break;
			}
		}

		// Fixed form: every view needs a layer; record-time form: the widest possible mask must fit.
		const auto needed = pass.maxViews != 0uL ? pass.maxViews : static_cast<u32>(std::bit_width(pass.views));
		if (needed != 0uL) {
			for (const auto& [access, desc] : attachments) {
				if (needed > layerCount(access, desc)) {
					diags.push_back(
						diag::Diagnostic::error(
							codes::rg("view-mask-exceeds-layers"),
							std::format(
								"pass '{}' renders {} views into '{}', which has {} layers",
								pass.name,
								needed,
								decl.resources[access.view.handle.index].name,
								layerCount(access, desc)
							)
						).at(locate(access.where))
					);
					break;
				}
			}
		}
	}

	if (not diags.empty()) {
		return result_type::unexpected(std::move(diags));
	}

	return result_type::expected(std::move(states));
}

/**/

namespace {
	[[nodiscard]] u32 layerCount(ref<const DeclaredAccess> access_, ref<const ImageDesc> desc_) noexcept {
		const auto& layers = access_.view.layers;
		const auto count = layers.count == Range::remaining ?
			std::max(desc_.layers, 1u) - std::min(layers.first, std::max(desc_.layers, 1u)) :
			layers.count;
		return count;
	}
}
