package main;

import entity.Entity;

/**
 * Offline: cập nhật mảng đạn.
 * <pre>   slot còn sống ─▶ update() ;  đã chết ─▶ slot = null</pre>
 * <pre>
 *  Mục lục hàm
 *
 *    updateSlots  cập nhật đạn còn sống, xoá đạn đã chết
 * </pre>
 */
public class EntitySlotUpdater {

    public void updateSlots(Entity[][] slots, int currentMap) {
        for (int i = 0; i < slots[currentMap].length; i++) {
            Entity entity = slots[currentMap][i];
            if (entity == null) {
                continue;
            }
            if (entity.flags.alive) {
                entity.update();
            }
            if (!entity.flags.alive) {
                slots[currentMap][i] = null;
            }
        }
    }
}
