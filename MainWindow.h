#pragma once
//
// QtRadioConfig — MainWindow.h
// Author : Sylvain Deguire (VA2OPS)
// "My radios" with their live state and their enable switch, and "Add a radio"
// (brand and model drop-downs). Plugging or unplugging a device shows at once.
//
#include <QWidget>
#include <QPointer>
#include "RadioStore.h"
#include "DeviceProbe.h"
#include "RigBind.h"

class QComboBox;
class QPushButton;
class QTableWidget;
class QLabel;
class QFrame;
class RadioEditor;

class MainWindow : public QWidget {
    Q_OBJECT
public:
    MainWindow(const QString &systemDir, const QString &userDir, QWidget *parent = nullptr);

private slots:
    void onDevicesChanged();
    void onBrandChanged();
    void onOpenCatalog();
    void onBindFinished(bool ok, const QString &message);

private:
    void refresh(bool resort);
    void fillCatalog();
    void openEditor(const QString &file, bool highlightDevice);
    void openEditorFor(const Radio &r, bool highlightDevice);
    void toggleEnabled(const QString &file, bool on);
    void notice(const QString &text, bool problem = true);

    RadioStore  m_store;
    DeviceProbe m_probe;
    RigBind     m_bind;

    QStringList m_order;                    // rows keep their place while devices come and go
    QMap<QString, QList<Radio>> m_catalog;  // brand -> factory models

    QFrame       *m_noticeBox;
    QLabel       *m_noticeText;
    QComboBox    *m_brand, *m_model;
    QPushButton  *m_open;
    QTableWidget *m_table;
    QPointer<RadioEditor> m_editor;
};
