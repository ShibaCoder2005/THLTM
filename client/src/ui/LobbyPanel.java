package ui;

import java.awt.BorderLayout;
import java.awt.Color;
import java.awt.Dimension;
import java.awt.FlowLayout;
import java.awt.Font;
import java.util.List;

import javax.swing.BorderFactory;
import javax.swing.JButton;
import javax.swing.JCheckBox;
import javax.swing.JComboBox;
import javax.swing.JLabel;
import javax.swing.JOptionPane;
import javax.swing.JPanel;
import javax.swing.JScrollPane;
import javax.swing.JSplitPane;
import javax.swing.JTable;
import javax.swing.JTextArea;
import javax.swing.JTextField;
import javax.swing.ListSelectionModel;
import javax.swing.table.DefaultTableModel;

import net.PacketModels.ChatMessage;
import net.PacketModels.LoginResp;
import net.PacketModels.RoomInfo;
import net.Protocol;

/**
 * Sảnh chờ.
 * <pre>
 * ┌────────────────────────────────────────────────────────────────────────┐
 * │ user | Elo (rank) | W/L   [Lam moi][Tao phong][Vao phong][BXH][Out]    │
 * │ ──────────────────────────────────────────┬─────────────────────────── │
 * │ ID | Ten phong | Nguoi | Map | Che do     │ Chat Lobby                 │
 * │  1 | ...       | 1/2   | ... | ...        │ a: xin chào                │
 * │           (tối đa 20 phòng)               │ [ nhập tin ... ] [Gui]     │
 * └────────────────────────────────────────────────────────────────────────┘
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *      + LobbyPanel        dựng màn sảnh, gắn sự kiện nút
 *      - showCreateDialog  hộp thoại tạo phòng
 *      + setUser           hiện tên, Elo, thắng thua
 *      + setRooms          hiện danh sách phòng
 *      + clearChat         xoá khung chat
 *      + appendChat        thêm một tin vào khung chat
 *
 *    interface Actions (Main cài đặt)
 *      + onRefreshRooms    bấm làm mới danh sách
 *      + onCreateRoom      xác nhận tạo phòng
 *      + onJoinRoom        chọn vào phòng
 *      + onLeaderboard     bấm xem bảng xếp hạng
 *      + onSendLobbyChat   gửi chat
 *      + onLogout          bấm đăng xuất
 * </pre>
 */
public class LobbyPanel extends JPanel {
    public interface Actions {
        void onRefreshRooms();
        void onCreateRoom(String name, int mapId, int modeFlags);
        void onJoinRoom(int roomId);
        void onSpectateRoom(int roomId);
        void onToggleQueue(boolean join);
        void onRequestReplays();
        void onLeaderboard();
        void onSendLobbyChat(String text);
        void onLogout();
    }

    private final JLabel userLabel = new JLabel(" ");
    private final DefaultTableModel roomModel = new DefaultTableModel(
            new String[] { "ID", "Ten phong", "Nguoi choi", "Map", "Che do", "Trang thai" }, 0) {
        @Override
        public boolean isCellEditable(int row, int column) {
            return false;
        }
    };
    private final JTable roomTable = new JTable(roomModel);
    private final JTextArea chatArea = new JTextArea();
    private final JTextField chatInput = new JTextField();
    private final JButton queueBtn = new JButton("Tim tran");
    private boolean inQueue = false;

    public LobbyPanel(Actions actions) {
        setLayout(new BorderLayout(8, 8));
        setBackground(new Color(30, 34, 44));
        setBorder(BorderFactory.createEmptyBorder(10, 12, 10, 12));

        JPanel top = new JPanel(new BorderLayout());
        top.setOpaque(false);
        userLabel.setForeground(Color.WHITE);
        userLabel.setFont(new Font("SansSerif", Font.BOLD, 16));
        top.add(userLabel, BorderLayout.WEST);

        JPanel topBtns = new JPanel(new FlowLayout(FlowLayout.RIGHT, 6, 0));
        topBtns.setOpaque(false);
        JButton refreshBtn = new JButton("Lam moi");
        JButton createBtn = new JButton("Tao phong");
        JButton joinBtn = new JButton("Vao phong");
        JButton watchBtn = new JButton("Xem tran");
        JButton replayBtn = new JButton("Xem lai");
        JButton lbBtn = new JButton("Bang xep hang");
        JButton logoutBtn = new JButton("Dang xuat");
        topBtns.add(refreshBtn);
        topBtns.add(createBtn);
        topBtns.add(joinBtn);
        topBtns.add(watchBtn);
        topBtns.add(replayBtn);
        topBtns.add(queueBtn);
        topBtns.add(lbBtn);
        topBtns.add(logoutBtn);
        top.add(topBtns, BorderLayout.EAST);
        add(top, BorderLayout.NORTH);

        roomTable.setSelectionMode(ListSelectionModel.SINGLE_SELECTION);
        JScrollPane roomScroll = new JScrollPane(roomTable);
        roomScroll.setBorder(BorderFactory.createTitledBorder("Danh sach phong (toi da 20)"));

        JPanel chatPanel = new JPanel(new BorderLayout(4, 4));
        chatPanel.setBorder(BorderFactory.createTitledBorder("Chat Lobby (Ring Buffer 30 tin)"));
        chatPanel.setPreferredSize(new Dimension(340, 0));
        chatArea.setEditable(false);
        chatArea.setLineWrap(true);
        chatArea.setWrapStyleWord(true);
        chatPanel.add(new JScrollPane(chatArea), BorderLayout.CENTER);

        JPanel chatSendRow = new JPanel(new BorderLayout(4, 0));
        JButton sendBtn = new JButton("Gui");
        chatSendRow.add(chatInput, BorderLayout.CENTER);
        chatSendRow.add(sendBtn, BorderLayout.EAST);
        chatPanel.add(chatSendRow, BorderLayout.SOUTH);

        JSplitPane split = new JSplitPane(JSplitPane.HORIZONTAL_SPLIT, roomScroll, chatPanel);
        split.setResizeWeight(0.68);
        add(split, BorderLayout.CENTER);

        refreshBtn.addActionListener(e -> actions.onRefreshRooms());
        createBtn.addActionListener(e -> showCreateDialog(actions));
        joinBtn.addActionListener(e -> {
            int row = roomTable.getSelectedRow();
            if (row >= 0) {
                int rid = (Integer) roomModel.getValueAt(row, 0);
                actions.onJoinRoom(rid);
            } else {
                JOptionPane.showMessageDialog(this, "Hay chon 1 phong trong danh sach.");
            }
        });
        watchBtn.addActionListener(e -> {
            int row = roomTable.getSelectedRow();
            if (row >= 0) {
                int rid = (Integer) roomModel.getValueAt(row, 0);
                actions.onSpectateRoom(rid);
            } else {
                JOptionPane.showMessageDialog(this, "Hay chon 1 phong dang dau de xem.");
            }
        });
        lbBtn.addActionListener(e -> actions.onLeaderboard());
        replayBtn.addActionListener(e -> actions.onRequestReplays());
        queueBtn.addActionListener(e -> actions.onToggleQueue(!inQueue));
        logoutBtn.addActionListener(e -> actions.onLogout());

        Runnable doSend = () -> {
            String txt = chatInput.getText().trim();
            if (!txt.isEmpty()) {
                chatInput.setText("");
                actions.onSendLobbyChat(txt);
            }
        };
        sendBtn.addActionListener(e -> doSend.run());
        chatInput.addActionListener(e -> doSend.run());
    }

    private void showCreateDialog(Actions actions) {
        JTextField nameField = new JTextField("Phong 1v1");
        JComboBox<String> mapBox = new JComboBox<>(new String[] { "Classic Arena", "Volcano Lava (Map 2)" });
        JCheckBox sdBox = new JCheckBox("Sudden Death 99s");
        JCheckBox x2Box = new JCheckBox("Double Damage (x2)");

        JPanel form = new JPanel(new BorderLayout(4, 4));
        JPanel fields = new JPanel(new java.awt.GridLayout(0, 1, 4, 4));
        fields.add(new JLabel("Ten phong (3..31 ky tu):"));
        fields.add(nameField);
        fields.add(new JLabel("Ban do:"));
        fields.add(mapBox);
        fields.add(sdBox);
        fields.add(x2Box);
        form.add(fields, BorderLayout.CENTER);

        int res = JOptionPane.showConfirmDialog(this, form, "Tao phong moi",
                JOptionPane.OK_CANCEL_OPTION, JOptionPane.PLAIN_MESSAGE);
        if (res == JOptionPane.OK_OPTION) {
            int mapId = mapBox.getSelectedIndex() == 1 ? Protocol.MAP_VOLCANO_LAVA : Protocol.MAP_ARENA_CLASSIC;
            int mode = Protocol.MODE_STANDARD;
            if (sdBox.isSelected()) {
                mode |= Protocol.MODE_SUDDEN_DEATH;
            }
            if (x2Box.isSelected()) {
                mode |= Protocol.MODE_DOUBLE_DAMAGE;
            }
            actions.onCreateRoom(nameField.getText().trim(), mapId, mode);
        }
    }

    public void setUser(LoginResp user) {
        if (user == null) {
            userLabel.setText(" ");
            return;
        }
        userLabel.setText(String.format("%s  |  Elo: %d (%s)  |  W/L: %d/%d",
                user.username(), user.elo(), Protocol.rankTier(user.elo()), user.wins(), user.losses()));
    }

    public void setRooms(List<RoomInfo> rooms) {
        roomModel.setRowCount(0);
        for (RoomInfo r : rooms) {
            String st = switch (r.status()) {
                case Protocol.ROOM_WAITING -> "Cho";
                case Protocol.ROOM_FULL -> "Du 2/2";
                case Protocol.ROOM_IN_BATTLE -> "Dang dau";
                default -> "?";
            };
            roomModel.addRow(new Object[] {
                    r.roomId(), r.roomName(), r.playerCount() + "/2",
                    Protocol.mapName(r.mapId()), Protocol.modeSummary(r.modeFlags()), st
            });
        }
    }

    public void clearChat() {
        chatArea.setText("");
    }

    public void appendChat(ChatMessage msg) {
        chatArea.append(msg.sender() + ": " + msg.text() + "\n");
        chatArea.setCaretPosition(chatArea.getDocument().getLength());
    }

    public void setQueueState(boolean queued) {
        this.inQueue = queued;
        queueBtn.setText(queued ? "Huy tim tran" : "Tim tran");
    }
}
