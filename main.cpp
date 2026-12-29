//
// QtRadioConfig — main.cpp
// Author : Sylvain Deguire (VA2OPS)
// LiaisonOS Radio Configuration, native. Settings come from the command line.
//
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include "MainWindow.h"
#include "Theme.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("QtRadioConfig"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("LiaisonOS Radio Configuration"));
    parser.addHelpOption();
    QCommandLineOption touchOpt(QStringLiteral("touch"), QStringLiteral("Larger controls for a touch screen: on|off"),
                                QStringLiteral("on|off"), QStringLiteral("off"));
    QCommandLineOption sysOpt(QStringLiteral("radios-dir"), QStringLiteral("System radios folder"),
                              QStringLiteral("dir"), QStringLiteral("/opt/liaisonos/conf/radios.d"));
    QCommandLineOption usrOpt(QStringLiteral("user-radios-dir"), QStringLiteral("The operator's radios folder"),
                              QStringLiteral("dir"), QDir::homePath() + QStringLiteral("/.config/liaisonos/radios.d"));
    parser.addOption(touchOpt); parser.addOption(sysOpt); parser.addOption(usrOpt);
    parser.process(app);
    const QString touchValue = parser.value(touchOpt).trimmed().toLower();
    const bool touch = touchValue == QLatin1String("on") || touchValue == QLatin1String("true")
                    || touchValue == QLatin1String("1") || touchValue == QLatin1String("yes");

    const QString base = QStringLiteral(
        "QWidget{background:#1e1e1e;color:#e0e0e0;font-size:%1px;}"
        "QGroupBox{border:1px solid #444;border-radius:6px;margin-top:12px;padding:10px;}"
        "QGroupBox::title{subcontrol-origin:margin;left:8px;padding:0 4px;color:#ffa500;}"
        "QLineEdit,QPlainTextEdit,QComboBox{background:#2d2d2d;color:#e0e0e0;border:1px solid #888;"
        "border-radius:4px;padding:%2px 8px;}"
        "QLineEdit:focus,QPlainTextEdit:focus,QComboBox:focus{border:1px solid #ffa500;}"
        "QLineEdit:disabled,QComboBox:disabled{color:#777;border:1px solid #555;}"
        "QComboBox QAbstractItemView{background:#2d2d2d;color:#e0e0e0;border:1px solid #888;"
        "selection-background-color:#4a2a00;selection-color:#ffffff;outline:0;}"
        "QComboBox QAbstractItemView::item{padding:%2px 8px;min-height:%3px;}"
        "QCheckBox::indicator{width:%4px;height:%4px;border:1px solid #888;border-radius:4px;background:#2d2d2d;}"
        "QCheckBox::indicator:checked{background:#ffa500;border:1px solid #ffa500;}"
        "QPushButton{background:#ffa500;color:#1a1a1a;border:none;border-radius:4px;padding:%2px 18px;font-weight:bold;}"
        "QPushButton:hover{background:#ffb733;}"
        "QPushButton:disabled{background:#4a2a00;color:#888;}"
        "QPushButton#secondary{background:#3a3a3a;color:#e0e0e0;border:1px solid #666;}"
        "QPushButton#danger{background:#5a1e1e;color:#ffd7d7;border:1px solid #a33;}"
        "QPushButton#flat{background:transparent;color:#e0e0e0;padding:2px;}"
        "QPushButton#pencil{background:#3a3a3a;color:#ffa500;border:1px solid #666;padding:0px;font-size:%5px;font-weight:normal;}"
        "QPushButton#pencil:hover{border:1px solid #ffa500;}"
        "QGroupBox::indicator{width:%4px;height:%4px;border:1px solid #888;border-radius:4px;background:#2d2d2d;}"
        "QGroupBox::indicator:checked{background:#ffa500;border:1px solid #ffa500;}"
        "QSpinBox{background:#2d2d2d;color:#e0e0e0;border:1px solid #888;border-radius:4px;padding:%2px 8px;}"
        "QSpinBox:focus{border:1px solid #ffa500;}"
        // a setting changed since the form opened: framed in orange until saved
        "QLineEdit[changed=\"true\"],QPlainTextEdit[changed=\"true\"],QComboBox[changed=\"true\"],QSpinBox[changed=\"true\"]"
        "{border:3px solid #ffa500;background:#2d2d2d;color:#ffa500;}"
        "QCheckBox[changed=\"true\"]{color:#ffa500;font-weight:bold;}"
        "QGroupBox[changed=\"true\"]{border:3px solid #ffa500;}"
        "QScrollArea{border:none;}"
        "QTableWidget{background:#232323;border:1px solid #444;border-radius:6px;}"
        "QHeaderView::section{background:#2a2a2a;color:#b8b8b8;border:none;padding:6px;}")
        .arg(touch ? 16 : 13).arg(touch ? 10 : 6).arg(touch ? 34 : 22).arg(touch ? 26 : 18).arg(touch ? 18 : 15);
    app.setStyleSheet(rcTheme::themed(base));

    MainWindow w(parser.value(sysOpt), parser.value(usrOpt));
    w.show();
    return app.exec();
}
