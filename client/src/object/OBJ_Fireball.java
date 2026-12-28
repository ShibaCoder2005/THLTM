package object;

import entity.Projectile;
import main.GamePanel;

/**
 * Skill F.
 * <pre>   damage 6 | speed 5 px/khung | sống 50 khung | ảnh riêng cho 4 hướng</pre>
 * <pre>
 *  Mục lục hàm
 *
 *    OBJ_Fireball  đặt thông số và nạp ảnh Fireball
 * </pre>
 */
public class OBJ_Fireball extends Projectile {

    public OBJ_Fireball(GamePanel gp) {
        super(gp);

        combat.name = "Fireball";
        position.speed = 5;
        combat.maxLife = 50;
        combat.life = combat.maxLife;
        combat.attack = 6;
        inventory.range = 1;
        flags.alive = false;

        sprites.up1 = setup("/projectile/fireball_up_1", gp.tileSize, gp.tileSize);
        sprites.up2 = setup("/projectile/fireball_up_2", gp.tileSize, gp.tileSize);
        sprites.down1 = setup("/projectile/fireball_down_1", gp.tileSize, gp.tileSize);
        sprites.down2 = setup("/projectile/fireball_down_2", gp.tileSize, gp.tileSize);
        sprites.left1 = setup("/projectile/fireball_left_1", gp.tileSize, gp.tileSize);
        sprites.left2 = setup("/projectile/fireball_left_2", gp.tileSize, gp.tileSize);
        sprites.right1 = setup("/projectile/fireball_right_1", gp.tileSize, gp.tileSize);
        sprites.right2 = setup("/projectile/fireball_right_2", gp.tileSize, gp.tileSize);
    }
}
