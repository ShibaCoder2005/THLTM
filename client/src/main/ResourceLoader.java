package main;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;

/**
 * Tìm tài nguyên theo 2 bước.
 * <pre>   [1] classpath (khi đóng gói jar) ─▶ không có ─▶ [2] thư mục res/ cạnh chương trình</pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *
 *    + getResourceAsStream  mở tài nguyên để đọc (ảnh, bản đồ, font)
 *    + getResource          lấy địa chỉ URL của tài nguyên (âm thanh)
 *    - toFallbackFile       đổi đường dẫn tài nguyên sang file trong res/
 * </pre>
 */
public class ResourceLoader {
    private static final String FALLBACK_ROOT = "res";

    public static InputStream getResourceAsStream(String resourcePath) {
        InputStream is = ResourceLoader.class.getResourceAsStream(resourcePath);
        if (is != null) {
            return is;
        }

        File file = toFallbackFile(resourcePath);
        if (file.exists() && file.isFile()) {
            try {
                return new FileInputStream(file);
            } catch (IOException ignored) {
            }
        }

        return null;
    }

    public static URL getResource(String resourcePath) {
        URL url = ResourceLoader.class.getResource(resourcePath);
        if (url != null) {
            return url;
        }

        File file = toFallbackFile(resourcePath);
        if (file.exists() && file.isFile()) {
            try {
                return file.toURI().toURL();
            } catch (IOException ignored) {
            }
        }

        return null;
    }

    private static File toFallbackFile(String resourcePath) {
        String relative = resourcePath.startsWith("/") ? resourcePath.substring(1) : resourcePath;
        relative = relative.replace('/', File.separatorChar);
        return new File(FALLBACK_ROOT + File.separator + relative);
    }
}
