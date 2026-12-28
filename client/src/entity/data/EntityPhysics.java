package entity.data;

import java.awt.Rectangle;

/**
 * Hình va chạm.
 * <pre>   solidArea: thân ; attackArea: tầm đánh ; solidAreaDefaultX/Y: để khôi phục</pre>
 * <pre>
 *  Không có hàm: chỉ chứa dữ liệu.
 * </pre>
 */
public class EntityPhysics {
    public Rectangle solidArea = new Rectangle(0, 0, 48, 48);
    public Rectangle attackArea = new Rectangle(0, 0, 0, 0);
    public int solidAreaDefaultX;
    public int solidAreaDefaultY;
}
