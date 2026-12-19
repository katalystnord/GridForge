#include "core/MaterialChoice.h"

#include <QDir>
#include <QFileInfo>

namespace gf::core {

namespace {

const QStringList order = {"YoungsModulus", "PoissonRatio", "Density", "KinematicViscosity"};

QString number(double v) { return QString::number(v, 'g', 6); }

// A value's label inside a sentence: names of people keep their capital.
QString inSentence(const QString &key)
{
    const QString label = valueLabel(key);
    return key == "YoungsModulus" || key == "PoissonRatio" ? label : label.toLower();
}

} // namespace

QStringList neededValues(const Setup &setup)
{
    bool flow = false, solid = false, gravity = false;
    for (const AnalysisStep &step : setup.steps) {
        (step.kind == "flow" ? flow : solid) = true;
        for (const Load &load : step.loads)
            gravity = gravity || load.kind == Load::Kind::Gravity;
    }
    QStringList out;
    if (solid || !flow)
        out << "YoungsModulus" << "PoissonRatio";
    if (gravity || flow)
        out << "Density";
    if (flow)
        out << "KinematicViscosity";
    return out;
}

QString valueLabel(const QString &key)
{
    if (key == "YoungsModulus")
        return "Young's modulus";
    if (key == "PoissonRatio")
        return "Poisson's ratio";
    if (key == "Density")
        return "Density";
    if (key == "KinematicViscosity")
        return "Kinematic viscosity";
    return key;
}

QString valueUnit(const QString &key, Units units)
{
    const bool mm = units == Units::MillimetreNewtonSecond;
    if (key == "YoungsModulus")
        return mm ? "MPa" : "Pa";
    if (key == "Density")
        return mm ? "t/mm^3" : "kg/m^3";
    if (key == "KinematicViscosity")
        return mm ? "mm^2/s" : "m^2/s";
    return {};
}

std::vector<ValueRow> valueRows(const LibraryCard &card, const QStringList &needed, Units units)
{
    std::vector<ValueRow> out;
    for (const QString &key : order) {
        const auto it = card.card.values.find(key);
        const bool given = it != card.card.values.end();
        if (!given && !needed.contains(key))
            continue;
        ValueRow row;
        row.key = key;
        row.label = valueLabel(key);
        row.unit = valueUnit(key, units);
        row.needed = needed.contains(key);
        row.value = given ? number(it->second.value) : QString();
        row.source = given ? valueSource(card, key) : QString("not in this card");
        out.push_back(row);
    }
    return out;
}

QString unusableReason(const LibraryCard &card, const QStringList &needed)
{
    if (!card.card.ok())
        return card.card.error;
    QStringList lacking;
    for (const QString &key : needed)
        if (!card.card.values.count(key))
            lacking << "no " + inSentence(key);
    return lacking.join(", ");
}

CompareTable compareCards(const std::vector<const LibraryCard *> &cards, Units units)
{
    CompareTable t;
    for (const LibraryCard *c : cards)
        t.columns << c->card.name;
    for (const QString &key : order) {
        CompareRow row;
        bool any = false;
        for (const LibraryCard *c : cards) {
            const auto it = c->card.values.find(key);
            any = any || it != c->card.values.end();
            row.cells << (it == c->card.values.end() ? QString("-") : number(it->second.value));
        }
        if (!any)
            continue;
        const QString unit = valueUnit(key, units);
        row.label = unit.isEmpty() ? valueLabel(key) : QString("%1 (%2)").arg(valueLabel(key), unit);
        t.rows.push_back(row);
    }
    return t;
}

QStringList remembered(const QStringList &recent, const QString &key)
{
    QStringList out = {key};
    for (const QString &k : recent)
        if (k != key && out.size() < 5)
            out << k;
    return out;
}

QString cardKey(const LibraryCard &card)
{
    const QString file = QFileInfo(card.path).fileName();
    return card.library + ":" + (card.group.isEmpty() ? file : card.group + "/" + file);
}

} // namespace gf::core
