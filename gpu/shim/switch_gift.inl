// PS4NX: item gifting screen (Online tab > 아이템 전달), step 1: pick a Switch party member and a storage item and see
// it as the receiver will. Sending comes in the next step; nothing here changes a save. Included by dcp_options_menu.cpp.
// gift_items.h is included at the top of dcp_options_menu.cpp (global namespace).

extern "C" int runtime_gift_peers(char (*names)[48], uint64_t* accounts, int* switch_build, int max, int* in_room);

namespace {

struct GiftPeerView {
    std::string name;
    uint64_t account = 0;
};
bool gift_in_room = false;

bool gift_open = false;
bool gift_picking = false;          // the item list is shown
dcp::gift::Inventory gift_inventory;
int gift_peer = 0;                  // index into the room's Switch players
int gift_slot = 0;                  // index into gift_inventory.slots
int gift_cursor = 0;                // item under the cursor in the list
int gift_chosen_slot = -1, gift_chosen_item = -1;
std::string gift_status;

std::vector<GiftPeerView> GiftReceivers() {
    char names[4][48] = {};
    uint64_t accounts[4] = {};
    int switch_build[4] = {};
    int in_room = 0;
    const int n = runtime_gift_peers(names, accounts, switch_build, 4, &in_room);
    gift_in_room = in_room != 0;
    std::vector<GiftPeerView> out;
    for (int i = 0; i < n; ++i)
        if (switch_build[i]) out.push_back({names[i], accounts[i]});
    return out;
}

const dcp::gift::Item* GiftChosen() {
    if (gift_chosen_slot < 0 || gift_chosen_slot >= int(gift_inventory.slots.size())) return nullptr;
    const auto& items = gift_inventory.slots[size_t(gift_chosen_slot)].items;
    return gift_chosen_item >= 0 && gift_chosen_item < int(items.size()) ? &items[size_t(gift_chosen_item)] : nullptr;
}

std::string GiftAttack(const dcp::gift::Item& item) {
    // Only weapons (item list 187..348) carry an attack range; other gear keeps unrelated bytes there (PC port 2.0.0
    // inventory_data.cpp HasAttack).
    const bool weapon = item.definition >= 187 && item.definition < 349;
    if (!weapon || item.attack_min > item.attack_max || (!item.attack_min && !item.attack_max)) return "-";
    if (item.attack_min == item.attack_max) return std::to_string(item.attack_min);
    return std::to_string(item.attack_min) + " - " + std::to_string(item.attack_max);
}

} // namespace

void ResetGift() { gift_open = false; gift_picking = false; }

void OpenGift() {
    gift_open = true;
    gift_picking = false;
    gift_inventory = dcp::gift::Load();
    gift_slot = std::clamp(gift_slot, 0, std::max(0, int(gift_inventory.slots.size()) - 1));
    gift_chosen_slot = gift_chosen_item = -1;
    gift_status.clear();
    if (!gift_inventory.loaded) gift_status = "세이브를 읽지 못했습니다: " + gift_inventory.error;
}

bool HandleGift() {
    if (!gift_open) return false;
    const auto press = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
    const auto repeat = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
    const bool a = press(ImGuiKey_GamepadFaceDown) || press(ImGuiKey_Enter);
    const bool b = press(ImGuiKey_GamepadFaceRight) || press(ImGuiKey_Escape);
    const int lr = int(press(ImGuiKey_GamepadDpadRight) || press(ImGuiKey_RightArrow)) -
                   int(press(ImGuiKey_GamepadDpadLeft) || press(ImGuiKey_LeftArrow));
    const int ud = int(repeat(ImGuiKey_GamepadDpadDown) || repeat(ImGuiKey_DownArrow)) -
                   int(repeat(ImGuiKey_GamepadDpadUp) || repeat(ImGuiKey_UpArrow));
    if (gift_picking) {
        if (b) { gift_picking = false; return true; }
        if (gift_inventory.slots.empty()) return true;
        if (lr) {
            const int n = int(gift_inventory.slots.size());
            gift_slot = (gift_slot + lr + n) % n;
            gift_cursor = 0;
        }
        const auto& items = gift_inventory.slots[size_t(gift_slot)].items;
        if (ud && !items.empty()) gift_cursor = std::clamp(gift_cursor + ud, 0, int(items.size()) - 1);
        if (a && !items.empty()) {
            gift_chosen_slot = gift_slot;
            gift_chosen_item = gift_cursor;
            gift_picking = false;
            gift_status.clear();
        }
        return true;
    }
    if (b) { gift_open = false; return true; }
    if (lr) {
        const int n = int(GiftReceivers().size());
        if (n) gift_peer = (gift_peer + lr + n) % n;
    }
    if (press(ImGuiKey_GamepadFaceUp)) { // Y: pick an item
        if (gift_inventory.loaded && !gift_inventory.slots.empty()) { gift_picking = true; gift_cursor = 0; }
    }
    if (a) {
        if (GiftReceivers().empty()) gift_status = "같은 방에 스위치 파티원이 없습니다.";
        else if (!GiftChosen()) gift_status = "Y 버튼으로 보낼 아이템을 먼저 고르세요.";
        else gift_status = "전달 기능은 다음 업데이트에서 켜집니다. (1단계: 화면 확인용)";
    }
    return true;
}

void DrawGift(float em) {
    if (!gift_open) return;
    auto* draw = ImGui::GetForegroundDrawList();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float W = screen.x, H = screen.y, left = W * .15f, right = W * .85f;
    const ImU32 gold = IM_COL32(224, 191, 125, 255), ivory = IM_COL32(241, 230, 210, 255), dim = IM_COL32(150, 140, 125, 255);
    ImFont* font = ImGui::GetFont();
    const auto centered = [&](float y, float size, ImU32 col, const std::string& txt) {
        const float width = font->CalcTextSizeA(size, FLT_MAX, 0, txt.c_str()).x;
        draw->AddText(font, size, ImVec2((W - width) * .5f, y), col, txt.c_str());
    };
    const auto text = [&](float x, float y, float size, ImU32 col, const std::string& txt) {
        draw->AddText(font, size, ImVec2(x, y), col, txt.c_str());
    };
    draw->AddRectFilled(ImVec2(0, 0), screen, IM_COL32(10, 8, 12, 252));
    draw->AddRectFilled(ImVec2(left, H * .05f), ImVec2(right, H * .95f), IM_COL32(30, 24, 22, 255), 5);
    draw->AddRect(ImVec2(left, H * .05f), ImVec2(right, H * .95f), gold, 5.0f, 2.0f, ImDrawFlags_None);
    const float x = left + em * 2, value_x = left + (right - left) * .32f;

    if (gift_picking) {
        centered(H * .075f, em * 1.5f, gold, "아이템 선택");
        if (gift_inventory.slots.empty()) { centered(H * .45f, em, ivory, "창고에 아이템이 없습니다."); return; }
        const auto& slot = gift_inventory.slots[size_t(gift_slot)];
        centered(H * .14f, em * 1.1f, ivory, "<  " + slot.label + "  >");
        const int rows = 11;
        const int first = std::clamp(gift_cursor - rows / 2, 0, std::max(0, int(slot.items.size()) - rows));
        const float line = H * .056f;
        if (slot.items.empty()) centered(H * .45f, em, ivory, "이 DATA의 창고에 아이템이 없습니다.");
        for (int i = first; i < std::min(int(slot.items.size()), first + rows); ++i) {
            const auto& item = slot.items[size_t(i)];
            const float y = H * .21f + float(i - first) * line;
            if (i == gift_cursor)
                draw->AddRectFilled({left + em, y - line * .08f}, {right - em, y + line * .92f}, IM_COL32(60, 47, 34, 255), em * .2f);
            text(x, y, em, i == gift_cursor ? gold : ivory, item.name);
            text(left + (right - left) * .62f, y, em, ivory, "Lv." + std::to_string(item.level));
            text(left + (right - left) * .77f, y, em, ivory, GiftAttack(item));
        }
        centered(H * .84f, em, dim, std::to_string(gift_cursor + 1) + " / " + std::to_string(slot.items.size()) +
                                        "   좌우  DATA     상하  아이템");
        centered(H * .89f, em, ivory, "A  선택      B  뒤로");
        return;
    }

    centered(H * .075f, em * 1.7f, gold, "아이템 전달");
    draw->AddLine({x, H * .16f}, {right - em * 2, H * .16f}, gold, 1.5f);
    const auto receivers = GiftReceivers();
    std::string receiver;
    if (receivers.empty()) receiver = gift_in_room ? "스위치 파티원 없음" : "방에 들어가면 고를 수 있습니다";
    else {
        gift_peer = std::clamp(gift_peer, 0, int(receivers.size()) - 1);
        receiver = receivers.size() > 1 ? "<  " + receivers[size_t(gift_peer)].name + "  >" : receivers[size_t(gift_peer)].name;
    }
    const auto* item = GiftChosen();
    const float size = em * 1.2f, line = H * .085f;
    float y = H * .21f;
    const auto row = [&](const char* label, const std::string& value, ImU32 col) {
        text(x, y, size, gold, label);
        text(value_x, y, size, col, value);
        y += line;
    };
    row("받는 사람", receiver, receivers.empty() ? dim : ivory);
    row("아이템", item ? item->name : "선택 안 함", item ? ivory : dim);
    row("레벨", item ? std::to_string(item->level) : "-", ivory);
    row("공격력", item ? GiftAttack(*item) : "-", ivory);
    if (item) {
        const auto& slot = gift_inventory.slots[size_t(gift_chosen_slot)];
        row("보내는 곳", slot.label + " 창고", dim);
    }
    if (!gift_status.empty()) centered(H * .74f, em, gold, gift_status);
    centered(H * .80f, em * .9f, dim, "보낸 아이템은 상대가 받으면 내 창고에서 빠집니다. 게임을 다시 시작할 때 반영됩니다.");
    centered(H * .88f, em, ivory, "Y  아이템 선택      A  전달하기      좌우  받는 사람      B  닫기");
}
