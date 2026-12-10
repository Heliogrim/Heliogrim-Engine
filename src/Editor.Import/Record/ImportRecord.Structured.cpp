// clang-format off
#include "ImportRecord.hpp"

#include "ImportRecord.Structured.hpp"
// clang-format on

#include <Engine.Common/String/Utf8String.hpp>

#include "../Diagnostic/Codes.hpp"

import Engine.Assets;
import Engine.Common;
import Engine.Crypto;
import Engine.Diagnostics;
import Engine.Filesystem;
import Engine.Resource.Archive;
import Engine.Serialization;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace {
	using engine::serialization::StructScopedSlot;
	using Param = Variant<f32, math::vec3, math::vec4>;

	extern const String typeKey;

	void note(ref<const StructScopedSlot> s_, ref<bool> readOnly_);

	template <typename Type_>
	void put(ref<StructScopedSlot> s_, ref<const String> key_, const Type_ value_);

	void putString(ref<StructScopedSlot> s_, ref<const String> key_, ref<const String> value_);

	template <typename Type_>
	void take(ref<const StructScopedSlot> s_, ref<const String> key_, ref<Type_> value_);

	void takeString(ref<const StructScopedSlot> s_, ref<const String> key_, ref<String> value_);

	String indexKey(const size_t i_);

	void writeStamp(mref<StructScopedSlot> s_, ref<const FileStamp> stamp_);

	void readStamp(ref<const StructScopedSlot> s_, ref<FileStamp> stamp_, ref<bool> readOnly_, ref<bool> ok_);

	void writeGuid(mref<StructScopedSlot> s_, ref<const AssetGuid> g_);

	void readGuid(ref<const StructScopedSlot> s_, ref<AssetGuid> g_, ref<bool> readOnly_);

	void writeOverride(mref<StructScopedSlot> s_, ref<const Override> ov_);

	bool readOverrideKind(ref<const StructScopedSlot> s_, ref<Override> ov_, ref<bool> readOnly_);

	bool readOverride(ref<const StructScopedSlot> s_, ref<Override> ov_, ref<bool> readOnly_);
}

namespace hg::engine::serialization {
	template <>
	void access::Structure<ImportRecord>::serialize(const ImportRecord& self_, mref<StructScopedSlot> record_) {
		auto record = std::move(record_);
		put<u64>(record, typeKey, "ImportRecord"_typeId.data);
		put<u16>(record, "version", self_.storedVersion);
		writeStamp(record.insertStructSlot("source"), self_.source);

		{
			auto deps = record.insertStructSlot("dependencies");
			for (auto i = 0uz; i < self_.dependencies.size(); ++i) {
				writeStamp(deps.insertStructSlot(indexKey(i)), self_.dependencies[i]);
			}
		}

		putString(record, "translatorId", self_.translatorId);
		put<u32>(record, "translatorVersion", self_.translatorVersion);

		{
			auto settings = record.insertStructSlot("settings");
			auto i = 0uz;
			for (const auto& [id, value] : self_.settings.values) {
				auto item = settings.insertStructSlot(indexKey(i++));
				putString(item, "id", id);
				put<u8>(item, "kind", static_cast<u8>(value.index()));
				switch (value.index()) {
					case 0: put<u8>(item, "v", std::get<0>(value) ? u8 { 1 } : u8 { 0 }); break;
					case 1: put<s64>(item, "v", std::get<1>(value)); break;
					case 2: put<f64>(item, "v", std::get<2>(value)); break;
					default: putString(item, "v", std::get<3>(value)); break;
				}
			}
		}

		{
			auto parts = record.insertStructSlot("partMap");
			auto i = 0uz;
			for (const auto& [key, part] : self_.partMap) {
				auto item = parts.insertStructSlot(indexKey(i++));
				putString(item, "key", key);
				writeGuid(item.insertStructSlot("guid"), part.guid);
				put<u64>(item, "type", part.type.data);
				put<u8>(item, "missing", part.missing ? u8 { 1 } : u8 { 0 });
				put<u8>(item, "excluded", part.excluded ? u8 { 1 } : u8 { 0 });
			}
		}

		{
			auto overrides = record.insertStructSlot("overrides");
			auto i = 0uz;
			for (const auto& [part, items] : self_.overrides) {
				auto entry = overrides.insertStructSlot(indexKey(i++));
				putString(entry, "part", part);
				auto list = entry.insertStructSlot("items");
				auto j = 0uz;
				for (const auto& [key, ov] : items) {
					auto item = list.insertStructSlot(indexKey(j++));
					putString(item, "key", key);
					writeOverride(item.insertStructSlot("o"), ov);
				}
			}
		}

		put<u8>(record, "state", static_cast<u8>(self_.state));
		put<s64>(record, "importedAt", self_.importedAt);
	}

	template <>
	void access::Structure<ImportRecord>::hydrate(ref<const StructScopedSlot> record_, ref<ImportRecord> target_) {
		if (not hydrateRecord(record_, target_)) {
			// fail closed: a rejected record (e.g. an escaping stamp path) must not reach `ChangeDetection`
			target_ = ImportRecord {};
			target_.readOnly = true;
		}
	}
}

bool hg::editor::import::hydrateRecord(ref<const engine::serialization::StructScopedSlot> record_, ref<ImportRecord> target_) {
	using engine::serialization::StructScopedSlot;
	auto ok = true;
	take<u16>(record_, "version", target_.storedVersion);
	target_.readOnly = target_.storedVersion > ImportRecord::version;
	auto& ro = target_.readOnly;
	if (record_.hasRecordSlot("source")) {
		readStamp(record_.getStructSlot("source"), target_.source, ro, ok);
	}

	if (record_.hasRecordSlot("dependencies")) {
		const auto deps = record_.getStructSlot("dependencies");
		for (auto i = 0uz; deps.hasRecordSlot(indexKey(i)); ++i) {
			auto stamp = FileStamp {};
			readStamp(deps.getStructSlot(indexKey(i)), stamp, ro, ok);
			target_.dependencies.push_back(std::move(stamp));
		}
		note(deps, ro);
	}

	takeString(record_, "translatorId", target_.translatorId);
	take<u32>(record_, "translatorVersion", target_.translatorVersion);

	if (record_.hasRecordSlot("settings")) {
		const auto settings = record_.getStructSlot("settings");
		for (auto i = 0uz; settings.hasRecordSlot(indexKey(i)); ++i) {
			const auto item = settings.getStructSlot(indexKey(i));
			auto id = String {};
			takeString(item, "id", id);
			auto kind = u8 { 0 };
			take<u8>(item, "kind", kind);
			switch (kind) {
				case 0: {
					auto b = u8 { 0 };
					take<u8>(item, "v", b);
					target_.settings.values.insert_or_assign(id, SettingValue { b != 0 });
					break;
				}
				case 1: {
					auto v = s64 { 0 };
					take<s64>(item, "v", v);
					target_.settings.values.insert_or_assign(id, SettingValue { v });
					break;
				}
				case 2: {
					auto v = f64 { 0 };
					take<f64>(item, "v", v);
					target_.settings.values.insert_or_assign(id, SettingValue { v });
					break;
				}
				case 3: {
					auto v = String {};
					takeString(item, "v", v);
					target_.settings.values.insert_or_assign(id, SettingValue { std::move(v) });
					break;
				}
				default: ro = true; break; // an unknown setting kind is data this version cannot keep
			}
			note(item, ro);
		}
		note(settings, ro);
	}

	if (record_.hasRecordSlot("partMap")) {
		const auto parts = record_.getStructSlot("partMap");
		for (auto i = 0uz; parts.hasRecordSlot(indexKey(i)); ++i) {
			const auto item = parts.getStructSlot(indexKey(i));
			auto key = String {};
			takeString(item, "key", key);
			auto entry = PartEntry {};
			if (item.hasRecordSlot("guid")) {
				readGuid(item.getStructSlot("guid"), entry.guid, ro);
			}
			auto type = u64 { 0 };
			take<u64>(item, "type", type);
			entry.type = AssetTypeId { type };
			auto missing = u8 { 0 };
			take<u8>(item, "missing", missing);
			entry.missing = missing != 0;
			auto excluded = u8 { 0 };
			take<u8>(item, "excluded", excluded);
			entry.excluded = excluded != 0;
			target_.partMap.insert_or_assign(std::move(key), entry);
			note(item, ro);
		}
		note(parts, ro);
	}

	if (record_.hasRecordSlot("overrides")) {
		const auto overrides = record_.getStructSlot("overrides");
		for (auto i = 0uz; overrides.hasRecordSlot(indexKey(i)); ++i) {
			const auto entry = overrides.getStructSlot(indexKey(i));
			auto part = String {};
			takeString(entry, "part", part);
			auto& map = target_.overrides[part];
			if (not entry.hasRecordSlot("items")) {
				note(entry, ro);
				continue;
			}
			const auto list = entry.getStructSlot("items");
			for (auto j = 0uz; list.hasRecordSlot(indexKey(j)); ++j) {
				const auto item = list.getStructSlot(indexKey(j));
				auto key = String {};
				takeString(item, "key", key);
				auto ov = Override {};
				if (item.hasRecordSlot("o") && readOverride(item.getStructSlot("o"), ov, ro)) {
					map.insert_or_assign(std::move(key), std::move(ov));

				} else {
					ro = true; // an unknown override kind is data this version cannot keep
				}
				note(item, ro);
			}
			note(list, ro);
			note(entry, ro);
		}
		note(overrides, ro);
	}

	auto state = u8 { 0 };
	take<u8>(record_, "state", state);
	target_.state = state <= static_cast<u8>(RecordState::eSourceMissing) ? static_cast<RecordState>(state) : RecordState::eNormal;
	take<s64>(record_, "importedAt", target_.importedAt);
	note(record_, ro);
	return ok;
}

/**/

namespace {
	const String typeKey = String { engine::serialization::Symbols::Type.str };

	/** Call once a struct is fully read: unknown keys keep the load but make the record read-only. */
	void note(ref<const StructScopedSlot> s_, ref<bool> readOnly_) {
		readOnly_ |= s_.reportUnreadKeys();
	}

	template <typename Type_>
	void put(ref<StructScopedSlot> s_, ref<const String> key_, const Type_ value_) {
		s_.insertSlot<Type_>(key_) << value_;
	}

	void putString(ref<StructScopedSlot> s_, ref<const String> key_, ref<const String> value_) {
		s_.insertSlot<String>(key_) << value_;
	}

	/** Absent keys leave the target untouched. */
	template <typename Type_>
	void take(ref<const StructScopedSlot> s_, ref<const String> key_, ref<Type_> value_) {
		if (s_.hasRecordSlot(key_)) {
			s_.getSlot<Type_>(key_) >> value_;
		}
	}

	void takeString(ref<const StructScopedSlot> s_, ref<const String> key_, ref<String> value_) {
		if (s_.hasRecordSlot(key_)) {
			s_.getSlot<String>(key_) >> value_;
		}
	}

	String indexKey(const size_t i_) {
		return std::to_string(i_);
	}

	void writeStamp(mref<StructScopedSlot> s_, ref<const FileStamp> stamp_) {
		auto s = std::move(s_);
		// writeRecord refuses a record with a stamp path lacking UTF-8 form before it gets here
		if (const auto text = stamp_.path.toUtf8(); text.has_value()) {
			putString(s, "path", toByteString(*text));
		}
		put<u64>(s, "size", stamp_.size);
		put<s64>(s, "mtime", stamp_.mtime);
		putString(s, "hash", engine::crypto::toHex(stamp_.hash));
	}

	void readStamp(ref<const StructScopedSlot> s_, ref<FileStamp> stamp_, ref<bool> readOnly_, ref<bool> ok_) {
		auto path = String {};
		takeString(s_, "path", path);
		const auto text = fromByteString(path);
		auto parsed = text.has_value() ? fs::Path::fromUtf8(*text) : None;
		if (not parsed.has_value()) {
			ok_ = false;
			stamp_.path = {};

		} else {
			// a stamp path is project-relative: absolute, rooted or escaping paths would let a crafted record read any file
			const auto native = std::filesystem::path { parsed->native() }.lexically_normal();
			if (native.has_root_name() || native.has_root_directory() || std::ranges::contains(native, std::filesystem::path { ".." })) {
				ok_ = false;
			}
			stamp_.path = ::hg::move(parsed).value();
		}
		take<u64>(s_, "size", stamp_.size);
		take<s64>(s_, "mtime", stamp_.mtime);
		auto hex = String {};
		takeString(s_, "hash", hex);
		if (s_.hasRecordSlot("hash")) {
			if (const auto digest = engine::crypto::fromHex(hex)) {
				stamp_.hash = *digest;

			} else {
				ok_ = false;
			}
		}
		note(s_, readOnly_);
	}

	void writeGuid(mref<StructScopedSlot> s_, ref<const AssetGuid> g_) {
		auto s = std::move(s_);
		put<u32>(s, "pre", g_.pre);
		put<u16>(s, "c0", g_.c0);
		put<u16>(s, "c1", g_.c1);
		put<u64>(s, "post", g_.post);
	}

	void readGuid(ref<const StructScopedSlot> s_, ref<AssetGuid> g_, ref<bool> readOnly_) {
		take<u32>(s_, "pre", g_.pre);
		take<u16>(s_, "c0", g_.c0);
		take<u16>(s_, "c1", g_.c1);
		take<u64>(s_, "post", g_.post);
		note(s_, readOnly_);
	}

	void writeOverride(mref<StructScopedSlot> s_, ref<const Override> ov_) {
		auto s = std::move(s_);
		put<u8>(s, "kind", static_cast<u8>(ov_.index()));
		switch (ov_.index()) {
			case 0: writeGuid(s.insertStructSlot("v"), std::get<0>(ov_)); break;
			case 1: putString(s, "v", std::get<1>(ov_)); break;
			case 2: put<u64>(s, "v", std::get<2>(ov_).data); break;
			default: {
				const auto& p = std::get<3>(ov_);
				put<u8>(s, "pkind", static_cast<u8>(p.index()));
				auto v = s.insertStructSlot("v");
				if (const auto* f = std::get_if<0>(&p)) {
					put<f32>(v, "x", *f);

				} else if (const auto* v3 = std::get_if<1>(&p)) {
					put<f32>(v, "x", v3->x);
					put<f32>(v, "y", v3->y);
					put<f32>(v, "z", v3->z);

				} else {
					const auto& v4 = std::get<2>(p);
					put<f32>(v, "x", v4.x);
					put<f32>(v, "y", v4.y);
					put<f32>(v, "z", v4.z);
					put<f32>(v, "w", v4.w);
				}
				break;
			}
		}
	}

	bool readOverrideKind(ref<const StructScopedSlot> s_, ref<Override> ov_, ref<bool> readOnly_) {
		auto kind = u8 { 0 };
		take<u8>(s_, "kind", kind);
		if (not s_.hasRecordSlot("v")) {
			return false;
		}
		switch (kind) {
			case 0: {
				auto g = AssetGuid {};
				readGuid(s_.getStructSlot("v"), g, readOnly_);
				ov_ = Override { std::in_place_index<0>, g };
				return true;
			}
			case 1: {
				auto str = String {};
				takeString(s_, "v", str);
				ov_ = Override { std::in_place_index<1>, std::move(str) };
				return true;
			}
			case 2: {
				auto d = u64 { 0 };
				take<u64>(s_, "v", d);
				ov_ = Override { std::in_place_index<2>, AssetTypeId { d } };
				return true;
			}
			case 3: {
				auto pkind = u8 { 0 };
				take<u8>(s_, "pkind", pkind);
				const auto v = s_.getStructSlot("v");
				auto x = 0.F, y = 0.F, z = 0.F, w = 0.F;
				take<f32>(v, "x", x);
				take<f32>(v, "y", y);
				take<f32>(v, "z", z);
				take<f32>(v, "w", w);
				note(v, readOnly_);
				if (pkind == 0) {
					ov_ = Override { std::in_place_index<3>, Param { x } };

				} else if (pkind == 1) {
					ov_ = Override { std::in_place_index<3>, Param { math::vec3 { x, y, z } } };

				} else {
					// unknown tags load as vec4 and keep the record read-only: data this version cannot keep
					readOnly_ |= pkind != 2;
					ov_ = Override { std::in_place_index<3>, Param { math::vec4 { x, y, z, w } } };
				}
				return true;
			}
			default: return false;
		}
	}

	bool readOverride(ref<const StructScopedSlot> s_, ref<Override> ov_, ref<bool> readOnly_) {
		const auto ok = readOverrideKind(s_, ov_, readOnly_);
		note(s_, readOnly_);
		return ok;
	}
}
