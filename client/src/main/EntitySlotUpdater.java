package main;

import entity.Entity;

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
