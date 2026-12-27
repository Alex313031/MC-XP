#include "falcon/game/horse_screen.hpp"

#include "falcon/game/game_session.hpp"

#include "falcon/world/mount.hpp"

#include <memory>
#include <utility>

namespace falcon {
namespace {

constexpr std::uint32_t kLabelColor = 0xFF404040u;

// A slot of the animal's own equipment: one saddle, or one piece of horse armour.
class MountSlot final : public Slot {
public:
    MountSlot(Container& gear, int which, int px, int py) : Slot(gear, which, px, py) {}
    [[nodiscard]] bool mayPlace(const ItemStack& stack) const override {
        if (stack.isEmpty()) return false;
        return slot == 0 ? stack.type().name == "saddle" : !horseArmorMaterial(stack.type().name).empty();
    }
    [[nodiscard]] int maxStackSize() const override { return 1; }
    [[nodiscard]] std::string noItemIcon() const override { return slot == 0 ? "container/slot/saddle" : "container/slot/horse_armor"; }
};

}  // namespace

HorseMenu::HorseMenu(MenuPlayer player, bool saddle, bool armor, int columns)
    : ContainerMenu(std::move(player)), chest_(columns * 3), saddle_(saddle), armor_(armor), columns_(columns) {
    if (saddle_) addSlot(std::make_unique<MountSlot>(gear_, 0, 8, 18));
    if (armor_) addSlot(std::make_unique<MountSlot>(gear_, 1, 8, 36));
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < columns_; ++column) addSlot(std::make_unique<Slot>(chest_, column + row * columns_, 80 + column * 18, 18 + row * 18));
    }
    if (player_.inventory != nullptr) addStandardInventorySlots(*player_.inventory, 8, 84);
}

// AbstractMountInventoryMenu.quickMoveStack: out of the animal into the inventory; from the inventory into its own slot, else its chest.
ItemStack HorseMenu::quickMoveStack(int index) {
    ItemStack original;
    if (index < 0 || index >= slotCount()) return original;
    Slot& from = slot(index);
    if (!from.hasItem()) return original;
    ItemStack& stack = from.getItem();
    original = stack;
    const int gearSlots = (saddle_ ? 1 : 0) + (armor_ ? 1 : 0);
    const int own = gearSlots + columns_ * 3;
    if (index < own) {
        if (!moveItemStackTo(stack, own, slotCount(), true)) return ItemStack();
    } else {
        bool moved = false;
        for (int i = 0; i < gearSlots && !moved; ++i) {
            if (slot(i).mayPlace(stack) && !slot(i).hasItem()) moved = moveItemStackTo(stack, i, i + 1, false);
        }
        if (!moved && (columns_ == 0 || !moveItemStackTo(stack, gearSlots, own, false))) return ItemStack();
    }
    if (stack.isEmpty()) from.set(ItemStack());
    else from.setChanged();
    return original;
}

HorseScreen::HorseScreen(ScreenNavigator& navigator, ScreenServices& services, HorseMenu& menu, std::string title)
    : ContainerScreen(navigator, services, 176, 166), menu_(menu), title_(std::move(title)) {}

std::vector<SlotView> HorseScreen::slotViews() {
    std::vector<SlotView> views;
    for (int i = 0; i < menu_.slotCount(); ++i) views.push_back({&menu_.slot(i), menu_.slot(i).x, menu_.slot(i).y});
    return views;
}

void HorseScreen::drawBackground(GuiGraphics& g, int, int) {
    g.blit(g.textures().get("gui/container/horse.png"), leftPos_, topPos_, 0.0f, 0.0f, imageWidth_, imageHeight_, 256, 256);
    if (menu_.columns() > 0) g.blitSpriteRegion("container/horse/chest_slots", 0, 0, menu_.columns() * 18, 54, leftPos_ + 79, topPos_ + 17, menu_.columns() * 18, 54);
    if (menu_.hasSaddleSlot()) g.blitSprite("container/slot", leftPos_ + 7, topPos_ + 17, 18, 18);
    if (menu_.hasArmorSlot()) g.blitSprite("container/slot", leftPos_ + 7, topPos_ + 35, 18, 18);
}

void HorseScreen::drawLabels(GuiGraphics& g, int, int) {
    g.text(title_, static_cast<float>(leftPos_ + 8), static_cast<float>(topPos_ + 6), kLabelColor, /*shadow=*/false);
    g.text(text("container.inventory"), static_cast<float>(leftPos_ + 8), static_cast<float>(topPos_ + 72), kLabelColor, /*shadow=*/false);
}

}  // namespace falcon
