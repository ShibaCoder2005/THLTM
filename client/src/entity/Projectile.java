package entity;

import main.GamePanel;

/**
 * Đạn bay thẳng (Fireball, Plasma).
 * <pre>
 *    set() ─▶ bay mỗi khung speed px ─▶ trúng đối thủ hoặc hết life ─▶ alive = false
 *  Online: vị trí lấy từ snapshot, update() không được gọi.
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    Projectile  tạo viên đạn
 *    set         phóng đạn: vị trí, hướng, người bắn
 *    update      bay một bước, xét trúng và hết thời gian sống (offline)
 * </pre>
 */
public class Projectile extends Entity {
    Entity user;

    public Projectile(GamePanel gp) {
        super(gp);
    }

    /* Phóng đạn: đặt vị trí, hướng, chủ; chỉnh vùng va chạm theo hướng */
    public void set(int worldX, int worldY, String direction, boolean alive, Entity user) {
        this.position.worldX = worldX;
        this.position.worldY = worldY;
        this.position.direction = direction;
        this.flags.alive = alive;
        this.user = user;
        this.combat.life = this.combat.maxLife;

        switch (direction) {
            case "up":
                physics.solidArea.width = gp.tileSize;
                physics.solidArea.height = inventory.range;
                break;
            case "down":
                physics.solidArea.width = gp.tileSize;
                physics.solidArea.height = gp.tileSize + inventory.range;
                break;
            case "left":
                physics.solidArea.width = inventory.range;
                physics.solidArea.height = gp.tileSize;
                break;
            case "right":
                physics.solidArea.width = gp.tileSize + inventory.range;
                physics.solidArea.height = gp.tileSize;
                break;
        }
    }

    @Override
    public void update() {
        if (user instanceof Fighter caster) {
            Fighter opponent = gp.getOpponent(caster);
            if (opponent != null && opponent.flags.dying == false) {
                if (gp.cChecker.checkFighter(this, opponent)) {
                    caster.damageOpponent(opponent, combat.attack);
                    flags.alive = false;
                    return;
                }
            }
        }

        switch (position.direction) {
            case "up":
                position.worldY -= position.speed;
                break;
            case "down":
                position.worldY += position.speed;
                break;
            case "left":
                position.worldX -= position.speed;
                break;
            case "right":
                position.worldX += position.speed;
                break;
            default:
                break;
        }

        combat.life--;
        if (combat.life <= 0) {
            flags.alive = false;
        }

        timers.spriteCounter++;
        if (timers.spriteCounter > 6) {
            timers.spriteNum = timers.spriteNum == 1 ? 2 : 1;
            timers.spriteCounter = 0;
        }
    }
}
