package entity;

import java.awt.image.BufferedImage;

import entity.data.EntitySprites;

/**
 * Hoạt ảnh đi bộ 4 hướng, mỗi hướng 3 khung.
 * <pre>
 *    1 đứng ──▶ 2 chân trái ──▶ 3 chân phải ──▶ 2 ──▶ 3 ──▶ ...
 *      ▲                                                     │
 *      └──────────────── ngừng di chuyển ────────────────────┘
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    - WalkAnimation      chặn tạo đối tượng (lớp chỉ có hàm static)
 *    + resetToIdle        về khung đứng yên
 *    + tick               đếm khung, đổi sang bước chân kế tiếp
 *    + resolveFrame       chọn ảnh theo số khung, thiếu thì dùng ảnh khác
 *    + frameForDirection  lấy ảnh theo hướng và số khung
 * </pre>
 */
public final class WalkAnimation {

    public static final int IDLE = 1;
    public static final int LEFT_STEP = 2;
    public static final int RIGHT_STEP = 3;

    private WalkAnimation() {
    }

    public static void resetToIdle(Entity entity) {
        entity.timers.spriteNum = IDLE;
        entity.timers.spriteCounter = 0;
    }

    public static void tick(Entity entity, int frameInterval, boolean moving) {
        if (!moving) {
            resetToIdle(entity);
            return;
        }

        entity.timers.spriteCounter++;
        if (entity.timers.spriteCounter <= frameInterval) {
            return;
        }

        entity.timers.spriteCounter = 0;
        entity.timers.spriteNum = switch (entity.timers.spriteNum) {
            case IDLE -> LEFT_STEP;
            case LEFT_STEP -> RIGHT_STEP;
            case RIGHT_STEP -> LEFT_STEP;
            default -> LEFT_STEP;
        };
    }

    public static BufferedImage resolveFrame(BufferedImage idle, BufferedImage leftStep, BufferedImage rightStep,
            int spriteNum) {
        BufferedImage selected = switch (spriteNum) {
            case LEFT_STEP -> leftStep;
            case RIGHT_STEP -> rightStep;
            default -> idle;
        };
        if (selected != null) {
            return selected;
        }
        if (idle != null) {
            return idle;
        }
        if (leftStep != null) {
            return leftStep;
        }
        return rightStep;
    }

    public static BufferedImage frameForDirection(EntitySprites sprites, String direction, int spriteNum) {
        return switch (direction) {
            case "up" -> resolveFrame(sprites.up1, sprites.up2, sprites.up3, spriteNum);
            case "down" -> resolveFrame(sprites.down1, sprites.down2, sprites.down3, spriteNum);
            case "left" -> resolveFrame(sprites.left1, sprites.left2, sprites.left3, spriteNum);
            case "right" -> resolveFrame(sprites.right1, sprites.right2, sprites.right3, spriteNum);
            default -> null;
        };
    }
}
