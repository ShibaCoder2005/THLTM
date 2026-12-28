package tile;

import java.awt.image.BufferedImage;

/**
 * Một loại ô: ảnh và có chặn đường hay không.
 * <pre>
 *  Không có hàm: chỉ chứa dữ liệu.
 * </pre>
 */
public class Tile {
    public BufferedImage image;
    public boolean collision = false;
}
