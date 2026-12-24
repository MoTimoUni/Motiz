#include "ToolState.h"

#include <QSettings>
#include <cmath>

QSizeF NewPageSettings::sizePt() const
{
    QSizeF mm = customMm;
    if (paper >= 0 && paper < paperSizes().size())
        mm = QSizeF(paperSizes()[paper].wMm, paperSizes()[paper].hMm);
    if (landscape)
        mm.transpose();
    return mm * kMm;
}

static QVector<PenPreset> defaultPens()
{
    return {
        {PenKind::Ballpoint, QColor(0x14, 0x14, 0x18), 1.3},
        {PenKind::Fountain, QColor(0x12, 0x3C, 0x9C), 1.7},
        {PenKind::Ballpoint, QColor(0xD0, 0x22, 0x2B), 1.3},
        {PenKind::Ballpoint, QColor(0x1B, 0x87, 0x4B), 1.3},
        {PenKind::Calligraphy, QColor(0x3A, 0x1D, 0x6E), 4.0},
        {PenKind::Pencil, QColor(0x3C, 0x3C, 0x40), 1.8},
        {PenKind::Highlighter, QColor(0xFF, 0xE2, 0x3D), 14.0, 0.75},
        {PenKind::Highlighter, QColor(0x7D, 0xE8, 0x8A), 14.0, 0.75},
    };
}

ToolState::ToolState(QObject *parent) : QObject(parent) { load(); }

void ToolState::setTool(Tool t)
{
    if (t == m_tool)
        return;
    m_previous = m_tool;
    m_tool = t;
    emit toolChanged();
}

void ToolState::selectPen(int i)
{
    if (i < 0 || i >= m_pens.size())
        return;
    m_pen = i;
    setTool(Tool::Pen);
    changed();
}

void ToolState::updatePen(int i, const PenPreset &p)
{
    if (i < 0 || i >= m_pens.size() || m_pens[i] == p)
        return;
    m_pens[i] = p;
    changed();
}

void ToolState::addPen(const PenPreset &p)
{
    m_pens << p;
    selectPen(m_pens.size() - 1);
}

void ToolState::removePen(int i)
{
    if (m_pens.size() <= 1 || i < 0 || i >= m_pens.size())
        return;
    m_pens.removeAt(i);
    if (m_pen >= m_pens.size() || m_pen > i)
        m_pen = std::max(0, m_pen - 1);
    changed();
}

void ToolState::movePen(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_pens.size() || to >= m_pens.size())
        return;
    m_pens.move(from, to);
    if (m_pen == from)
        m_pen = to;
    else if (from < m_pen && to >= m_pen)
        --m_pen;
    else if (from > m_pen && to <= m_pen)
        ++m_pen;
    changed();
}

double ToolState::mapPressure(double p) const
{
    return std::pow(std::clamp(p, 0.0, 1.0), pressureGamma);
}

void ToolState::load()
{
    QSettings s;
    const int n = s.beginReadArray("pens");
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        PenPreset p;
        p.kind = PenKind(std::clamp(s.value("kind").toInt(), 0, int(PenKind::Count) - 1));
        p.color = QColor(s.value("color", "#141418").toString());
        p.width = std::clamp(s.value("width", 1.4).toDouble(), 0.1, 80.0);
        p.opacity = std::clamp(s.value("opacity", 1).toDouble(), 0.05, 1.0);
        p.dash = LineDash(std::clamp(s.value("dash").toInt(), 0, int(LineDash::Count) - 1));
        p.nibAngle = s.value("nib", 40).toDouble();
        m_pens << p;
    }
    s.endArray();
    if (m_pens.isEmpty())
        m_pens = defaultPens();
    s.beginGroup("tools");
    m_pen = std::clamp<int>(s.value("pen").toInt(), 0, m_pens.size() - 1);
    eraseWhole = s.value("eraseWhole", eraseWhole).toBool();
    eraserSize = s.value("eraserSize", eraserSize).toDouble();
    selectRect = s.value("selectRect", selectRect).toBool();
    shape = ShapeKind(std::clamp(s.value("shape", int(shape)).toInt(), 0, int(ShapeKind::Count) - 1));
    shapeColor = QColor(s.value("shapeColor", shapeColor.name(QColor::HexArgb)).toString());
    shapeFill = QColor(s.value("shapeFill", shapeFill.name(QColor::HexArgb)).toString());
    shapeWidth = s.value("shapeWidth", shapeWidth).toDouble();
    shapeDash = LineDash(std::clamp(s.value("shapeDash").toInt(), 0, int(LineDash::Count) - 1));
    textColor = QColor(s.value("textColor", textColor.name()).toString());
    textSize = s.value("textSize", textSize).toDouble();
    textFamily = s.value("textFamily", textFamily).toString();
    textBold = s.value("textBold").toBool();
    textItalic = s.value("textItalic").toBool();
    markKind = MarkKind(std::clamp(s.value("markKind").toInt(), 0, 3));
    markColor = QColor(s.value("markColor", markColor.name()).toString());
    markCopyOnly = s.value("markCopyOnly").toBool();
    smoothing = s.value("smoothing", smoothing).toDouble();
    pressureGamma = s.value("pressureGamma", pressureGamma).toDouble();
    fingerDraws = s.value("fingerDraws").toBool();
    twoFingerPan = s.value("twoFingerPan").toBool();
    holdToShape = s.value("holdToShape", holdToShape).toBool();
    snap = s.value("snap", snap).toBool();
    barrelTool = Tool(std::clamp(s.value("barrelTool", int(barrelTool)).toInt(), 0, int(Tool::Count) - 1));
    newPage.paper = std::clamp<int>(s.value("paper", 0).toInt(), -2, paperSizes().size() - 1);
    newPage.customMm = s.value("customMm", newPage.customMm).toSizeF();
    newPage.landscape = s.value("landscape").toBool();
    newPage.tpl = Template::fromJson(s.value("template", Template{Template::Grid}.toJson()).toByteArray());
    s.endGroup();
}

void ToolState::save()
{
    QSettings s;
    s.beginWriteArray("pens", m_pens.size());
    for (int i = 0; i < m_pens.size(); ++i) {
        s.setArrayIndex(i);
        const PenPreset &p = m_pens[i];
        s.setValue("kind", int(p.kind));
        s.setValue("color", p.color.name());
        s.setValue("width", p.width);
        s.setValue("opacity", p.opacity);
        s.setValue("dash", int(p.dash));
        s.setValue("nib", p.nibAngle);
    }
    s.endArray();
    s.beginGroup("tools");
    s.setValue("pen", m_pen);
    s.setValue("eraseWhole", eraseWhole);
    s.setValue("eraserSize", eraserSize);
    s.setValue("selectRect", selectRect);
    s.setValue("shape", int(shape));
    s.setValue("shapeColor", shapeColor.name(QColor::HexArgb));
    s.setValue("shapeFill", shapeFill.name(QColor::HexArgb));
    s.setValue("shapeWidth", shapeWidth);
    s.setValue("shapeDash", int(shapeDash));
    s.setValue("textColor", textColor.name());
    s.setValue("textSize", textSize);
    s.setValue("textFamily", textFamily);
    s.setValue("textBold", textBold);
    s.setValue("textItalic", textItalic);
    s.setValue("markKind", int(markKind));
    s.setValue("markColor", markColor.name());
    s.setValue("markCopyOnly", markCopyOnly);
    s.setValue("smoothing", smoothing);
    s.setValue("pressureGamma", pressureGamma);
    s.setValue("fingerDraws", fingerDraws);
    s.setValue("twoFingerPan", twoFingerPan);
    s.setValue("holdToShape", holdToShape);
    s.setValue("snap", snap);
    s.setValue("barrelTool", int(barrelTool));
    s.setValue("paper", newPage.paper);
    s.setValue("customMm", newPage.customMm);
    s.setValue("landscape", newPage.landscape);
    s.setValue("template", newPage.tpl.toJson());
    s.endGroup();
}
