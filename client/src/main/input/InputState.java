package main.input;

import main.KeyHandler;

/**
 * Một bộ xử lý phím cho một gameState (mẫu thiết kế State).
 */
public interface InputState {
    void onKeyPressed(KeyHandler keyHandler, int keyCode);
}
