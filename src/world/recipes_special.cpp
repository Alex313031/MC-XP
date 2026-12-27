#include "falcon/world/recipes.hpp"

#include "falcon/world/components.hpp"
#include "falcon/world/dye.hpp"

#include <algorithm>
#include <string>
#include <vector>

// The results of the recipes that read what their ingredients carry (the game's crafting_dye and the CustomRecipe subclasses).

namespace falcon {
namespace {

// The cells of the grid that hold something, in order.
std::vector<int> filledCells(const CraftingInput& input) {
    std::vector<int> cells;
    for (std::size_t i = 0; i < input.items.size(); ++i) {
        if (!input.items[i].isEmpty()) cells.push_back(static_cast<int>(i));
    }
    return cells;
}

const ItemStack& cellOf(const CraftingInput& input, int cell) { return input.items[static_cast<std::size_t>(cell)]; }

// DyeRecipe: one target and at least one dye; the target keeps all it carries and takes the mixed colour (DyedItemColor.applyDyes).
bool dye(const SpecialRecipe& r, const CraftingInput& input, ItemStack& out) {
    const ItemStack* target = nullptr;
    std::vector<std::uint32_t> colors;
    for (const int cell : filledCells(input)) {
        const ItemStack& s = cellOf(input, cell);
        if (r.slots[1].test(s.item)) {
            const int color = dye::indexOfItem(s.type().name);
            if (color < 0) return false;
            colors.push_back(dye::kTextureColor[color]);
        } else if (r.slots[0].test(s.item) && target == nullptr) {
            target = &s;
        } else {
            return false;
        }
    }
    if (target == nullptr || colors.empty()) return false;
    out = r.result;
    out.damage = target->damage;
    out.customName = target->customName;
    out.enchantments = target->enchantments;
    out.workPenalty = target->workPenalty;
    const int already = dye::dyedColor(target->components);
    if (already >= 0) colors.push_back(static_cast<std::uint32_t>(already));
    const std::uint32_t mixed = dye::mix(colors);
    out.components = withComponent(target->components, "dyed_color", std::to_string(mixed));
    out.tintColor = static_cast<int>(mixed);
    return true;
}

}  // namespace

bool SpecialRecipe::assemble(const CraftingInput& input, ItemStack& out, int& kept) const {
    kept = -1;
    switch (kind) {
        case SpecialKind::Dye: return slots.size() == 2 && dye(*this, input, out);
    }
    return false;
}

}  // namespace falcon
