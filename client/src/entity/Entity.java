package entity;

import java.awt.Graphics2D;
import java.awt.image.BufferedImage;

import entity.data.EntityCombat;
import entity.data.EntityFlags;
import entity.data.EntityInventory;
import entity.data.EntityLoadout;
import entity.data.EntityPhysics;
import entity.data.EntityPosition;
import entity.data.EntitySprites;
import entity.data.EntityTimers;
import entity.role.RenderableEntity;
import entity.role.UpdatableEntity;
import main.GamePanel;

/**
 * Lớp gốc của mọi vật thể: ghép từ các khối dữ liệu và thành phần hành vi.
 * <pre>
 *                          Entity
 *         dữ liệu (entity/data): sprites, position, flags, timers,
 *                                combat, physics, inventory, loadout
 *         hành vi (component)  : render, transform, asset
 *                            │
 *        ┌───────────────────┼─────────────────────┐
 *     Fighter            Projectile        OBJ_Sword_Normal, OBJ_Shield_Wood
 *   (người chơi)       ├─ OBJ_Fireball          (trang bị)
 *                      └─ OBJ_Plasma
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    Entity                  tạo vật thể gắn với GamePanel
 *    getScreenX, getScreenY  toạ độ trên màn hình
 *    getSortY                giá trị y để xếp thứ tự vẽ
 *    update                  cập nhật mỗi khung (lớp con viết lại)
 *    inCamera                vật có nằm trong màn hình không
 *    draw                    vẽ vật thể
 *    setup                   nạp ảnh bắt buộc, in lỗi nếu đọc hỏng
 *    setupOptional           nạp ảnh có thể thiếu, không báo lỗi
 * </pre>
 */
public class Entity implements UpdatableEntity, RenderableEntity {
    public GamePanel gp;

    public final EntitySprites sprites = new EntitySprites();
    public final EntityPosition position = new EntityPosition();
    public final EntityFlags flags = new EntityFlags();
    public final EntityTimers timers = new EntityTimers();
    public final EntityCombat combat = new EntityCombat();
    public final EntityPhysics physics = new EntityPhysics();
    public final EntityInventory inventory = new EntityInventory();
    public final EntityLoadout loadout = new EntityLoadout();

    private final EntityRenderComponent renderComponent = new EntityRenderComponent();
    private final EntityTransformComponent transformComponent = new EntityTransformComponent();
    private final EntityAssetComponent assetComponent = new EntityAssetComponent();

    public Entity(GamePanel gp) {
        this.gp = gp;
    }

    public int getScreenX() {
        return transformComponent.getScreenX(this);
    }

    public int getScreenY() {
        return transformComponent.getScreenY(this);
    }

    @Override
    public int getSortY() {
        return position.worldY;
    }

    @Override
    public void update() {
    }

    public boolean inCamera() {
        return transformComponent.inCamera(this);
    }

    @Override
    public void draw(Graphics2D g2) {
        renderComponent.draw(this, g2);
    }

    public BufferedImage setup(String imagePath, int width, int height) {
        return assetComponent.setup(this, imagePath, width, height);
    }

    public BufferedImage setupOptional(String imagePath, int width, int height) {
        return assetComponent.setupOptional(this, imagePath, width, height);
    }
}
