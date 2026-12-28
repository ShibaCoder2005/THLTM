package entity;

/**
 * 8 cờ phím của một đấu sĩ (offline), khớp 8 bit BTN_* của giao thức:
 * <pre>   up down left right attack skillF skillI block</pre>
 * <pre>
 *  Không có hàm: chỉ chứa 8 cờ phím.
 * </pre>
 */
public class FighterControls {
    public boolean upPressed;
    public boolean downPressed;
    public boolean leftPressed;
    public boolean rightPressed;
    public boolean attackPressed;
    public boolean skillFPressed;
    public boolean skillIPressed;
    public boolean blockPressed;
}
