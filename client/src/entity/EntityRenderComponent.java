package entity;

import java.awt.Graphics2D;
import java.awt.image.BufferedImage;

/**
 * Thành phần vẽ mặc định: chọn khung theo hướng rồi vẽ.
 * <pre>
 *  Mục lục hàm
 *
 *    draw  chọn khung hình theo hướng rồi vẽ
 * </pre>
 */
class EntityRenderComponent {

    void draw(Entity entity, Graphics2D g2) {
        if (!entity.inCamera()) {
            return;
        }
        BufferedImage image = WalkAnimation.frameForDirection(
                entity.sprites, entity.position.direction, entity.timers.spriteNum);
        if (image != null) {
            g2.drawImage(image, entity.getScreenX(), entity.getScreenY(), null);
        }
    }
}
