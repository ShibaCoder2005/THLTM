package entity;

class EntityTransformComponent {

    int getScreenX(Entity entity) {
        return entity.position.worldX - entity.gp.cameraX;
    }

    int getScreenY(Entity entity) {
        return entity.position.worldY - entity.gp.cameraY;
    }

    boolean inCamera(Entity entity) {
        return entity.position.worldX + entity.gp.tileSize > entity.gp.cameraX
                && entity.position.worldX - entity.gp.tileSize < entity.gp.cameraX + entity.gp.screenWidth
                && entity.position.worldY + entity.gp.tileSize > entity.gp.cameraY
                && entity.position.worldY - entity.gp.tileSize < entity.gp.cameraY + entity.gp.screenHeight;
    }
}
