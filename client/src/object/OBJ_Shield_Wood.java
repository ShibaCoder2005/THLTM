package object;

import entity.Entity;
import main.GamePanel;

/**
 * Khiên gỗ (trang bị hiển thị; đỡ đòn do cờ blocking quyết định).
 * <pre>
 *  Mục lục hàm
 *
 *    OBJ_Shield_Wood  đặt tên và nạp ảnh khiên
 * </pre>
 */
public class OBJ_Shield_Wood extends Entity {

    public OBJ_Shield_Wood(GamePanel gp) {
        super(gp);

        combat.name = "Khiên gỗ";
        sprites.down1 = setup("/objects/shield_wood", gp.tileSize, gp.tileSize);
    }
}
