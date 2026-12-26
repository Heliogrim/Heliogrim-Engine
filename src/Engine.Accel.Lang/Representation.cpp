module;

#include <cassert>
#include <stddef.h>

module Engine.Accel.Lang;

import Engine.Common;
import std;

using namespace hg::engine::accel;
using namespace hg;

lang::Representation::Representation(cref<this_type> other_) :
	globalScope(),
	mainEntry(),
	symbolTable() {
	// mainEntry is not copied; the source must not have one (asserted below).

	for (const auto& outbound : other_.globalScope.outbound) {
		globalScope.outbound.emplace_back(make_uptr<Variable>(*outbound));
	}

	for (const auto& inbound : other_.globalScope.inbound) {
		globalScope.inbound.emplace_back(make_uptr<Variable>(*inbound));
	}

	assert(other_.mainEntry == nullptr);

	for (const auto& symbol : other_.symbolTable) {

		if (symbol->fn.type == SymbolType::eFunctionSymbol) {

			// The copied function symbol loses its back reference; its data is null.

			auto fnSymbol = make_uptr<Symbol>(
				clone(symbol->symbolId),
				FunctionSymbol {
					SymbolType::eFunctionSymbol,
					nullptr
				}
			);
			fnSymbol->symbolName = symbol->symbolName;
			symbolTable.emplace(std::move(fnSymbol));

		} else if (symbol->fn.type == SymbolType::eVariableSymbol) {

			Vector<uptr<Variable>>* set = nullptr;

			const auto iter = std::ranges::find(
				other_.globalScope.outbound,
				symbol->var.data.get(),
				[](const auto& outbound_) {
					return outbound_.get();
				}
			);

			ptrdiff_t offset = 0;
			if (iter != other_.globalScope.outbound.end()) {
				set = &globalScope.outbound;
				offset = std::distance(other_.globalScope.outbound.begin(), iter);

			}

			if (set == nullptr) {
				const auto iter = std::ranges::find(
					other_.globalScope.inbound,
					symbol->var.data.get(),
					[](const auto& inbound_) {
						return inbound_.get();
					}
				);

				if (iter != other_.globalScope.inbound.end()) {
					set = &globalScope.inbound;
					offset = std::distance(other_.globalScope.inbound.begin(), iter);
				}
			}

			assert(set != nullptr);

			const auto& bref = set->at(offset);
			auto varSymbol = make_uptr<Symbol>(
				clone(symbol->symbolId),
				VariableSymbol {
					SymbolType::eVariableSymbol,
					bref.get()
				}
			);
			varSymbol->symbolName = symbol->symbolName;
			symbolTable.emplace(std::move(varSymbol));
		}
	}
}
