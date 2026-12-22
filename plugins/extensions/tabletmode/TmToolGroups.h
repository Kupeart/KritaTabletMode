/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TOOL_GROUPS_H
#define TM_TOOL_GROUPS_H

#include <QPair>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QToolButton>

#include "TmTheme.h"

class QVBoxLayout;

/// The tool column: one button per family of tools. Tap = use the tool it shows (again = its options), hold or
/// slide = the family fans out. Which tool sits where can be changed in Settings > Tool groups
/// (port of toolgroups.py).
namespace Tm {

class Controller;
class ToolPanel;

struct ToolFamily {
    QString key, name, defaultTool;
    QStringList tools;
};
/// every tool the column knows, in order, with its name
const QList<QPair<QString, QString>> &toolNames();
QString toolName(const QString &tool);
extern const QStringList PSEUDO_TOOLS;      ///< tm:smudge, tm:eraser: the brush tool with a smudge brush / eraser
const QList<ToolFamily> &toolFamilies();
extern const QStringList ALONE_TOOLS;

QString placeOf(const QString &tool);       ///< a family key, "alone" or "hidden"
void setPlace(const QString &tool, const QString &where);
QString defaultOf(const QString &key);
void setDefault(const QString &key, const QString &tool);
void resetToolGroups();
struct ToolColumn {
    QString key, name;
    QStringList tools;
};
QList<ToolColumn> toolColumns();

class GroupButton : public QToolButton
{
    Q_OBJECT
public:
    GroupButton(ToolPanel *column, const QString &key, const QString &name, const QStringList &tools, int size);
    void showTool(const QString &tool);
    QString key, name, tool;
    QStringList tools;
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    void fan();
    ToolPanel *m_column;
    bool m_hasDown = false;
    QPoint m_down;
    bool m_fanned = false;
    QTimer m_hold;
};

/// The tools of one family, next to its button.
class ToolFan : public Panel
{
    Q_OBJECT
public:
    ToolFan(ToolPanel *column, QWidget *parent);
    void openFor(GroupButton *button);
    QString toolAt(const QPoint &gpos) const;
    void hover(const QPoint &gpos);
    QPointer<GroupButton> button;
protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
private:
    struct Row {
        QString tool;
        int top, bottom;
    };
    ToolPanel *m_column;
    QList<Row> m_rows;
    QString m_hot;
    int m_rowH;
};

class ToolPanel : public Panel
{
    Q_OBJECT
public:
    ToolPanel(Controller *c, QWidget *parent = nullptr);
    void build();
    int fullHeight() const;
    void fit(int avail);
    GroupButton *buttonFor(const QString &tool) const;
    void openFan(GroupButton *button);
    void tapped(GroupButton *button);
    void pick(const QString &tool);
    void sync(const QString &tool);
    QList<GroupButton *> groups;
    QPointer<ToolFan> fan;
    QString current;
Q_SIGNALS:
    void toolPicked(const QString &tool);
protected:
    void hideEvent(QHideEvent *e) override;
private:
    void remember(GroupButton *button, const QString &tool);
    Controller *c;
    QVBoxLayout *m_lay;
    int m_size;
};

}

#endif
