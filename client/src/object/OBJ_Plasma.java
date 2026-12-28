package object;

import entity.Projectile;
import main.GamePanel;

/**
 * Skill I.
 * <pre>   damage 12 | speed 7 px/khung | sống 75 khung | 1 cặp ảnh dùng cho mọi hướng</pre>
 * <pre>
 *  Mục lục hàm
 *
 *    OBJ_Plasma  đặt thông số và nạp ảnh Plasma
 * </pre>
 */
public class OBJ_Plasma extends Projectile {

    public OBJ_Plasma(GamePanel gp) {
        super(gp);

        combat.name = "Plasma";
        position.speed = 7;
        combat.maxLife = 75;
        combat.life = combat.maxLife;
        combat.attack = 12;
        inventory.range = 1;
        flags.alive = false;

        sprites.up1 = sprites.down1 = sprites.left1 = sprites.right1
                = setup("/projectile/plasma", gp.tileSize, gp.tileSize);
        sprites.up2 = sprites.down2 = sprites.left2 = sprites.right2
                = setup("/projectile/plasmaThumb", gp.tileSize, gp.tileSize);
    }
}
