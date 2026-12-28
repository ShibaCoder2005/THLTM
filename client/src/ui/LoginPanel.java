package ui;

import java.awt.BorderLayout;
import java.awt.Color;
import java.awt.Font;
import java.awt.GridBagConstraints;
import java.awt.GridBagLayout;
import java.awt.Insets;

import javax.swing.BorderFactory;
import javax.swing.JButton;
import javax.swing.JLabel;
import javax.swing.JPanel;
import javax.swing.JPasswordField;
import javax.swing.JTextField;
import javax.swing.SwingConstants;

import net.Protocol;

/**
 * Màn đăng nhập / đăng ký / chơi offline.
 * <pre>
 * ┌──────────────────────────────────────────────────────────────────┐
 * │                      BKPvP Arena Online                          │
 * │                                                                  │
 * │             Server IP : [ 127.0.0.1        ]                     │
 * │             TCP Port  : [ 5500             ]                     │
 * │             Tai khoan : [                  ]                     │
 * │             Mat khau  : [ ******           ]                     │
 * │       [Dang nhap]   [Dang ky]   [Choi Offline 1v1]               │
 * │                     dòng trạng thái                              │
 * └──────────────────────────────────────────────────────────────────┘
 * </pre>
 * <pre>
 *  Mục lục hàm   (+ file khác gọi được, - chỉ dùng trong file này)
 *      + LoginPanel     dựng màn đăng nhập, gắn sự kiện nút
 *      - addRow         thêm một hàng nhãn và ô nhập
 *      - parsePort      đọc cổng, nhập sai thì dùng 5500
 *      + setStatus      hiện dòng thông báo xanh hoặc đỏ
 *
 *    interface Actions (Main cài đặt)
 *      + onLogin        bấm đăng nhập
 *      + onRegister     bấm đăng ký
 *      + onPlayOffline  bấm chơi offline
 * </pre>
 */
public class LoginPanel extends JPanel {
    public interface Actions {
        void onLogin(String host, int port, String username, String password);
        void onRegister(String host, int port, String username, String password);
        void onPlayOffline();
    }

    private final JTextField hostField = new JTextField("127.0.0.1", 18);
    private final JTextField portField = new JTextField(String.valueOf(Protocol.TCP_PORT_DEFAULT), 8);
    private final JTextField userField = new JTextField(18);
    private final JPasswordField passField = new JPasswordField(18);
    private final JLabel statusLabel = new JLabel(" ", SwingConstants.CENTER);

    public LoginPanel(Actions actions) {
        setLayout(new BorderLayout());
        setBackground(new Color(28, 32, 42));

        JLabel title = new JLabel("BKPvP Arena Online", SwingConstants.CENTER);
        title.setFont(new Font("SansSerif", Font.BOLD, 34));
        title.setForeground(Color.WHITE);
        title.setBorder(BorderFactory.createEmptyBorder(32, 0, 16, 0));
        add(title, BorderLayout.NORTH);

        JPanel card = new JPanel(new GridBagLayout());
        card.setBackground(new Color(40, 45, 58));
        card.setBorder(BorderFactory.createCompoundBorder(
                BorderFactory.createLineBorder(new Color(90, 105, 130), 2),
                BorderFactory.createEmptyBorder(24, 32, 24, 32)));

        GridBagConstraints g = new GridBagConstraints();
        g.insets = new Insets(6, 8, 6, 8);
        g.fill = GridBagConstraints.HORIZONTAL;

        addRow(card, g, 0, "Server IP:", hostField);
        addRow(card, g, 1, "TCP Port:", portField);
        addRow(card, g, 2, "Tai khoan:", userField);
        addRow(card, g, 3, "Mat khau:", passField);

        JPanel btnRow = new JPanel();
        btnRow.setOpaque(false);
        JButton loginBtn = new JButton("Dang nhap");
        JButton regBtn = new JButton("Dang ky");
        JButton offlineBtn = new JButton("Choi Offline 1v1");
        btnRow.add(loginBtn);
        btnRow.add(regBtn);
        btnRow.add(offlineBtn);

        g.gridx = 0;
        g.gridy = 4;
        g.gridwidth = 2;
        card.add(btnRow, g);

        statusLabel.setForeground(new Color(255, 210, 100));
        g.gridy = 5;
        card.add(statusLabel, g);

        JPanel wrapper = new JPanel(new GridBagLayout());
        wrapper.setOpaque(false);
        wrapper.add(card);
        add(wrapper, BorderLayout.CENTER);

        loginBtn.addActionListener(e -> {
            int port = parsePort();
            actions.onLogin(hostField.getText().trim(), port,
                    userField.getText().trim(), new String(passField.getPassword()));
        });
        regBtn.addActionListener(e -> {
            int port = parsePort();
            actions.onRegister(hostField.getText().trim(), port,
                    userField.getText().trim(), new String(passField.getPassword()));
        });
        offlineBtn.addActionListener(e -> actions.onPlayOffline());
    }

    private void addRow(JPanel panel, GridBagConstraints g, int row, String label, java.awt.Component field) {
        g.gridwidth = 1;
        g.gridx = 0;
        g.gridy = row;
        JLabel l = new JLabel(label);
        l.setForeground(Color.WHITE);
        panel.add(l, g);
        g.gridx = 1;
        panel.add(field, g);
    }

    private int parsePort() {
        try {
            return Integer.parseInt(portField.getText().trim());
        } catch (NumberFormatException e) {
            return Protocol.TCP_PORT_DEFAULT;
        }
    }

    public void setStatus(boolean ok, String msg) {
        statusLabel.setForeground(ok ? new Color(120, 230, 140) : new Color(255, 130, 130));
        statusLabel.setText(msg == null || msg.isBlank() ? " " : msg);
    }
}
