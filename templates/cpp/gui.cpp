// gui.cpp - desktop window built with Qt 6.
//
// Every control sits at the position chosen in the designer; controls that stretch keep
// their distance to the right or bottom edge.
@@if cmds
#include "core.hpp"
@@else
#include "util.hpp"
@@end

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <thread>

namespace {
constexpr int WIDTH = @@{win.w}, HEIGHT = @@{win.h}, SIDE = @@{win.side};

struct Control { QString type, name, text, value, action, arg; int x, y, w, h; bool grow_w, grow_h; QStringList options; };
struct Screen { QString id, title; std::vector<Control> controls; };

const std::vector<Screen> &screens() {
    static const std::vector<Screen> all = {
@@for p in pages
        {"@@{p.slug}", "@@{p.title|json}", {
@@for b in p.blocks
            {"@@{b.type}", "@@{b.name}", "@@{b.title|json}", "@@{b.init|json}", "@@{b.action}", "@@{b.arg}", @@{b.x}, @@{b.y}, @@{b.w}, @@{b.h}, @@{?b.gw:true}@@{?!b.gw:false}, @@{?b.gh:true}@@{?!b.gh:false}, {@@{b.option_list}}},
@@end
        }},
@@end
    };
    return all;
}

const char *const STYLE = R"(
QWidget { background: @@{brand.bg}; color: @@{brand.fg}; font-family: "@@{brand.font_body|json}"; font-size: 14px; }
QLabel { background: transparent; }
#heading { font-family: "@@{brand.font_head|json}"; font-size: 24px; font-weight: bold; }
#hint { color: @@{brand.muted}; }
#side, #side QListWidget { background: @@{brand.surface}; border: 0; }
#side { border-right: 1px solid @@{brand.line}; }
#title { font-size: 17px; font-weight: bold; padding: 16px; }
QListWidget::item { padding: 9px 14px; }
QListWidget::item:selected { background: @@{brand.primary}; color: @@{brand.on_primary}; }
QLineEdit, QPlainTextEdit, QComboBox { background: @@{brand.surface}; border: 1px solid @@{brand.line}; border-radius: 6px; padding: 0 9px; selection-background-color: @@{brand.primary}; }
QPlainTextEdit { font-family: monospace; font-size: 13px; padding: 6px; }
QLineEdit:focus, QPlainTextEdit:focus { border-color: @@{brand.primary}; }
QPushButton { background: @@{brand.surface}; border: 1px solid @@{brand.line}; border-radius: 6px; }
QPushButton:hover { border-color: @@{brand.primary}; }
QPushButton[brand="true"] { background: @@{brand.primary}; color: @@{brand.on_primary}; border: 0; font-weight: bold; }
#line { background: @@{brand.line}; }
#panel { background: @@{brand.surface}; border: 1px solid @@{brand.line}; border-radius: 6px; }
)";

/// Reads and writes one field, whatever control it is.
struct Input { std::function<QString()> get; std::function<void(const QString &)> set; };

class Page : public QWidget {
public:
    Page(const Screen &s, std::function<void(const QString &)> go) : controls(s.controls), open_screen(std::move(go)) {
        std::stable_partition(controls.begin(), controls.end(), [](const Control &c) { return c.type == "panel"; });     // panels sit behind
        for (const auto &c : controls) widgets.push_back(create(c));
    }

protected:
    void resizeEvent(QResizeEvent *) override {
        for (std::size_t i = 0; i < controls.size(); i++) {
            const Control &c = controls[i];
            const int w = c.grow_w ? std::max(40, width() - (WIDTH - SIDE - c.w)) : c.w, h = c.grow_h ? std::max(40, height() - (HEIGHT - c.h)) : c.h;
            widgets[i]->setGeometry(c.x, c.y, w, h);
        }
    }

private:
    std::vector<Control> controls;
    std::vector<QWidget *> widgets;
    std::map<QString, Input> fields;
    std::function<void(const QString &)> open_screen;

    QWidget *create(const Control &c) {
        if (c.type == "heading" || c.type == "label") {
            auto *w = new QLabel(c.text, this);
            w->setObjectName(c.type == "heading" ? "heading" : "hint");
            return w;
        }
        if (c.type == "input") {
            auto *w = new QLineEdit(c.value, this);
            fields[c.name] = {[w] { return w->text(); }, [w](const QString &s) { w->setText(s); }};
            return w;
        }
        if (c.type == "area") {
            auto *w = new QPlainTextEdit(c.value, this);
            w->setLineWrapMode(QPlainTextEdit::NoWrap);
            fields[c.name] = {[w] { return w->toPlainText(); }, [w](const QString &s) { w->setPlainText(s); }};
            return w;
        }
        if (c.type == "select") {
            auto *w = new QComboBox(this);
            w->addItems(c.options);
            fields[c.name] = {[w] { return w->currentText(); }, [w](const QString &s) { w->setCurrentText(s); }};
            return w;
        }
        if (c.type == "check") {
            auto *w = new QCheckBox(c.text, this);
            fields[c.name] = {[w] { return QString(w->isChecked() ? "yes" : "no"); }, [w](const QString &s) { w->setChecked(s == "yes"); }};
            return w;
        }
        if (c.type == "button") {
            auto *w = new QPushButton(c.text, this);
            w->setProperty("brand", c.value == "brand");
            QObject::connect(w, &QPushButton::clicked, this, [this, action = c.action, arg = c.arg] { act(action, arg); });
            return w;
        }
        if (c.type == "picture") {
            auto *w = new QLabel(this);
            w->setPixmap(QPixmap(QString::fromStdString(env("APP_ROOT", ".") + "/icon.png")).scaled(c.w, c.h, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            return w;
        }
        auto *w = new QFrame(this);
        w->setObjectName(c.type == "line" ? "line" : "panel");
        return w;
    }
    /// Runs what a button is bound to: run:ability, open:field, save:field, goto:screen...
    void act(const QString &action, const QString &arg) {
        const auto target = fields.find(arg);
        const bool known = target != fields.end();
        if (action == "open") {
            QFile f(QFileDialog::getOpenFileName(this));
            if (known && f.open(QIODevice::ReadOnly)) target->second.set(QString::fromUtf8(f.readAll()));
        } else if (action == "save") {
            QFile f(QFileDialog::getSaveFileName(this));
            if (known && !f.fileName().isEmpty() && (!f.open(QIODevice::WriteOnly) || f.write(target->second.get().toUtf8()) < 0)) QMessageBox::warning(this, APP_NAME, f.errorString());
        } else if (action == "copy") { if (known) QApplication::clipboard()->setText(target->second.get()); }
        else if (action == "clear") { for (auto &f : fields) f.second.set(""); }
        else if (action == "goto") open_screen(arg);
        else if (action == "about") QMessageBox::information(this, APP_NAME, QString(APP_NAME) + " " + APP_VERSION + "\n" + APP_AUTHOR);
        else if (action == "quit") QApplication::quit();
@@if cmds
        else if (action == "run") {
            Args args;
            for (const auto &[name, f] : fields) if (name != "output") args[name.toStdString()] = f.get().toStdString();
            const auto show = [this](const QString &s) { const auto out = fields.find("output"); if (out != fields.end()) out->second.set(s); else QMessageBox::information(this, APP_NAME, s); };
            if (fields.count("output")) show("Working...");
            std::thread([this, show, args, id = arg.toStdString()] {                 // keeps the window responsive during slow jobs
                QString text;
                try { text = QString::fromStdString(run(id, args)); } catch (const std::exception &e) { text = QString("Error: ") + e.what(); }
                QMetaObject::invokeMethod(this, [show, text] { show(text); }, Qt::QueuedConnection);
            }).detach();
        }
@@end
    }
};
} // namespace

int gui(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName(APP_NAME);
    QApplication::setWindowIcon(QIcon(QString::fromStdString(env("APP_ROOT", ".") + "/icon.png")));
    app.setStyleSheet(STYLE);
    QWidget window;
    window.setWindowTitle(APP_NAME);
    window.setMinimumSize(520, 360);
    auto *row = new QHBoxLayout(&window);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto *stack = new QStackedWidget;
    auto *list = new QListWidget;
    for (const auto &s : screens()) {
        stack->addWidget(new Page(s, [list](const QString &id) { for (int i = 0; i < list->count(); i++) if (screens()[static_cast<std::size_t>(i)].id == id) list->setCurrentRow(i); }));
        list->addItem(s.title);
    }
    QObject::connect(list, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    if (SIDE > 0) {
        auto *side = new QFrame;
        side->setObjectName("side");
        side->setFixedWidth(SIDE);
        auto *column = new QVBoxLayout(side);
        column->setContentsMargins(0, 0, 0, 0);
        auto *title = new QLabel(APP_NAME);
        title->setObjectName("title");
        title->setWordWrap(true);
        column->addWidget(title);
        column->addWidget(list);
        row->addWidget(side);
    }
    row->addWidget(stack);
    list->setCurrentRow(0);
    window.resize(WIDTH, HEIGHT);
    window.show();
    return QApplication::exec();
}
