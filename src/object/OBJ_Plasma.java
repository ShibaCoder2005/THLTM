package object;

import entity.Projectile;
import main.GamePanel;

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
