package entity.role;

/**
 * Vật vẽ được và sắp được theo độ sâu.
 * <pre>   DrawableEntity + DepthSortableEntity ─▶ RenderableEntity</pre>
 */
public interface RenderableEntity extends DrawableEntity, DepthSortableEntity {
}
