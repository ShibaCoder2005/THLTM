package main;

import java.awt.event.KeyEvent;

import main.input.InputState;

public class PauseInputState implements InputState {

    @Override
    public void onKeyPressed(KeyHandler keyHandler, int code) {
        var gp = keyHandler.getGamePanel();
        if (code == KeyEvent.VK_P) {
            gp.gameState = gp.playState;
        }
    }
}
