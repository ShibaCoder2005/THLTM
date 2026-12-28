package entity;

import java.awt.image.BufferedImage;

/**
 * Nạp ảnh đi bộ: {basePath}{Hướng}{1,2,3}.png
 * <pre>   thiếu khung 3 ─▶ dùng khung 2 ─▶ thiếu nữa ─▶ dùng khung 1</pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    - WalkSpriteLoader    chặn tạo đối tượng (lớp chỉ có hàm static)
 *    + loadFourDirections  nạp ảnh cả 4 hướng (2 bản: ảnh vuông hoặc tự chọn rộng, cao)
 *    - loadDirection       nạp 3 khung của một hướng, bù khung thiếu
 *    - setDirection        gán 3 khung vào đúng hướng
 * </pre>
 */
public final class WalkSpriteLoader {

    private WalkSpriteLoader() {
    }

    public static void loadFourDirections(Entity e, String basePath, int size) {
        loadFourDirections(e, basePath, size, size);
    }

    public static void loadFourDirections(Entity e, String basePath, int width, int height) {
        loadDirection(e, "up", basePath, "Up", width, height);
        loadDirection(e, "down", basePath, "Down", width, height);
        loadDirection(e, "left", basePath, "Left", width, height);
        loadDirection(e, "right", basePath, "Right", width, height);
    }

    private static void loadDirection(Entity e, String direction, String basePath, String suffix,
            int width, int height) {
        BufferedImage idle = e.setup(basePath + suffix + "1", width, height);
        BufferedImage leftStep = e.setup(basePath + suffix + "2", width, height);
        BufferedImage rightStep = e.setupOptional(basePath + suffix + "3", width, height);
        if (rightStep == null) {
            rightStep = leftStep != null ? leftStep : idle;
        }
        if (leftStep == null) {
            leftStep = idle;
        }
        if (idle == null) {
            idle = leftStep;
        }
        setDirection(e, direction, idle, leftStep, rightStep);
    }

    private static void setDirection(Entity e, String direction, BufferedImage idle, BufferedImage leftStep,
            BufferedImage rightStep) {
        switch (direction) {
            case "up" -> {
                e.sprites.up1 = idle;
                e.sprites.up2 = leftStep;
                e.sprites.up3 = rightStep;
            }
            case "down" -> {
                e.sprites.down1 = idle;
                e.sprites.down2 = leftStep;
                e.sprites.down3 = rightStep;
            }
            case "left" -> {
                e.sprites.left1 = idle;
                e.sprites.left2 = leftStep;
                e.sprites.left3 = rightStep;
            }
            case "right" -> {
                e.sprites.right1 = idle;
                e.sprites.right2 = leftStep;
                e.sprites.right3 = rightStep;
            }
            default -> {
            }
        }
    }
}
