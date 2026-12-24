package main.input;

import main.KeyHandler;

public interface InputState {
    void onKeyPressed(KeyHandler keyHandler, int keyCode);
}
