package entity;

/**
 * Đổi toạ độ bản đồ ─▶ toạ độ màn hình.
 * <pre>   screen = world - camera   (bản đồ vừa 1 màn hình nên camera = 0)</pre>
 * <pre>
 *  Mục lục hàm
 *
 *    getScreenX, getScreenY  đổi toạ độ bản đồ sang màn hình
 *    inCamera                vật có nằm trong vùng nhìn không
 * </pre>
 */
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
