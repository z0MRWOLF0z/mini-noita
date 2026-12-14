#include "vampphysics/game/item.h"
#include "vampphysics/core.h"
#include <algorithm>

namespace vampphysics::game {

Inventory::Inventory(i32 slot_count, i32 hotbar_size)
    : m_slots(slot_count), m_hotbar_selected(0)
{
    (void)hotbar_size;
}

i32 Inventory::add(const std::string& item_id, i32 count, const std::unordered_map<std::string, ItemDef>& defs) {
    auto it = defs.find(item_id);
    if (it == defs.end()) return count;
    i32 max_stack = it->second.max_stack;

    // First, fill existing stacks
    for (auto& slot : m_slots) {
        if (count <= 0) break;
        if (slot.id == item_id && slot.count < max_stack) {
            i32 space = max_stack - slot.count;
            i32 add = std::min(space, count);
            slot.count += add;
            count -= add;
        }
    }

    // Then, fill empty slots
    for (auto& slot : m_slots) {
        if (count <= 0) break;
        if (slot.count == 0) {
            slot.id = item_id;
            slot.count = std::min(max_stack, count);
            count -= slot.count;
        }
    }

    return count; // leftover
}

bool Inventory::remove(i32 slot, i32 count) {
    if (slot < 0 || slot >= (i32)m_slots.size()) return false;
    if (m_slots[slot].count < count) return false;
    m_slots[slot].count -= count;
    if (m_slots[slot].count == 0) {
        m_slots[slot].id.clear();
    }
    return true;
}

void Inventory::set_hotbar_selected(i32 index) {
    if (index >= 0 && index < (i32)m_slots.size()) {
        m_hotbar_selected = index;
    }
}

i32 Inventory::find_slot(const std::string& item_id) const {
    for (i32 i = 0; i < (i32)m_slots.size(); ++i) {
        if (m_slots[i].id == item_id && m_slots[i].count > 0) return i;
    }
    return -1;
}

i32 Inventory::total_count(const std::string& item_id) const {
    i32 total = 0;
    for (const auto& slot : m_slots) {
        if (slot.id == item_id) total += slot.count;
    }
    return total;
}

ItemSystem::ItemSystem() {
    // Register default items
    ItemDef health_potion{};
    health_potion.type = ItemType::CONSUMABLE;
    health_potion.id = "health_potion";
    health_potion.name = "Health Potion";
    health_potion.description = "Restores 25 HP";
    health_potion.color = Color{255, 50, 50, 255};
    health_potion.max_stack = 5;
    health_potion.heal_amount = 25.0f;
    register_def(health_potion);

    ItemDef water_bucket{};
    water_bucket.type = ItemType::MATERIAL;
    water_bucket.id = "water_bucket";
    water_bucket.name = "Water Bucket";
    water_bucket.description = "Place water";
    water_bucket.color = Color{60, 140, 220, 200};
    water_bucket.max_stack = 1;
    water_bucket.spawn_material = MaterialId(2); // WATER
    register_def(water_bucket);

    ItemDef sand_bag{};
    sand_bag.type = ItemType::MATERIAL;
    sand_bag.id = "sand_bag";
    sand_bag.name = "Sand Bag";
    sand_bag.description = "Place sand";
    sand_bag.color = Color{210, 180, 140, 255};
    sand_bag.max_stack = 1;
    sand_bag.spawn_material = MaterialId(1); // SAND
    register_def(sand_bag);

    ItemDef fire_wand{};
    fire_wand.type = ItemType::EQUIPMENT;
    fire_wand.id = "fire_wand";
    fire_wand.name = "Fire Wand";
    fire_wand.description = "Casts firebolt";
    fire_wand.color = Color{255, 100, 0, 255};
    fire_wand.max_stack = 1;
    fire_wand.ability = AbilityId::FIREBOLT;
    fire_wand.use_cooldown = 0.4f;
    register_def(fire_wand);

    ItemDef ice_wand{};
    ice_wand.type = ItemType::EQUIPMENT;
    ice_wand.id = "ice_wand";
    ice_wand.name = "Ice Wand";
    ice_wand.description = "Casts ice shard";
    ice_wand.color = Color{180, 240, 255, 255};
    ice_wand.max_stack = 1;
    ice_wand.ability = AbilityId::ICE_SHARD;
    ice_wand.use_cooldown = 0.6f;
    register_def(ice_wand);
}

void ItemSystem::register_def(const ItemDef& def) {
    m_defs[def.id] = def;
}

const ItemDef& ItemSystem::get(const std::string& id) const {
    static const ItemDef EMPTY{};
    auto it = m_defs.find(id);
    if (it != m_defs.end()) return it->second;
    return EMPTY;
}

bool ItemSystem::has(const std::string& id) const {
    return m_defs.find(id) != m_defs.end();
}

bool ItemSystem::use(const std::string& item_id, Inventory& inv, AbilitySystem* abilities, const Vec2f& origin, const Vec2f& direction) {
    const auto& def = get(item_id);
    if (def.id.empty()) return false;

    // Consumable
    if (def.type == ItemType::CONSUMABLE && def.heal_amount > 0) {
        // Healing is applied to the player externally
        // Just consume the item
        i32 slot = inv.find_slot(item_id);
        if (slot >= 0) inv.remove(slot, 1);
        return true;
    }

    // Equipment - cast ability
    if (def.type == ItemType::EQUIPMENT && def.ability != AbilityId::NONE && abilities) {
        if (abilities->fire(def.ability, origin, direction, ENTITY_NONE)) {
            i32 slot = inv.find_slot(item_id);
            if (slot >= 0) inv.remove(slot, 1);
            return true;
        }
        return false;
    }

    // Material - place in world (handled externally)
    if (def.type == ItemType::MATERIAL) {
        i32 slot = inv.find_slot(item_id);
        if (slot >= 0) inv.remove(slot, 1);
        return true;
    }

    return false;
}

} // namespace vampphysics::game
