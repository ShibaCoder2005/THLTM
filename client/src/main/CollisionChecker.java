package main;

import entity.Entity;
import entity.Fighter;

/**
 * Va chạm cho chế độ OFFLINE (online thì server tính).
 * <pre>
 *    checkTile   : xét 2 ô mà cạnh trước sẽ chạm sau khi bước thêm speed px
 *
 *         ┌──────┐ ┊
 *         │solid │▶┊ speed        ┊ = vị trí cạnh trước sau bước
 *         └──────┘ ┊
 *
 *    checkFighter: dịch solidArea về phía trước rồi xét giao với đối thủ
 *    checkEntity : như trên, với mọi viên đạn (không lọc chủ của đạn)
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    + CollisionChecker      gắn với GamePanel
 *    + checkTile             bước tới có đụng tường hoặc mép bản đồ không
 *    - outOfMap              ô có nằm ngoài bản đồ không
 *    - projectSolidArea      đổi vùng va chạm sang toạ độ bản đồ
 *    - resetSolidArea        trả vùng va chạm về giá trị gốc
 *    - applyDirectionOffset  dịch vùng va chạm tới trước một bước
 *    + checkFighter          có chạm đấu sĩ kia không
 *    + checkEntity           chạm viên đạn nào, trả chỉ số (999 = không có)
 * </pre>
 */
public class CollisionChecker {
    GamePanel gp;

    public CollisionChecker(GamePanel gp) {
        this.gp = gp;
    }

    public void checkTile(Entity entity) {
        int entityLeftWorldX = entity.position.worldX + entity.physics.solidArea.x;
        int entityRightWorldX = entity.position.worldX + entity.physics.solidArea.x + entity.physics.solidArea.width;
        int entityTopWorldY = entity.position.worldY + entity.physics.solidArea.y;
        int entityBottomWorldY = entity.position.worldY + entity.physics.solidArea.y + entity.physics.solidArea.height;
        int entityLeftCol = entityLeftWorldX / gp.tileSize;
        int entityRightCol = entityRightWorldX / gp.tileSize;
        int entityTopRow = entityTopWorldY / gp.tileSize;
        int entityBottomRow = entityBottomWorldY / gp.tileSize;

        int tileNum1, tileNum2;

        switch (entity.position.direction) {
            case "up":
                entityTopRow = (entityTopWorldY - entity.position.speed) / gp.tileSize;
                if (outOfMap(entityLeftCol, entityTopRow) || outOfMap(entityRightCol, entityTopRow)) {
                    entity.flags.collisionOn = true;
                    break;
                }
                tileNum1 = gp.tileM.mapTileNum[gp.currentMap][entityLeftCol][entityTopRow];
                tileNum2 = gp.tileM.mapTileNum[gp.currentMap][entityRightCol][entityTopRow];

                if (gp.tileM.tile[tileNum1].collision == true
                        || gp.tileM.tile[tileNum2].collision == true) {
                    entity.flags.collisionOn = true;
                }
                break;
            case "down":
                entityBottomRow = (entityBottomWorldY + entity.position.speed) / gp.tileSize;
                if (outOfMap(entityLeftCol, entityBottomRow) || outOfMap(entityRightCol, entityBottomRow)) {
                    entity.flags.collisionOn = true;
                    break;
                }
                tileNum1 = gp.tileM.mapTileNum[gp.currentMap][entityLeftCol][entityBottomRow];
                tileNum2 = gp.tileM.mapTileNum[gp.currentMap][entityRightCol][entityBottomRow];

                if (gp.tileM.tile[tileNum1].collision == true
                        || gp.tileM.tile[tileNum2].collision == true) {
                    entity.flags.collisionOn = true;
                }
                break;
            case "left":
                entityLeftCol = (entityLeftWorldX - entity.position.speed) / gp.tileSize;
                if (outOfMap(entityLeftCol, entityTopRow) || outOfMap(entityLeftCol, entityBottomRow)) {
                    entity.flags.collisionOn = true;
                    break;
                }
                tileNum1 = gp.tileM.mapTileNum[gp.currentMap][entityLeftCol][entityTopRow];
                tileNum2 = gp.tileM.mapTileNum[gp.currentMap][entityLeftCol][entityBottomRow];

                if (gp.tileM.tile[tileNum1].collision == true
                        || gp.tileM.tile[tileNum2].collision == true) {
                    entity.flags.collisionOn = true;
                }
                break;
            case "right":
                entityRightCol = (entityRightWorldX + entity.position.speed) / gp.tileSize;
                if (outOfMap(entityRightCol, entityTopRow) || outOfMap(entityRightCol, entityBottomRow)) {
                    entity.flags.collisionOn = true;
                    break;
                }
                tileNum1 = gp.tileM.mapTileNum[gp.currentMap][entityRightCol][entityTopRow];
                tileNum2 = gp.tileM.mapTileNum[gp.currentMap][entityRightCol][entityBottomRow];

                if (gp.tileM.tile[tileNum1].collision == true
                        || gp.tileM.tile[tileNum2].collision == true) {
                    entity.flags.collisionOn = true;
                }
                break;
        }
    }

    private boolean outOfMap(int col, int row) {
        return col < 0 || row < 0 || col >= gp.maxWorldCol || row >= gp.maxWorldRow;
    }

    /* Đổi solidArea sang toạ độ bản đồ để so giao; xong phải resetSolidArea */
    private void projectSolidArea(Entity entity) {
        entity.physics.solidArea.x = entity.position.worldX + entity.physics.solidArea.x;
        entity.physics.solidArea.y = entity.position.worldY + entity.physics.solidArea.y;
    }

    private void resetSolidArea(Entity entity) {
        entity.physics.solidArea.x = entity.physics.solidAreaDefaultX;
        entity.physics.solidArea.y = entity.physics.solidAreaDefaultY;
    }

    private void applyDirectionOffset(Entity entity, int speed, int rangeBonus) {
        switch (entity.position.direction) {
            case "up":
                entity.physics.solidArea.y -= (speed + rangeBonus);
                break;
            case "down":
                entity.physics.solidArea.y += speed;
                break;
            case "left":
                entity.physics.solidArea.x -= (speed + rangeBonus);
                break;
            case "right":
                entity.physics.solidArea.x += speed;
                break;
        }
    }

    public boolean checkFighter(Entity entity, Fighter target) {
        boolean contact = false;
        if (target == null || target == entity) {
            return false;
        }

        projectSolidArea(entity);
        projectSolidArea(target);
        applyDirectionOffset(entity, entity.position.speed, entity.inventory.range);
        if (entity.physics.solidArea.intersects(target.physics.solidArea)) {
            entity.flags.collisionOn = true;
            contact = true;
        }
        resetSolidArea(entity);
        resetSolidArea(target);
        return contact;
    }

    public int checkEntity(Entity entity, Entity[][] target) {
        int index = 999;

        for (int i = 0; i < target[gp.currentMap].length; i++) {
            if (target[gp.currentMap][i] != null) {
                projectSolidArea(entity);
                projectSolidArea(target[gp.currentMap][i]);
                applyDirectionOffset(entity, entity.position.speed, entity.inventory.range);
                if (entity.physics.solidArea.intersects(target[gp.currentMap][i].physics.solidArea)) {
                    if (target[gp.currentMap][i] != entity) {
                        entity.flags.collisionOn = true;
                        index = i;
                    }
                }
                resetSolidArea(entity);
                resetSolidArea(target[gp.currentMap][i]);
            }
        }
        return index;
    }
}
