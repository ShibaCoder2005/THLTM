package entity.data;

/**
 * Cờ trạng thái; tương ứng FSTATE_* của giao thức.
 * <pre>
 *  Không có hàm: chỉ chứa dữ liệu.
 * </pre>
 */
public class EntityFlags {
    public boolean collisionOn;
    public boolean attacking;
    public boolean blocking;
    public boolean alive = true;
    public boolean dying;
    public boolean burning;
}
