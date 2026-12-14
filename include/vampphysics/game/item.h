#pragma once

#include "vampphysics/core.h"
#include "vampphysics/material.h"
#include "vampphysics/game/abilities.h"
#include <vector>
#include <string>
#include <cstdint>

namespace vampphysics::game {

enum class ItemType : u8 {
    NONE = 0,
    CONSUMABLE,   // health potion, etc.
    EQUIPMENT,    // ability-bearing item
    MATERIAL,     // raw material (sand, water bucket)
    TOOL,         // pickaxe, etc.
    COSMETIC,     // appearance change
};

struct ItemDef {
    ItemType type = ItemType::NONE;
    std::string id;           // unique identifier
    std::string name;
    std::string description;
    Color color{255, 255, 255, 255};
    i32 max_stack = 1;
    f32 use_cooldown = 0.0f;
    // Effects
    f32 heal_amount = 0.0f;
    AbilityId ability = AbilityId::NONE;
    MaterialId spawn_material = MATERIAL_NONE;
};

struct ItemStack {
    std::string id;
    i32 count = 0;
};

class Inventory {
public:
    Inventory(i32 slot_count = 10, i32 hotbar_size = 5);

    // Try to add items; returns leftover count that couldn't fit
    i32 add(const std::string& item_id, i32 count, const std::unordered_map<std::string, ItemDef>& defs);

    // Remove items from a slot
    bool remove(i32 slot, i32 count);

    // Get item at slot
    const ItemStack& get(i32 slot) const { return m_slots[slot]; }
    i32 slot_count() const { return (i32)m_slots.size(); }

    // Hotbar
    void set_hotbar_selected(i32 index);
    i32 hotbar_selected() const { return m_hotbar_selected; }
    const ItemStack& hotbar_item() const { return m_slots[m_hotbar_selected]; }

    // Find slot with item
    i32 find_slot(const std::string& item_id) const;

    i32 total_count(const std::string& item_id) const;

private:
    std::vector<ItemStack> m_slots;
    i32 m_hotbar_selected = 0;
};

class ItemSystem {
public:
    ItemSystem();

    void register_def(const ItemDef& def);
    const ItemDef& get(const std::string& id) const;
    bool has(const std::string& id) const;

    // Use an item (apply effects)
    bool use(const std::string& item_id, Inventory& inv, AbilitySystem* abilities, const Vec2f& origin, const Vec2f& direction);

    // Get all item definitions (for inventory stack matching)
    const std::unordered_map<std::string, ItemDef>& get_defs() const { return m_defs; }

private:
    std::unordered_map<std::string, ItemDef> m_defs;
};

} // namespace vampphysics::game
