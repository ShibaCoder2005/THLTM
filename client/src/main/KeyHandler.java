package main;

import java.awt.event.KeyEvent;
import java.awt.event.KeyListener;

import main.input.InputStateRouter;

public class KeyHandler implements KeyListener {
    GamePanel gp;
    private final InputStateRouter inputStateRouter;

    public KeyHandler(GamePanel gp) {
        this.gp = gp;
        this.inputStateRouter = new InputStateRouter(gp);
    }

    public GamePanel getGamePanel() {
        return gp;
    }

    @Override
    public void keyTyped(KeyEvent e) {
    }

    @Override
    public void keyPressed(KeyEvent e) {
        inputStateRouter.dispatch(this, e.getKeyCode());
    }

    @Override
    public void keyReleased(KeyEvent e) {
        int code = e.getKeyCode();
        var p1 = gp.player1.controls;
        var p2 = gp.player2.controls;

        if (code == KeyEvent.VK_W) {
            p1.upPressed = false;
        }
        if (code == KeyEvent.VK_S) {
            p1.downPressed = false;
        }
        if (code == KeyEvent.VK_A) {
            p1.leftPressed = false;
        }
        if (code == KeyEvent.VK_D) {
            p1.rightPressed = false;
        }
        if (code == KeyEvent.VK_F) {
            p1.skillFPressed = false;
        }
        if (code == KeyEvent.VK_I) {
            p1.skillIPressed = false;
        }
        if (code == KeyEvent.VK_K) {
            p1.blockPressed = false;
        }

        if (code == KeyEvent.VK_UP) {
            p2.upPressed = false;
        }
        if (code == KeyEvent.VK_DOWN) {
            p2.downPressed = false;
        }
        if (code == KeyEvent.VK_LEFT) {
            p2.leftPressed = false;
        }
        if (code == KeyEvent.VK_RIGHT) {
            p2.rightPressed = false;
        }
        if (code == KeyEvent.VK_NUMPAD2 || code == KeyEvent.VK_PERIOD) {
            p2.skillFPressed = false;
        }
        if (code == KeyEvent.VK_NUMPAD3 || code == KeyEvent.VK_COMMA) {
            p2.skillIPressed = false;
        }
        if (code == KeyEvent.VK_NUMPAD0 || code == KeyEvent.VK_SLASH) {
            p2.blockPressed = false;
        }
    }
}
