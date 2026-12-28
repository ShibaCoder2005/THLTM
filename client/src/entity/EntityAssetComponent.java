package entity;

import java.awt.image.BufferedImage;
import java.io.IOException;
import javax.imageio.ImageIO;
import main.ResourceLoader;
import main.UtilityTool;

/**
 * Thành phần nạp ảnh PNG và phóng về đúng cỡ.
 * <pre>
 *  Mục lục hàm
 *
 *    setup          nạp ảnh PNG và phóng về đúng cỡ, in lỗi nếu đọc hỏng
 *    setupOptional  như setup nhưng im lặng khi lỗi
 * </pre>
 */
class EntityAssetComponent {

    BufferedImage setup(Entity entity, String imagePath, int width, int height) {
        UtilityTool uTool = new UtilityTool();
        BufferedImage image = null;

        try (var stream = ResourceLoader.getResourceAsStream(imagePath + ".png")) {
            if (stream == null) {
                return null;
            }
            image = ImageIO.read(stream);
            if (image != null) {
                image = uTool.scaleImage(image, width, height);
            }
        } catch (IOException e) {
            e.printStackTrace();
        }
        return image;
    }

    BufferedImage setupOptional(Entity entity, String imagePath, int width, int height) {
        UtilityTool uTool = new UtilityTool();

        try (var stream = ResourceLoader.getResourceAsStream(imagePath + ".png")) {
            if (stream == null) {
                return null;
            }
            BufferedImage image = ImageIO.read(stream);
            if (image == null) {
                return null;
            }
            return uTool.scaleImage(image, width, height);
        } catch (IOException e) {
            return null;
        }
    }
}
