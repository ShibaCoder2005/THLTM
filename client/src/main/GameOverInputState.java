package main;

import java.awt.event.KeyEvent;

import main.input.InputState;

/**
 * Màn kết quả: W/S chọn, J hoặc Enter xác nhận.
 * <pre>
 *    mục 0: offline "Đấu lại"  | online "Ready" (xin rematch)
 *    mục 1: offline "Về menu"  | online "Back"  (rời phòng)
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    onKeyPressed  chọn và xác nhận mục trên màn kết quả
 * </pre>
 */
public class GameOverInputState implements InputState {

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
            if (gp.onlineMode) {
                if (gp.ui.commandNum == 0) {
                    gp.onlineRequestRematch();
                } else if (gp.ui.commandNum == 1) {
                    gp.onlineBackToLobby();
                }
                return;
            }
            if (gp.ui.commandNum == 0) {
                gp.retry();
                gp.gameState = gp.playState;
                gp.playMusic(0);
            } else if (gp.ui.commandNum == 1) {
                gp.restart();
                gp.gameState = gp.titleState;
            }
        }
    }
}
