package main;

import java.awt.event.KeyEvent;

import main.input.InputState;

/**
 * Đang tạm dừng: chỉ nhận phím P để chơi tiếp.
 * <pre>
 *  Mục lục hàm
 *
 *    onKeyPressed  bấm P thì chơi tiếp
 * </pre>
 */
public class PauseInputState implements InputState {

    @Override
    public void onKeyPressed(KeyHandler keyHandler, int code) {
        var gp = keyHandler.getGamePanel();
        if (code == KeyEvent.VK_P) {
            gp.gameState = gp.playState;
        }
    }
}
