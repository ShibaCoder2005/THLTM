package main;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;

import entity.Entity;
import entity.role.RenderableEntity;

/**
 * Gom đấu sĩ và đạn rồi xếp theo toạ độ y: vật đứng thấp hơn vẽ sau,
 * nên che vật đứng phía trên (tạo cảm giác chiều sâu).
 */
public class EntityRenderCollector {

    public List<RenderableEntity> collect(
            Entity player1,
            Entity player2,
            Entity[][] projectile,
            int currentMap) {

        ArrayList<RenderableEntity> renderList = new ArrayList<>();
        if (player1 != null) {
            renderList.add(player1);
        }
        if (player2 != null) {
            renderList.add(player2);
        }
        addMapEntities(renderList, projectile, currentMap);

        Collections.sort(renderList, Comparator.comparingInt(RenderableEntity::getSortY));
        return renderList;
    }

    private void addMapEntities(List<RenderableEntity> renderList, Entity[][] entities, int currentMap) {
        for (int i = 0; i < entities[currentMap].length; i++) {
            Entity entity = entities[currentMap][i];
            if (entity instanceof RenderableEntity renderableEntity) {
                renderList.add(renderableEntity);
            }
        }
    }
}
