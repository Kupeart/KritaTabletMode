/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_BRUSH_EDITOR_H
#define TM_BRUSH_EDITOR_H

#include <QHash>
#include <QPair>
#include <QPointer>
#include <QSize>
#include <QStringList>
#include <QTimer>

#include <functional>

#include <kis_types.h>
#include <kis_paintop_preset.h>

#include "TmTheme.h"

class QLayout;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

/// The brush editor (port of brusheditor.py), in the style of Procreate's Brush Studio: categories on the
/// side, big sliders in the middle and Krita's own scratchpad (borrowed from Krita's brush editor) as the test
/// pad. The sliders change the current brush at once, through the preset XML (the same text edits as the
/// Python version). Only the settings the brush has are shown.
namespace Tm {

class Controller;
class BrushEditor;

/// kind: size (the brush size) | viewop (opacity) | param (a preset setting) | bool | bool01 | bd (an
/// attribute of <Brush>) | bdbool | mg (an attribute of <MaskGenerator>) | fade (hfade + vfade) | angle
/// (<Brush angle>, radians) | choice | global (our all-brushes pressure switches)
struct BrushSpec {
    QString cat, label, kind, key;
    int lo = 0, hi = 0;
    qreal mul = 1;               ///< stored value * mul = shown value
    QString unit;
};
const QList<BrushSpec> &brushSpecs();
const BrushSpec *brushSpec(const QString &label, const QString &notCat = QString());
QStringList brushCategories();
QStringList brushBlends();

// reading and writing the preset XML
QString getParam(const QString &xml, const QString &name, bool *found = nullptr);
QString setParam(const QString &xml, const QString &name, const QString &value);
QString getAttr(const QString &xml, const QString &tag, const QString &attr, bool *found = nullptr);
QString setAttr(const QString &xml, const QString &tag, const QString &attr, const QString &value);
/// ("shape", "circle" | "rect" ...) for a drawn tip, ("file", filename) for a picture tip, or two empty strings.
QPair<QString, QString> currentTip(const QString &xml);
/// The brush with another tip: a drawn shape (circle / rect) or a tip picture file.
QString setTip(const QString &xml, const QString &kind, const QString &value, const QString &ttype = QString());
QString fmtNumber(qreal v);           ///< like Python's _fmt: no trailing zeros
QString presetXml(KisPaintOpPresetSP preset);
void presetFromXml(KisPaintOpPresetSP preset, const QString &xml);

/// The brush tip: two drawn shapes and every tip picture Krita has, in a scrolling grid.
class TipPicker : public QWidget
{
    Q_OBJECT
public:
    explicit TipPicker(BrushEditor *editor);
    void sync(const QString &xml);
private:
    void add(int i, const QIcon &icon, const QString &tip, const QPair<QString, QString> &key,
             std::function<void()> fn);
    void fill();
    BrushEditor *m_ed;
    QScrollArea *m_area;
    QGridLayout *m_grid;
    QList<QPair<QPair<QString, QString>, QToolButton *>> m_btns;
    int m_side;
};

class BrushEditor : public Panel
{
    Q_OBJECT
public:
    BrushEditor(Controller *c, QWidget *parent = nullptr);
    /// The current preset and its XML (false when there is no picture / preset).
    bool currentXml(KisPaintOpPresetSP *preset, QString *xml) const;
    /// The shown value of one spec; false when this brush does not have it. Choices go through readChoice.
    bool read(const BrushSpec &spec, const QString &xml, qreal *out) const;
    QString readChoice(const BrushSpec &spec, const QString &xml, bool *found = nullptr) const;
    void write(const BrushSpec &spec, qreal shown);
    void writeChoice(const BrushSpec &spec, const QString &value);
    void queue(const BrushSpec &spec, qreal v);
    void applyPending();
    QStringList categoriesWithSettings(const QString &xml) const;
    void showCategory(const QString &cat);
    void build();
    void pickTip(const QString &kind, const QString &value, const QString &ttype = QString());
    void reset();
    void save();
    void openKrita();
    void previewStroke();
    void clearPad();
    void openEditor();
    void cancel();
    void closeEditor();
    bool hasPad() const { return m_pad; }

    QString cat;
    QHash<QString, QWidget *> controls;
    QLabel *title;

protected:
    void hideEvent(QHideEvent *e) override;

private:
    void writeXml(const QString &xml);
    void nextChoice(const BrushSpec &spec, QToolButton *w);
    void watchPreset();
    QWidget *kritaEditor() const;
    QWidget *findPad();
    void borrowPad();
    void returnPad();

    Controller *c;
    QHBoxLayout *m_head;
    QVBoxLayout *m_sl;
    QWidget *m_sliders;
    QScrollArea *m_area;
    QHash<QString, QToolButton *> m_catBtns;
    QVBoxLayout *m_padBox;
    QLabel *m_noPad;
    TipPicker *m_tips = nullptr;
    QHash<QString, QPair<BrushSpec, qreal>> m_pending;
    QTimer m_applyTimer;
    QTimer m_watch;
    QString m_presetName;
    bool m_presetNameSet = false;
    QString m_orig;                  ///< what Cancel goes back to: the brush as it was when shown
    bool m_origSet = false;
    QPointer<QWidget> m_pad;
    QPointer<QWidget> m_padParent;
    QPointer<QLayout> m_padLayout;
    int m_padIndex = -1;
    int m_padRow = 0, m_padCol = 0, m_padRowSpan = 1, m_padColSpan = 1;
    QSize m_padMin, m_padMax;
};

}

#endif
