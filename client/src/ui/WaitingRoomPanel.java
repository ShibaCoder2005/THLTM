package ui;

import java.awt.BorderLayout;
import java.awt.Color;
import java.awt.FlowLayout;
import java.awt.Font;
import java.awt.GridLayout;

import javax.swing.BorderFactory;
import javax.swing.JButton;
import javax.swing.JLabel;
import javax.swing.JPanel;
import javax.swing.JScrollPane;
import javax.swing.JTextArea;
import javax.swing.JTextField;
import javax.swing.SwingConstants;

import net.PacketModels.ChatMessage;
import net.PacketModels.RoomUpdate;
import net.Protocol;

/**
 * Phòng chờ 1v1.
 * <pre>
 * ┌──────────────────────────────────────────────────────────────────┐
 * │                  Phong #id - tên phòng                           │
 * │                  Map | Chế độ                                    │
 * │       ┌── HOST (P1) ──┐          ┌── GUEST (P2) ──┐              │
 * │       │ tên, Elo      │          │ tên, Elo       │              │
 * │       │ [SAN SANG]    │          │ [Chua san sang]│              │
 * │       └───────────────┘          └────────────────┘              │
 * │  Chat phòng ............................. [nhập tin] [Gui]       │
 * │                [San sang]     [Roi phong]                        │
 * └──────────────────────────────────────────────────────────────────┘
 * </pre>
 * <pre>
 *  Mục lục hàm
 *      WaitingRoomPanel  dựng phòng chờ, gắn sự kiện nút
 *      updateRoom        hiện hai người chơi, Ready, bản đồ, chế độ
 *      clearChat         xoá khung chat
 *      appendChat        thêm một tin vào khung chat
 *
 *    interface Actions (Main cài đặt)
 *      onToggleReady     bấm sẵn sàng hoặc huỷ
 *      onLeaveRoom       bấm rời phòng
 *      onSendRoomChat    gửi chat
 * </pre>
 */
public class WaitingRoomPanel extends JPanel {
    public interface Actions {
        void onToggleReady(boolean nextReady);
        void onLeaveRoom();
        void onSendRoomChat(String text);
    }

    private final JLabel titleLabel = new JLabel("Phong cho", SwingConstants.CENTER);
    private final JLabel metaLabel = new JLabel(" ", SwingConstants.CENTER);
    private final JLabel p1Label = new JLabel("P1: (Trong)", SwingConstants.CENTER);
    private final JLabel p2Label = new JLabel("P2: (Trong)", SwingConstants.CENTER);
    private final JButton readyBtn = new JButton("San sang");
    private final JTextArea chatArea = new JTextArea();
    private final JTextField chatInput = new JTextField();
    private boolean myReady = false;

    public WaitingRoomPanel(Actions actions) {
        setLayout(new BorderLayout(10, 10));
        setBackground(new Color(30, 34, 44));
        setBorder(BorderFactory.createEmptyBorder(16, 20, 16, 20));

        JPanel header = new JPanel(new GridLayout(2, 1, 4, 4));
        header.setOpaque(false);
        titleLabel.setFont(new Font("SansSerif", Font.BOLD, 26));
        titleLabel.setForeground(Color.WHITE);
        metaLabel.setForeground(new Color(200, 215, 240));
        header.add(titleLabel);
        header.add(metaLabel);
        add(header, BorderLayout.NORTH);

        JPanel cards = new JPanel(new GridLayout(1, 2, 16, 0));
        cards.setOpaque(false);
        p1Label.setOpaque(true);
        p1Label.setBackground(new Color(42, 60, 92));
        p1Label.setForeground(Color.WHITE);
        p1Label.setFont(new Font("SansSerif", Font.BOLD, 18));
        p1Label.setBorder(BorderFactory.createLineBorder(new Color(90, 140, 220), 2));

        p2Label.setOpaque(true);
        p2Label.setBackground(new Color(88, 44, 52));
        p2Label.setForeground(Color.WHITE);
        p2Label.setFont(new Font("SansSerif", Font.BOLD, 18));
        p2Label.setBorder(BorderFactory.createLineBorder(new Color(220, 95, 105), 2));

        cards.add(p1Label);
        cards.add(p2Label);

        JPanel chatPanel = new JPanel(new BorderLayout(4, 4));
        chatPanel.setBorder(BorderFactory.createTitledBorder("Chat phong (chi 2 nguoi trong phong thay)"));
        chatArea.setEditable(false);
        chatArea.setLineWrap(true);
        chatArea.setWrapStyleWord(true);
        chatPanel.add(new JScrollPane(chatArea), BorderLayout.CENTER);
        JPanel chatRow = new JPanel(new BorderLayout(4, 0));
        JButton sendBtn = new JButton("Gui");
        chatRow.add(chatInput, BorderLayout.CENTER);
        chatRow.add(sendBtn, BorderLayout.EAST);
        chatPanel.add(chatRow, BorderLayout.SOUTH);

        JPanel center = new JPanel(new GridLayout(2, 1, 0, 12));
        center.setOpaque(false);
        center.add(cards);
        center.add(chatPanel);
        add(center, BorderLayout.CENTER);

        JPanel bottom = new JPanel(new FlowLayout(FlowLayout.CENTER, 16, 4));
        bottom.setOpaque(false);
        JButton leaveBtn = new JButton("Roi phong");
        bottom.add(readyBtn);
        bottom.add(leaveBtn);
        add(bottom, BorderLayout.SOUTH);

        readyBtn.addActionListener(e -> actions.onToggleReady(!myReady));
        leaveBtn.addActionListener(e -> actions.onLeaveRoom());
        Runnable doSend = () -> {
            String txt = chatInput.getText().trim();
            if (!txt.isEmpty()) {
                chatInput.setText("");
                actions.onSendRoomChat(txt);
            }
        };
        sendBtn.addActionListener(e -> doSend.run());
        chatInput.addActionListener(e -> doSend.run());
    }

    public void updateRoom(RoomUpdate upd, int myUserId) {
        titleLabel.setText("Phong #" + upd.roomId() + " - " + upd.roomName());
        metaLabel.setText("Map: " + Protocol.mapName(upd.mapId())
                + "   |   Che do: " + Protocol.modeSummary(upd.modeFlags()));

        p1Label.setText("<html><center>HOST (P1)<br/>" + upd.p1Name()
                + "<br/>Elo: " + upd.p1Elo() + " (" + Protocol.rankTier(upd.p1Elo()) + ")"
                + "<br/><br/>" + (upd.p1Ready() ? "[SAN SANG]" : "[Chua san sang]") + "</center></html>");

        if (upd.p2UserId() != 0) {
            p2Label.setText("<html><center>GUEST (P2)<br/>" + upd.p2Name()
                    + "<br/>Elo: " + upd.p2Elo() + " (" + Protocol.rankTier(upd.p2Elo()) + ")"
                    + "<br/><br/>" + (upd.p2Ready() ? "[SAN SANG]" : "[Chua san sang]") + "</center></html>");
        } else {
            p2Label.setText("<html><center>GUEST (P2)<br/>Dang cho nguoi choi...</center></html>");
        }

        if (myUserId == upd.p1UserId()) {
            myReady = upd.p1Ready();
        } else if (myUserId == upd.p2UserId()) {
            myReady = upd.p2Ready();
        }
        readyBtn.setText(myReady ? "Huy san sang" : "San sang");
    }

    public void clearChat() {
        chatArea.setText("");
    }

    public void appendChat(ChatMessage msg) {
        chatArea.append(msg.sender() + ": " + msg.text() + "\n");
        chatArea.setCaretPosition(chatArea.getDocument().getLength());
    }
}
