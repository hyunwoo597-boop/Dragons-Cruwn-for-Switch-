// PS4NX: item gifting, step 1 (read only). The DATA slots and shared-storage items of the campaign SAVE0.DAT on the
// SD card, named from the game's own ItemList sheet (DRACRO_CK.CPK msgsheet/ItemList_KR.fms on the Asia build).
// Nothing here writes a save. Record layout from the PC port's launcher/inventory_data.h (2.0.0).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dcp::gift {

inline constexpr size_t kItemRecordSize = 0x54;

struct Item {
    int slot = 0;           // DATA slot 0..2
    int index = 0;          // position in the slot's shared storage
    uint32_t definition = 0;
    int level = 1;          // required level as the game shows it
    int attack_min = 0, attack_max = 0;
    std::string name;       // from ItemList; "#<definition>" when the sheet has none
    std::array<uint8_t, kItemRecordSize> record{};
};

struct Slot {
    int slot = 0;
    std::string label;      // "DATA 1 - <first character> Lv.N"
    std::vector<Item> items;
};

struct Inventory {
    bool loaded = false;
    std::string error;      // why nothing was loaded
    std::string save_path;
    std::vector<Slot> slots; // only slots with a character or an item
};

// Reads the save and the item names now (a few hundred milliseconds); call again to refresh.
Inventory Load();

} // namespace dcp::gift
