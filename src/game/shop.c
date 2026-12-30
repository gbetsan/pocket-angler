// Pocket Angler - shop pricing and purchases (rod / line / bait upgrades).

#include "game_internal.h"

uint32_t game_shop_price(const GameState* state, ShopItem item) {
    switch(item) {
    case ShopItemRod:
        return state->save.rod_level == 1 ? ROD_COST_2 : ROD_COST_3;
    case ShopItemLine:
        return state->save.line_level == 1 ? LINE_COST_2 : LINE_COST_3;
    case ShopItemBait:
    default:
        return BAIT_PRICE;
    }
}

void shop_buy(GameState* state) {
    SaveData* save = &state->save;
    ShopItem item = (ShopItem)state->shop_cursor;

    switch(item) {
    case ShopItemRod:
        if(save->rod_level >= MAX_ROD_LEVEL) return;
        if(save->coins >= game_shop_price(state, item)) {
            save->coins -= game_shop_price(state, item);
            save->rod_level++;
            state->save_dirty = true;
            queue_sfx(state, GameSfxBuy);
        } else {
            queue_sfx(state, GameSfxDenied);
        }
        break;
    case ShopItemLine:
        if(save->line_level >= MAX_LINE_LEVEL) return;
        if(save->coins >= game_shop_price(state, item)) {
            save->coins -= game_shop_price(state, item);
            save->line_level++;
            state->save_dirty = true;
            queue_sfx(state, GameSfxBuy);
        } else {
            queue_sfx(state, GameSfxDenied);
        }
        break;
    case ShopItemBait:
    default:
        if(save->bait_charges >= BAIT_MAX) return;
        if(save->coins >= BAIT_PRICE) {
            save->coins -= BAIT_PRICE;
            save->bait_charges = BAIT_MAX;
            state->save_dirty = true;
            queue_sfx(state, GameSfxBuy);
        } else {
            queue_sfx(state, GameSfxDenied);
        }
        break;
    }
}
