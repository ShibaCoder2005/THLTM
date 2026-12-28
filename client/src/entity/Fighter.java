package entity;

import java.awt.AlphaComposite;
import java.awt.BasicStroke;
import java.awt.Color;
import java.awt.Font;
import java.awt.FontMetrics;
import java.awt.Graphics2D;
import java.awt.Rectangle;
import java.awt.image.BufferedImage;

import main.GamePanel;
import net.PacketModels.FighterState;
import net.Protocol;
import object.OBJ_Fireball;
import object.OBJ_Plasma;
import object.OBJ_Shield_Wood;
import object.OBJ_Sword_Normal;

/**
 * Đấu sĩ. Hai cách được điều khiển:
 * <pre>
 *    OFFLINE: phím ─▶ controls ─▶ update()          (tự tính di chuyển, máu)
 *    ONLINE : snapshot ─▶ applyNetState() ─▶ interpolateStep()   (chỉ vẽ lại)
 *
 *  Nhát chém (timers.spriteCounter)
 *    1 ─── 5      6 ─────────────── 25      26
 *    [ vung ]     [ có thể trúng     ]      [ xong ]
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    [1] Khởi tạo
 *      + Fighter              tạo đấu sĩ với tên, ảnh, ô xuất phát
 *      + setDefaultValues     đặt lại máu, vị trí, trang bị đầu trận
 *
 *    [2] Online
 *      + applyNetState        nhận trạng thái từ snapshot
 *      + interpolateStep      trượt mượt tới vị trí server báo
 *
 *    [3] Offline
 *      + update               một khung: đỡ, đi, chém, bắn
 *      - block                vào thế đỡ
 *      - move                 di chuyển và xét va chạm
 *      - tryAttack            bắt đầu nhát chém nếu có bấm phím
 *      - tryCastSkills        bắn kỹ năng nếu đã hồi chiêu
 *      - spawnSkill           đưa viên đạn vào sân
 *      - attacking            chạy tiến trình nhát chém đang diễn ra
 *      - resolveSlashHit      xét nhát chém trúng đối thủ hoặc đạn
 *      + damageOpponent       trừ máu đối thủ, xét đỡ đòn
 *      + die                  hết máu, báo GamePanel kết thúc trận
 *
 *    [4] Vẽ
 *      + getFighterImage      nạp ảnh đi bộ 4 hướng
 *      + loadSlashEffects     nạp ảnh vệt chém
 *      + draw                 vẽ nhân vật, vệt chém, tên, emote
 *      - drawEmoteBox         vẽ bong bóng biểu cảm
 *      - slashForDirection    chọn ảnh vệt chém theo hướng
 *      - slashScreenPosition  vị trí vẽ vệt chém
 * </pre>
 */
public class Fighter extends Entity {
    public static final int MOVE_SPEED = 5;
    public static final int MAX_LIFE = 80;
    public static final int SKILL_COOLDOWN = 40;
    private static final int ATTACK_WINDUP = 5;
    private static final int ATTACK_HIT_END = 25;

    public final FighterControls controls = new FighterControls();
    public String displayName;
    public final String spriteBasePath;
    public final int spawnCol;
    public final int spawnRow;
    public final String spawnDirection;

    private boolean attackHit;

    /* Nội suy (LERP) khi chơi online và hiển thị biểu cảm */
    private float targetX;
    private float targetY;
    private float renderX;
    private float renderY;
    private boolean netInitialized;
    public int emoteId = Protocol.EMOTE_NONE;

    public Fighter(GamePanel gp, String displayName, String spriteBasePath, int spawnCol, int spawnRow,
            String spawnDirection) {
        super(gp);
        this.displayName = displayName;
        this.spriteBasePath = spriteBasePath;
        this.spawnCol = spawnCol;
        this.spawnRow = spawnRow;
        this.spawnDirection = spawnDirection;

        physics.solidArea = new Rectangle(24, 24, 16, 16);
        physics.solidAreaDefaultX = physics.solidArea.x;
        physics.solidAreaDefaultY = physics.solidArea.y;

        setDefaultValues();
        getFighterImage();
        loadSlashEffects();
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [1] KHỞI TẠO
     * ══════════════════════════════════════════════════════════════════════════ */

    public void setDefaultValues() {
        position.worldX = gp.tileSize * spawnCol;
        position.worldY = gp.tileSize * spawnRow;
        position.speed = MOVE_SPEED;
        position.direction = spawnDirection;

        combat.name = displayName;
        combat.maxLife = MAX_LIFE;
        combat.life = MAX_LIFE;

        loadout.currentWeapon = new OBJ_Sword_Normal(gp);
        loadout.currentShield = new OBJ_Shield_Wood(gp);
        loadout.skillFireball = new OBJ_Fireball(gp);
        loadout.skillPlasma = new OBJ_Plasma(gp);
        combat.attack = loadout.currentWeapon.inventory.attackValue;
        physics.attackArea = loadout.currentWeapon.physics.attackArea;

        flags.attacking = false;
        flags.blocking = false;
        flags.alive = true;
        flags.dying = false;
        flags.burning = false;
        flags.collisionOn = false;
        timers.skillCooldown = 0;
        timers.spriteNum = 1;
        timers.spriteCounter = 0;
        attackHit = false;
        emoteId = Protocol.EMOTE_NONE;
        netInitialized = false;
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [2] ONLINE: nhận trạng thái từ server
     * ══════════════════════════════════════════════════════════════════════════ */

    /* Lệch hơn 2 ô so với đang vẽ (hoặc lần đầu) thì nhảy thẳng, không trượt */
    public void applyNetState(FighterState st) {
        if (!netInitialized || Math.abs(st.posX() - renderX) > gp.tileSize * 2
                || Math.abs(st.posY() - renderY) > gp.tileSize * 2) {
            renderX = st.posX();
            renderY = st.posY();
            netInitialized = true;
        }
        targetX = st.posX();
        targetY = st.posY();
        combat.life = st.hp();
        position.direction = Protocol.directionToString(st.direction());
        flags.alive = (st.stateFlags() & Protocol.FSTATE_ALIVE) != 0;
        flags.attacking = (st.stateFlags() & Protocol.FSTATE_ATTACKING) != 0;
        flags.blocking = (st.stateFlags() & Protocol.FSTATE_BLOCKING) != 0;
        flags.dying = (st.stateFlags() & Protocol.FSTATE_DYING) != 0;
        flags.burning = (st.stateFlags() & Protocol.FSTATE_BURNING) != 0;
        timers.spriteNum = Math.max(1, st.spriteNum());
        timers.spriteCounter = st.attackCounter();
        timers.skillCooldown = st.skillCooldown();
        emoteId = st.emoteId();
    }

    /*
     * Nội suy (LERP) để chuyển động mượt giữa các snapshot
     *
     *    mỗi khung:  render += 0.25 x (target - render)
     *
     *    render ○──────▶○────▶○──▶○─▶○ ● target
     */
    public void interpolateStep() {
        if (!netInitialized) {
            return;
        }
        renderX += 0.25f * (targetX - renderX);
        renderY += 0.25f * (targetY - renderY);
        position.worldX = Math.round(renderX);
        position.worldY = Math.round(renderY);
    }

    @Override

    /* ══════════════════════════════════════════════════════════════════════════
     *  [3] OFFLINE: tự mô phỏng
     * ══════════════════════════════════════════════════════════════════════════ */

    public void update() {
        if (flags.dying || flags.alive == false) {
            return;
        }

        if (timers.skillCooldown > 0) {
            timers.skillCooldown--;
        }

        if (flags.attacking) {
            attacking();
        } else if (controls.blockPressed) {
            block();
        } else {
            flags.blocking = false;
            move();
            tryAttack();
            tryCastSkills();
        }

        if (combat.life <= 0) {
            die();
        }
    }

    private void block() {
        flags.blocking = true;
        controls.attackPressed = false;
        WalkAnimation.resetToIdle(this);
    }

    private void move() {
        boolean up = controls.upPressed;
        boolean down = controls.downPressed;
        boolean left = controls.leftPressed;
        boolean right = controls.rightPressed;

        if (!up && !down && !left && !right) {
            WalkAnimation.resetToIdle(this);
            return;
        }

        if (up && !down) {
            position.direction = "up";
        } else if (down && !up) {
            position.direction = "down";
        } else if (left && !right) {
            position.direction = "left";
        } else if (right && !left) {
            position.direction = "right";
        }

        if ((up && down) || (left && right)) {
            WalkAnimation.resetToIdle(this);
            return;
        }

        WalkAnimation.tick(this, 12, true);
        flags.collisionOn = false;
        gp.cChecker.checkTile(this);
        gp.cChecker.checkFighter(this, gp.getOpponent(this));

        if (flags.collisionOn) {
            return;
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
    }

    private void tryAttack() {
        if (controls.attackPressed == false) {
            return;
        }
        controls.attackPressed = false;
        gp.playSE(7);
        flags.attacking = true;
        attackHit = false;
        timers.spriteCounter = 0;
    }

    private void tryCastSkills() {
        if (timers.skillCooldown > 0) {
            return;
        }
        if (controls.skillIPressed && loadout.skillPlasma.flags.alive == false) {
            spawnSkill(loadout.skillPlasma);
        } else if (controls.skillFPressed && loadout.skillFireball.flags.alive == false) {
            spawnSkill(loadout.skillFireball);
        }
    }

    private void spawnSkill(Projectile skill) {
        skill.set(position.worldX, position.worldY, position.direction, true, this);
        for (int i = 0; i < gp.projectile[gp.currentMap].length; i++) {
            if (gp.projectile[gp.currentMap][i] == null) {
                gp.projectile[gp.currentMap][i] = skill;
                break;
            }
        }
        timers.skillCooldown = SKILL_COOLDOWN;
        gp.playSE(10);
    }

    private void attacking() {
        timers.spriteCounter++;

        if (timers.spriteCounter <= ATTACK_WINDUP) {
            timers.spriteNum = 1;
            return;
        }
        if (timers.spriteCounter <= ATTACK_HIT_END) {
            timers.spriteNum = 2;
            resolveSlashHit();
            return;
        }

        timers.spriteNum = 1;
        timers.spriteCounter = 0;
        flags.attacking = false;
    }

    /*
     * Offline: tạm dịch solidArea 16x16 ra trước 30 px (checkFighter cộng thêm
     * speed) rồi xét giao. Server dùng hình liền 16x30 / 30x16, nên tầm chém online
     * và offline không giống hệt nhau.
     */
    private void resolveSlashHit() {
        int currentWorldX = position.worldX;
        int currentWorldY = position.worldY;

        switch (position.direction) {
            case "up":
                position.worldY -= physics.attackArea.height;
                break;
            case "down":
                position.worldY += physics.attackArea.height;
                break;
            case "left":
                position.worldX -= physics.attackArea.width;
                break;
            case "right":
                position.worldX += physics.attackArea.width;
                break;
            default:
                break;
        }

        Fighter opponent = gp.getOpponent(this);
        if (attackHit == false && opponent != null && gp.cChecker.checkFighter(this, opponent)) {
            attackHit = true;
            damageOpponent(opponent, combat.attack);
        }

        int projectileIndex = gp.cChecker.checkEntity(this, gp.projectile);
        if (projectileIndex != 999) {
            gp.projectile[gp.currentMap][projectileIndex].flags.alive = false;
        }

        position.worldX = currentWorldX;
        position.worldY = currentWorldY;
    }

    public void damageOpponent(Fighter target, int attack) {
        if (target == null || target.flags.dying) {
            return;
        }
        if (target.flags.blocking) {
            gp.ui.addMessage(target.displayName + " do don!");
            return;
        }

        gp.playSE(5);
        target.combat.life -= attack;
        gp.ui.addMessage(displayName + ": " + attack + " sat thuong!");
        if (target.combat.life <= 0) {
            target.die();
        }
    }

    /* Chỉ gọi ở offline; online server báo GAME_OVER */
    public void die() {
        if (flags.dying) {
            return;
        }
        flags.dying = true;
        flags.alive = false;
        combat.life = 0;
        gp.onFighterDown(this);
    }

    /* ══════════════════════════════════════════════════════════════════════════
     *  [4] VẼ
     * ══════════════════════════════════════════════════════════════════════════ */

    public void getFighterImage() {
        WalkSpriteLoader.loadFourDirections(this, spriteBasePath, gp.tileSize);
    }

    public void loadSlashEffects() {
        int s = gp.tileSize;
        sprites.slashup = setup("/player/BoyUpSlash2", s, s);
        sprites.slashdown = setup("/player/BoyDownSlash2", s, s);
        sprites.slashleft = setup("/player/BoyLeftSlash2", s, s);
        sprites.slashright = setup("/player/BoyRightSlash2", s, s);
    }

    @Override
    public void draw(Graphics2D g2) {
        BufferedImage image = WalkAnimation.frameForDirection(sprites, position.direction,
                flags.attacking ? WalkAnimation.IDLE : timers.spriteNum);

        if (flags.burning) {
            g2.setColor(new Color(255, 90, 20, 140));
            g2.fillOval(getScreenX() + 6, getScreenY() + 10, gp.tileSize - 12, gp.tileSize - 14);
        }

        if (flags.blocking) {
            g2.setComposite(AlphaComposite.getInstance(AlphaComposite.SRC_OVER, 0.55f));
        }

        if (image != null) {
            g2.drawImage(image, getScreenX(), getScreenY(), null);
        }

        if (flags.attacking && timers.spriteCounter > ATTACK_WINDUP) {
            BufferedImage slash = slashForDirection(position.direction);
            if (slash != null) {
                int[] slashPos = slashScreenPosition();
                g2.drawImage(slash, slashPos[0], slashPos[1], null);
            }
        }

        g2.setComposite(AlphaComposite.getInstance(AlphaComposite.SRC_OVER, 1f));

        String emoteLabel = Protocol.emoteText(emoteId);
        if (!emoteLabel.isEmpty()) {
            drawEmoteBox(g2, emoteLabel);
        }
    }

    private void drawEmoteBox(Graphics2D g2, String label) {
        Font oldFont = g2.getFont();
        Font emoteFont = oldFont.deriveFont(Font.BOLD, 20f);
        g2.setFont(emoteFont);
        FontMetrics fm = g2.getFontMetrics();
        int padX = 10;
        int padY = 6;
        int boxW = fm.stringWidth(label) + padX * 2;
        int boxH = fm.getHeight() + padY;
        int boxX = getScreenX() + (gp.tileSize - boxW) / 2;
        int boxY = getScreenY() - boxH - 8;

        g2.setColor(new Color(255, 250, 225, 235));
        g2.fillRoundRect(boxX, boxY, boxW, boxH, 10, 10);
        g2.setColor(new Color(30, 30, 30));
        g2.setStroke(new BasicStroke(2f));
        g2.drawRoundRect(boxX, boxY, boxW, boxH, 10, 10);
        g2.setStroke(new BasicStroke(1f));
        g2.drawString(label, boxX + padX, boxY + fm.getAscent() + padY / 2);
        g2.setFont(oldFont);
    }

    private BufferedImage slashForDirection(String direction) {
        return switch (direction) {
            case "up" -> sprites.slashup;
            case "down" -> sprites.slashdown;
            case "left" -> sprites.slashleft;
            case "right" -> sprites.slashright;
            default -> null;
        };
    }

    private int[] slashScreenPosition() {
        int slashX = getScreenX();
        int slashY = getScreenY();
        switch (position.direction) {
            case "up":
                slashY -= gp.tileSize;
                break;
            case "down":
                slashY += gp.tileSize;
                break;
            case "left":
                slashX -= gp.tileSize;
                break;
            case "right":
                slashX += gp.tileSize;
                break;
            default:
                break;
        }
        return new int[] { slashX, slashY };
    }
}
