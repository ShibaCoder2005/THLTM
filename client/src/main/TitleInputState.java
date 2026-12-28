package main;

import java.awt.event.KeyEvent;

import main.input.InputState;

/**
 * Menu chính: W/S chọn BẮT ĐẦU / THOÁT, J hoặc Enter xác nhận.
 * <pre>
 *  Mục lục hàm
 *
 *    onKeyPressed  chọn và xác nhận mục ở menu chính
 * </pre>
 */
public class TitleInputState implements InputState {

    @Override
    public void onKeyPressed(KeyHandler keyHandler, int code) {
        var gp = keyHandler.getGamePanel();

        if (code == KeyEvent.VK_W || code == KeyEvent.VK_UP) {
            gp.ui.commandNum--;
            if (gp.ui.commandNum < 0) {
                gp.ui.commandNum = 1;
            }
            gp.playSE(9);
        }

        if (code == KeyEvent.VK_S || code == KeyEvent.VK_DOWN) {
            gp.ui.commandNum++;
            if (gp.ui.commandNum > 1) {
                gp.ui.commandNum = 0;
            }
            gp.playSE(9);
        }

        if (code == KeyEvent.VK_J || code == KeyEvent.VK_ENTER) {
            if (gp.ui.commandNum == 0) {
                gp.restart();
                gp.gameState = gp.playState;
                gp.playMusic(0);
            }
            if (gp.ui.commandNum == 1) {
                System.exit(0);
            }
        }
    }
}
