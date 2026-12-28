package entity.role;

/**
 * Vật vẽ được và sắp được theo độ sâu.
 * <pre>   DrawableEntity + DepthSortableEntity ─▶ RenderableEntity</pre>
 * <pre>
 *  Không khai báo thêm hàm: gộp draw và getSortY của hai interface trên.
 * </pre>
 */
public interface RenderableEntity extends DrawableEntity, DepthSortableEntity {
}
