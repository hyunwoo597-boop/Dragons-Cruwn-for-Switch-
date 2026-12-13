// PS4NX: item gifting, step 1 (read only); see src/gift_items.h.
#include "../src/gift_items.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "cpk_patch.h"
#include "fms_sheet.h"
#include "save_data.h"
#include "../src/nx/nx_platform.h"

namespace dcp::gift {
namespace {

namespace fs = std::filesystem;

constexpr size_t kStorageOffset = 0xC0; // from the start of a DATA slot
constexpr size_t kStorageCapacity = 500;
constexpr size_t kItemFlags = 0x40;
constexpr size_t kItemLevel = 0x4E;
constexpr size_t kItemAttackMin = 0x50;
constexpr size_t kItemAttackMax = 0x51;
constexpr uint32_t kDefinitionMask = 0x1FFFFFF;

uint32_t U32(const std::vector<uint8_t>& b, size_t at) {
    return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}

// The newest campaign SAVE0.DAT under <root>/user/savedata (Boss Battle keeps its copies elsewhere).
fs::path FindSave() {
    std::error_code ec;
    const fs::path root = fs::path(nx_platform_root()) / "user" / "savedata";
    fs::path best;
    fs::file_time_type best_time{};
    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().filename() != "SAVE0.DAT") continue;
        const auto when = it->last_write_time(ec);
        if (ec) { ec.clear(); continue; }
        if (best.empty() || when > best_time) { best = it->path(); best_time = when; }
    }
    return best;
}

std::string Trim(std::string text) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        if (text.compare(i, 3, "@c(") == 0) {
            const size_t close = text.find(')', i);
            if (close != std::string::npos) { i = close + 1; continue; }
        }
        if (text.compare(i, 3, "@/c") == 0) { i += 3; continue; }
        out += text[i++];
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '\n' || out.back() == '\r')) out.pop_back();
    size_t start = 0;
    while (start < out.size() && out[start] == ' ') ++start;
    return out.substr(start);
}

// The item names: the Korean sheet first, then the game's other copies.
std::vector<std::string> ItemNames() {
    const char* game = nx_platform_game_dir();
    if (!game) return {};
    const struct { const char* archive; const char* entry; } sources[] = {
        {"DRACRO_CK.CPK", "msgsheet/ItemList_KR.fms"},
        {"DRACRO.CPK", "msgsheet/ItemList_KR.fms"},
        {"DRACRO_US.CPK", "msgsheet/ItemList_US.fms"},
        {"DRACRO.CPK", "msgsheet/ItemList_US.fms"},
        {"DRACRO.CPK", "msgsheet/ItemList.fms"},
    };
    for (const auto& source : sources) {
        CpkArchive cpk;
        std::string error;
        if (!cpk.Open(fs::path(game) / source.archive, &error)) continue;
        const CpkEntry* entry = cpk.Find(source.entry);
        if (!entry) continue;
        const std::vector<uint8_t> bytes = cpk.Read(*entry, &error);
        if (auto sheet = ParseFms(bytes)) {
            std::printf("Gift: item names from %s %s (%zu)\n", source.archive, source.entry, sheet->records.size());
            return sheet->records;
        }
    }
    std::printf("Gift: no item name sheet found\n");
    return {};
}

} // namespace

Inventory Load() {
    Inventory out;
    const fs::path path = FindSave();
    if (path.empty()) { out.error = "save not found"; return out; }
    out.save_path = path.string();
    const SaveModel model = SaveModel::FromFile(path);
    if (!model.valid()) {
        out.error = model.errors().empty() ? "save cannot be read" : model.errors().front();
        return out;
    }
    const std::vector<std::string> names = ItemNames();
    const std::span<const uint8_t> span = model.bytes();
    const std::vector<uint8_t> bytes(span.begin(), span.end());
    for (int s = 0; s < int(kDataSlotCount); ++s) {
        const DataSlotView* view = model.Slot(s);
        if (!view) continue;
        Slot slot;
        slot.slot = s;
        slot.label = "DATA " + std::to_string(s + 1);
        for (const CharacterView& c : view->characters) {
            if (!c.present) continue;
            slot.label += " - " + c.name + " Lv." + std::to_string(SaveModel::DisplayedLevel(c.level_stored));
            break;
        }
        const size_t base = size_t(s) * kDataSlotStride + kStorageOffset;
        for (size_t i = 0; i < kStorageCapacity; ++i) {
            const size_t at = base + i * kItemRecordSize;
            if (at + kItemRecordSize > bytes.size()) break;
            const uint32_t definition = U32(bytes, at + kItemFlags) & kDefinitionMask;
            if (!definition) continue;
            Item item;
            item.slot = s;
            item.index = int(i);
            item.definition = definition;
            item.level = int(bytes[at + kItemLevel]) + 1;
            item.attack_min = bytes[at + kItemAttackMin];
            item.attack_max = bytes[at + kItemAttackMax];
            item.name = definition < names.size() ? Trim(names[definition]) : std::string();
            if (item.name.empty()) item.name = "#" + std::to_string(definition);
            std::memcpy(item.record.data(), bytes.data() + at, kItemRecordSize);
            slot.items.push_back(std::move(item));
        }
        const bool any_character = std::any_of(view->characters.begin(), view->characters.end(),
                                               [](const CharacterView& c) { return c.present; });
        if (any_character || !slot.items.empty()) out.slots.push_back(std::move(slot));
    }
    out.loaded = true;
    std::printf("Gift: %s, %zu DATA slot(s)\n", out.save_path.c_str(), out.slots.size());
    return out;
}

} // namespace dcp::gift
