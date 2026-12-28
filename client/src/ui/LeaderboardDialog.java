package ui;

import java.awt.BorderLayout;
import java.awt.Frame;
import java.util.List;

import javax.swing.JButton;
import javax.swing.JDialog;
import javax.swing.JPanel;
import javax.swing.JScrollPane;
import javax.swing.JTable;
import javax.swing.table.DefaultTableModel;

import net.PacketModels.LeaderboardEntry;
import net.Protocol;

/**
 * Hộp thoại Top 10.
 * <pre>
 * ┌──────┬─────┬──────┬──────┬───────┬──────┐
 * │ Hạng │ Tên │ Rank │ Elo  │ Thắng │ Thua │
 * ├──────┼─────┼──────┼──────┼───────┼──────┤
 * │ #1   │ ... │ Gold │ 1124 │ 8     │ 2    │
 * └──────┴─────┴──────┴──────┴───────┴──────┘
 * </pre>
 * <pre>
 *  Mục lục hàm
 *
 *    LeaderboardDialog  dựng hộp thoại và bảng Top 10
 * </pre>
 */
public class LeaderboardDialog extends JDialog {
    public LeaderboardDialog(Frame owner, List<LeaderboardEntry> entries) {
        super(owner, "Bang xep hang Top 10", true);
        setSize(520, 360);
        setLocationRelativeTo(owner);
        setLayout(new BorderLayout(8, 8));

        DefaultTableModel model = new DefaultTableModel(
                new String[] { "Hang", "Ten", "Rank", "Elo", "Thang", "Thua" }, 0) {
            @Override
            public boolean isCellEditable(int row, int column) {
                return false;
            }
        };

        int rank = 1;
        for (LeaderboardEntry e : entries) {
            model.addRow(new Object[] {
                    "#" + rank++,
                    e.username(),
                    Protocol.rankTier(e.elo()),
                    e.elo(),
                    e.wins(),
                    e.losses()
            });
        }

        add(new JScrollPane(new JTable(model)), BorderLayout.CENTER);
        JPanel bottom = new JPanel();
        JButton closeBtn = new JButton("Dong");
        closeBtn.addActionListener(ev -> dispose());
        bottom.add(closeBtn);
        add(bottom, BorderLayout.SOUTH);
    }
}
