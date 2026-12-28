package object;

import entity.Entity;
import main.GamePanel;

/**
 * Kiếm gỗ.
 * <pre>   damage 4 | attackArea 30x30</pre>
 * <pre>
 *  Mục lục hàm
 *
 *    OBJ_Sword_Normal  đặt thông số và nạp ảnh kiếm
 * </pre>
 */
public class OBJ_Sword_Normal extends Entity {

    public OBJ_Sword_Normal(GamePanel gp) {
        super(gp);

        combat.name = "Kiếm Gỗ";
        sprites.down1 = setup("/objects/kiemgo", gp.tileSize, gp.tileSize);
        inventory.attackValue = 4;
        physics.attackArea.width = 30;
        physics.attackArea.height = 30;
        inventory.range = 30;
    }
}
