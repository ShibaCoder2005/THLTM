package main.input;

import main.KeyHandler;

/**
 * Một bộ xử lý phím cho một gameState (mẫu thiết kế State).
 * <pre>
 *  Mục lục hàm
 *
 *    onKeyPressed  xử lý một phím vừa bấm
 * </pre>
 */
public interface InputState {
    void onKeyPressed(KeyHandler keyHandler, int keyCode);
}
