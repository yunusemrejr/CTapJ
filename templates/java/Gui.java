package app;

import java.awt.BorderLayout;
import java.awt.CardLayout;
import java.awt.Color;
import java.awt.Component;
import java.awt.Container;
import java.awt.Dimension;
import java.awt.Font;
import java.awt.Image;
import java.awt.Insets;
import java.awt.LayoutManager;
import java.awt.Toolkit;
import java.awt.datatransfer.StringSelection;
import java.io.File;
import java.io.IOException;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.Consumer;
import java.util.function.Supplier;
import javax.swing.BorderFactory;
import javax.swing.DefaultListModel;
import javax.swing.ImageIcon;
import javax.swing.JButton;
import javax.swing.JCheckBox;
import javax.swing.JComboBox;
import javax.swing.JComponent;
import javax.swing.JFileChooser;
import javax.swing.JFrame;
import javax.swing.JLabel;
import javax.swing.JList;
import javax.swing.JOptionPane;
import javax.swing.JPanel;
import javax.swing.JScrollPane;
import javax.swing.JTextArea;
import javax.swing.JTextField;
import javax.swing.ListSelectionModel;
import javax.swing.SwingUtilities;
import javax.swing.UIManager;

/**
 * Desktop window built with Swing. Every control sits at the position chosen in the
 * designer; controls that stretch keep their distance to the right or bottom edge.
 */
final class Gui {
    private static final int WIDTH = @@{win.w}, HEIGHT = @@{win.h}, SIDE = @@{win.side};
    private static final Color PRIMARY = new Color(0x@@{brand.primary_hex}), ON_PRIMARY = new Color(0x@@{brand.on_primary_hex}), BG = new Color(0x@@{brand.bg_hex}), SURFACE = new Color(0x@@{brand.surface_hex});
    private static final Color LINE = new Color(0x@@{brand.line_hex}), TEXT = new Color(0x@@{brand.fg_hex}), MUTED = new Color(0x@@{brand.muted_hex});
    private static final Font BODY = new Font("@@{brand.font_body|json}", Font.PLAIN, 14), HEAD = new Font("@@{brand.font_head|json}", Font.BOLD, 24), MONO = new Font(Font.MONOSPACED, Font.PLAIN, 13);

    private record Control(String type, String name, String text, String value, String action, String arg, int x, int y, int w, int h, boolean growW, boolean growH, String... options) {}

    private record Screen(String id, String title, List<Control> controls) {}

    private static final List<Screen> SCREENS = List.of(
@@for p in pages
        new Screen("@@{p.slug}", "@@{p.title|json}", List.of(
@@for b in p.blocks
            new Control("@@{b.type}", "@@{b.name}", "@@{b.title|json}", "@@{b.init|json}", "@@{b.action}", "@@{b.arg}", @@{b.x}, @@{b.y}, @@{b.w}, @@{b.h}, @@{?b.gw:true}@@{?!b.gw:false}, @@{?b.gh:true}@@{?!b.gh:false}@@{?b.option_list:, }@@{b.option_list})@@{?!b.last:,}
@@end
        ))@@{?!p.last:,}
@@end
    );

    /** Reads and writes one field, whatever control it is. */
    private record Field(Supplier<String> get, Consumer<String> set) {}

    private final JFrame frame = new JFrame(Main.NAME);
    private final CardLayout cards = new CardLayout();
    private final JPanel body = new JPanel(cards);
    private ImageIcon icon;

    static void open() {
        SwingUtilities.invokeLater(() -> new Gui().build());
    }

    private void build() {
        try { UIManager.setLookAndFeel(UIManager.getCrossPlatformLookAndFeelClassName()); } catch (Exception e) { /* the default look works too */ }
        UIManager.put("Button.select", LINE);
        icon = loadIcon();
        if (icon != null) frame.setIconImage(icon.getImage());
        for (Screen s : SCREENS) body.add(screen(s), s.id());
        frame.getContentPane().setBackground(BG);
        if (SIDE > 0) frame.add(sidebar(), BorderLayout.WEST);
        frame.add(body);
        frame.setDefaultCloseOperation(JFrame.EXIT_ON_CLOSE);
        body.setPreferredSize(new Dimension(WIDTH - SIDE, HEIGHT));
        frame.pack();
        frame.setMinimumSize(new Dimension(520, 360));
        frame.setLocationRelativeTo(null);
        frame.setVisible(true);
    }

    private static ImageIcon loadIcon() {
        URL inJar = Gui.class.getResource("/icon.png");
        File file = new File(System.getProperty("app.root", "."), "icon.png");
        return inJar != null ? new ImageIcon(inJar) : file.exists() ? new ImageIcon(file.getPath()) : null;
    }

    private Component sidebar() {
        DefaultListModel<String> titles = new DefaultListModel<>();
        for (Screen s : SCREENS) titles.addElement(s.title());
        JList<String> list = new JList<>(titles);
        list.setSelectionMode(ListSelectionModel.SINGLE_SELECTION);
        list.setSelectedIndex(0);
        list.setFont(BODY);
        list.setFixedCellHeight(36);
        list.setBackground(SURFACE);
        list.setForeground(TEXT);
        list.setSelectionBackground(PRIMARY);
        list.setSelectionForeground(ON_PRIMARY);
        list.setCellRenderer((l, value, i, on, focus) -> {
            JLabel cell = new JLabel(value);
            cell.setOpaque(true);
            cell.setFont(BODY);
            cell.setBorder(BorderFactory.createEmptyBorder(0, 16, 0, 8));
            cell.setBackground(on ? PRIMARY : SURFACE);
            cell.setForeground(on ? ON_PRIMARY : TEXT);
            return cell;
        });
        list.addListSelectionListener(e -> { if (list.getSelectedIndex() >= 0) cards.show(body, SCREENS.get(list.getSelectedIndex()).id()); });
        JLabel title = new JLabel(Main.NAME);
        title.setFont(HEAD.deriveFont(16f));
        title.setForeground(TEXT);
        title.setBorder(BorderFactory.createEmptyBorder(16, 16, 14, 8));
        JPanel side = new JPanel(new BorderLayout());
        side.setBackground(SURFACE);
        side.setPreferredSize(new Dimension(SIDE, HEIGHT));
        side.setBorder(BorderFactory.createMatteBorder(0, 0, 0, 1, LINE));
        side.add(title, BorderLayout.NORTH);
        side.add(list);
        return side;
    }

    private JPanel screen(Screen s) {
        Map<String, Field> fields = new HashMap<>();
        List<Control> order = new ArrayList<>();
        JPanel panel = new JPanel(null);
        panel.setBackground(BG);
        for (Control c : s.controls()) if (!c.type().equals("panel")) { panel.add(create(c, fields)); order.add(c); }
        for (Control c : s.controls()) if (c.type().equals("panel")) { panel.add(create(c, fields)); order.add(c); } // panels sit behind everything else
        panel.setLayout(new Placed(order));
        return panel;
    }

    private JComponent create(Control c, Map<String, Field> fields) {
        JComponent node;
        switch (c.type()) {
            case "heading", "label" -> {
                node = new JLabel(c.text());
                node.setFont(c.type().equals("heading") ? HEAD : BODY);
                node.setForeground(c.type().equals("heading") ? TEXT : MUTED);
            }
            case "input" -> {
                JTextField f = new JTextField(c.value());
                f.setFont(BODY);
                f.setMargin(new Insets(2, 8, 2, 8));
                fields.put(c.name(), new Field(f::getText, f::setText));
                node = field(f, true);
            }
            case "area" -> {
                JTextArea t = new JTextArea(c.value());
                t.setFont(MONO);
                fields.put(c.name(), new Field(t::getText, v -> { t.setText(v); t.setCaretPosition(0); }));
                field(t, false).setBorder(BorderFactory.createEmptyBorder(8, 10, 8, 10));
                node = new JScrollPane(t);
                node.setBorder(BorderFactory.createLineBorder(LINE));
            }
            case "select" -> {
                JComboBox<String> box = new JComboBox<>(c.options());
                box.setFont(BODY);
                fields.put(c.name(), new Field(() -> String.valueOf(box.getSelectedItem()), box::setSelectedItem));
                node = field(box, false);
            }
            case "check" -> {
                JCheckBox k = new JCheckBox(c.text());
                k.setFont(BODY);
                k.setOpaque(false);
                k.setForeground(TEXT);
                fields.put(c.name(), new Field(() -> k.isSelected() ? "yes" : "no", v -> k.setSelected(v.equals("yes"))));
                node = k;
            }
            case "button" -> {
                JButton b = new JButton(c.text());
                boolean main = c.value().equals("brand");
                b.setFont(main ? BODY.deriveFont(Font.BOLD) : BODY);
                b.setBackground(main ? PRIMARY : SURFACE);
                b.setForeground(main ? ON_PRIMARY : TEXT);
                b.setBorder(BorderFactory.createLineBorder(main ? PRIMARY : LINE));
                b.setFocusPainted(false);
                b.addActionListener(e -> act(c, fields));
                node = b;
            }
            case "picture" -> node = new JLabel(icon == null ? null : new ImageIcon(icon.getImage().getScaledInstance(Math.min(c.w(), c.h()), Math.min(c.w(), c.h()), Image.SCALE_SMOOTH)));
            default -> {
                node = new JPanel();
                node.setBackground(c.type().equals("line") ? LINE : SURFACE);
                if (c.type().equals("panel")) node.setBorder(BorderFactory.createLineBorder(LINE));
            }
        }
        return node;
    }

    private static JComponent field(JComponent f, boolean border) {
        f.setBackground(SURFACE);
        f.setForeground(TEXT);
        if (f instanceof javax.swing.text.JTextComponent t) { t.setCaretColor(TEXT); t.setSelectionColor(PRIMARY); t.setSelectedTextColor(ON_PRIMARY); }
        if (border) f.setBorder(BorderFactory.createCompoundBorder(BorderFactory.createLineBorder(LINE), BorderFactory.createEmptyBorder(0, 9, 0, 9)));
        return f;
    }

    /** Runs what a button is bound to: run:ability, open:field, save:field, goto:screen... */
    private void act(Control c, Map<String, Field> fields) {
        Field target = fields.get(c.arg());
        try {
            switch (c.action()) {
@@if cmds
                case "run" -> {
                    Map<String, String> args = new HashMap<>();
                    fields.forEach((name, f) -> { if (!name.equals("output")) args.put(name, f.get().get()); });
                    Consumer<String> show = fields.containsKey("output") ? fields.get("output").set() : text -> JOptionPane.showMessageDialog(frame, text, Main.NAME, JOptionPane.PLAIN_MESSAGE);
                    if (fields.containsKey("output")) show.accept("Working...");
                    Thread work = new Thread(() -> { // keeps the window responsive during slow jobs
                        String text;
                        try { text = Core.run(c.arg(), args); } catch (Exception e) { text = "Error: " + e.getMessage(); }
                        String result = text;
                        SwingUtilities.invokeLater(() -> show.accept(result));
                    });
                    work.setDaemon(true);
                    work.start();
                }
@@end
                case "open" -> { Path p = choose(false); if (p != null && target != null) target.set().accept(Files.readString(p)); }
                case "save" -> { Path p = choose(true); if (p != null && target != null) Files.writeString(p, target.get().get()); }
                case "copy" -> { if (target != null) Toolkit.getDefaultToolkit().getSystemClipboard().setContents(new StringSelection(target.get().get()), null); }
                case "clear" -> fields.values().forEach(f -> f.set().accept(""));
                case "goto" -> cards.show(body, c.arg());
                case "about" -> JOptionPane.showMessageDialog(frame, Main.NAME + " " + Main.VERSION + "\n" + Main.AUTHOR, Main.NAME, JOptionPane.INFORMATION_MESSAGE, null);
                case "quit" -> frame.dispose();
                default -> { }
            }
        } catch (IOException e) {
            JOptionPane.showMessageDialog(frame, e.getMessage(), Main.NAME, JOptionPane.ERROR_MESSAGE);
        }
    }

    private Path choose(boolean save) {
        JFileChooser f = new JFileChooser();
        int answer = save ? f.showSaveDialog(frame) : f.showOpenDialog(frame);
        return answer == JFileChooser.APPROVE_OPTION ? f.getSelectedFile().toPath() : null;
    }

    /** Moves every control to its designed position. */
    private record Placed(List<Control> controls) implements LayoutManager {
        @Override public void layoutContainer(Container box) {
            for (int i = 0; i < controls.size(); i++) {
                Control c = controls.get(i);
                int w = c.growW() ? Math.max(40, box.getWidth() - (WIDTH - SIDE - c.w())) : c.w(), h = c.growH() ? Math.max(40, box.getHeight() - (HEIGHT - c.h())) : c.h();
                box.getComponent(i).setBounds(c.x(), c.y(), w, h);
            }
        }
        @Override public Dimension preferredLayoutSize(Container box) { return new Dimension(WIDTH - SIDE, HEIGHT); }
        @Override public Dimension minimumLayoutSize(Container box) { return new Dimension(320, 240); }
        @Override public void addLayoutComponent(String name, Component c) { }
        @Override public void removeLayoutComponent(Component c) { }
    }
}
