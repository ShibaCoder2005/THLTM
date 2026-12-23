package main;

import java.awt.event.KeyEvent;

import main.input.InputState;

public class PlayInputState implements InputState {

    @Override
    public void onKeyPressed(KeyHandler keyHandler, int code) {
        var gp = keyHandler.getGamePanel();
        var p1 = gp.player1.controls;
        var p2 = gp.player2.controls;

        if (code == KeyEvent.VK_W) {
            p1.upPressed = true;
        }
        if (code == KeyEvent.VK_S) {
            p1.downPressed = true;
        }
        if (code == KeyEvent.VK_A) {
            p1.leftPressed = true;
        }
        if (code == KeyEvent.VK_D) {
            p1.rightPressed = true;
        }
        if (code == KeyEvent.VK_J) {
            p1.attackPressed = true;
        }
        if (code == KeyEvent.VK_F) {
            p1.skillFPressed = true;
        }
        if (code == KeyEvent.VK_I) {
            p1.skillIPressed = true;
        }
        if (code == KeyEvent.VK_K) {
            p1.blockPressed = true;
        }

        if (code == KeyEvent.VK_UP) {
            p2.upPressed = true;
        }
        if (code == KeyEvent.VK_DOWN) {
            p2.downPressed = true;
        }
        if (code == KeyEvent.VK_LEFT) {
            p2.leftPressed = true;
        }
        if (code == KeyEvent.VK_RIGHT) {
            p2.rightPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD1 || code == KeyEvent.VK_L) {
            p2.attackPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD2 || code == KeyEvent.VK_PERIOD) {
            p2.skillFPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD3 || code == KeyEvent.VK_COMMA) {
            p2.skillIPressed = true;
        }
        if (code == KeyEvent.VK_NUMPAD0 || code == KeyEvent.VK_SLASH) {
            p2.blockPressed = true;
        }

        if (code == KeyEvent.VK_P) {
            gp.gameState = gp.pauseState;
        }
    }
}
