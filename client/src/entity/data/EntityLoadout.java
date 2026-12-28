package entity.data;

import entity.Entity;
import entity.Projectile;

/**
 * Trang bị đang dùng: kiếm, khiên, 2 loại đạn.
 * <pre>
 *  Không có hàm: chỉ chứa dữ liệu.
 * </pre>
 */
public class EntityLoadout {
    public Entity currentWeapon;
    public Entity currentShield;
    public Projectile skillFireball;
    public Projectile skillPlasma;
}
