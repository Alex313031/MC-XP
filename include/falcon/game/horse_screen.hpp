#pragma once

// The window of a horse, a donkey, a mule or a llama (HorseInventoryMenu and AbstractMountInventoryScreen): its saddle and armour, what its chests
// hold, and the player's own slots under them.

#include "falcon/game/container_screen.hpp"
#include "falcon/world/inventory.hpp"
#include "falcon/world/menu.hpp"

#include <string>

namespace falcon {

class HorseMenu final : public ContainerMenu {
public:
    // `saddle` and `armor`: whether the animal has those slots; `columns`: the width of its chest, 0 with none (three rows of it).
    HorseMenu(MenuPlayer player, bool saddle, bool armor, int columns);

    ItemStack quickMoveStack(int index) override;

    [[nodiscard]] SimpleContainer& gear() { return gear_; }    // 0 the saddle, 1 the body armour
    [[nodiscard]] SimpleContainer& chest() { return chest_; }  // row by row
    [[nodiscard]] bool hasSaddleSlot() const { return saddle_; }
    [[nodiscard]] bool hasArmorSlot() const { return armor_; }
    [[nodiscard]] int columns() const { return columns_; }

private:
    SimpleContainer gear_{2};
    SimpleContainer chest_;
    bool saddle_;
    bool armor_;
    int columns_;
};

class HorseScreen final : public ContainerScreen {
public:
    HorseScreen(ScreenNavigator& navigator, ScreenServices& services, HorseMenu& menu, std::string title);

protected:
    ContainerMenu& menu() override { return menu_; }
    std::vector<SlotView> slotViews() override;
    void drawBackground(GuiGraphics& graphics, int mouseX, int mouseY) override;
    void drawLabels(GuiGraphics& graphics, int mouseX, int mouseY) override;

private:
    HorseMenu& menu_;
    std::string title_;
};

}  // namespace falcon
