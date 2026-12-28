package main;

import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.image.BufferedImage;

/**
 * Phóng/thu ảnh sprite về kích thước ô.
 * <pre>
 *  Mục lục hàm
 *
 *    scaleImage  phóng ảnh (2 bản: mượt, hoặc giữ nét pixel art)
 * </pre>
 */
public class UtilityTool {
    public BufferedImage scaleImage(BufferedImage original, int width, int height) {
        return scaleImage(original, width, height, false);
    }

    /**
     * @param nearestNeighbor dùng true cho pixel art (vd. tile 36x36 -> 48x48)
     */
    public BufferedImage scaleImage(BufferedImage original, int width, int height, boolean nearestNeighbor) {
        BufferedImage scaledImage = new BufferedImage(width, height, BufferedImage.TYPE_INT_ARGB);
        Graphics2D g2 = scaledImage.createGraphics();
        if (nearestNeighbor) {
            g2.setRenderingHint(RenderingHints.KEY_INTERPOLATION,
                    RenderingHints.VALUE_INTERPOLATION_NEAREST_NEIGHBOR);
        }
        g2.drawImage(original, 0, 0, width, height, null);
        g2.dispose();

        return scaledImage;
    }
}
