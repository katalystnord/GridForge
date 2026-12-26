#include "core/PlasticCurve.h"

#include <QRegularExpression>

#include <map>

namespace gf::core {

namespace {

bool number(const QString &text, double *value)
{
    bool ok = false;
    *value = text.toDouble(&ok);  // QString::toDouble reads the C locale's numbers
    return ok;
}

} // namespace

QString plasticNumber(double v)
{
    for (int precision = 6; precision < 17; ++precision) {
        const QString text = QString::number(v, 'g', precision);
        if (text.toDouble() == v)
            return text;
    }
    return QString::number(v, 'g', 17);
}

std::optional<PlasticCurve> readPlasticText(const QString &text, QString *error)
{
    auto refuse = [&](const QString &why) -> std::optional<PlasticCurve> {
        if (error)
            *error = why;
        return std::nullopt;
    };
    static const QRegularExpression separators("[,;\\s]+");
    static const QRegularExpression hardening("HARDENING\\s*=\\s*([A-Z]+)");
    PlasticCurve curve;
    int rows = 0;
    bool headings = false;
    for (QString line : text.split('\n')) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith("**") || line.startsWith('#')) {
            curve.notes << line.mid(line.startsWith("**") ? 2 : 1).trimmed();
            continue;
        }
        if (line.startsWith('*')) {
            const QString upper = line.toUpper();
            const QString keyword = upper.section(',', 0, 0).trimmed();
            if (keyword != "*PLASTIC")
                return refuse(QString("%1 is not a plastic curve; GridForge reads a *PLASTIC block, or rows of "
                                      "stress and plastic strain")
                                  .arg(keyword));
            const QRegularExpressionMatch m = hardening.match(upper);
            if (m.hasMatch() && m.captured(1) != "ISOTROPIC")
                return refuse(QString("hardening %1: GridForge takes isotropic hardening (ccx's default) only")
                                  .arg(m.captured(1)));
            continue;
        }
        const QStringList fields = line.split(separators, Qt::SkipEmptyParts);
        double stress = 0, strain = 0;
        const bool numbers = fields.size() >= 2 && number(fields[0], &stress) && number(fields[1], &strain);
        if (!numbers && rows == 0 && !headings && line.contains(QRegularExpression("[A-Za-z]"))) {
            headings = true;  // a first row of words: the columns' names
            continue;
        }
        ++rows;
        if (!numbers || fields.size() < 2)
            return refuse(QString("row %1 is not two numbers, a stress and a plastic strain: %2").arg(rows).arg(line));
        if (fields.size() > 2)
            return refuse(QString("row %1 has a third column, a temperature in a *PLASTIC block; GridForge takes "
                                  "one curve, not one per temperature: %2")
                              .arg(rows)
                              .arg(line));
        curve.points.push_back({stress, strain});
    }
    if (curve.points.empty())
        return refuse("no rows of stress and plastic strain");
    if (error)
        error->clear();
    return curve;
}

QString statedStressUnit(const PlasticCurve &curve)
{
    // "GPa" was taken for not stated, and its numbers for MPa (review 2026-12-26).
    static const QRegularExpression unit("\\bUnits:\\s*(GPa|MPa|kPa|Pa|N/mm\\^?2|N/mm\u00b2|N/m\\^?2|N/m\u00b2|ksi|psi)(?![A-Za-z0-9])");
    QString found;
    for (const QString &note : curve.notes) {
        const QRegularExpressionMatch m = unit.match(note);
        if (m.hasMatch())
            found = m.captured(1);  // the last said holds: a conversion is noted after
    }
    return found;
}

PlasticCurve inStudyUnits(PlasticCurve curve, Units units)
{
    const QString stated = statedStressUnit(curve);
    const QString wanted = units == Units::MetreNewtonSecond ? "Pa" : "MPa";
    if (stated.isEmpty() || stated == wanted)
        return curve;
    static const std::map<QString, double> pascals{{"GPa", 1e9}, {"MPa", 1e6}, {"kPa", 1e3}, {"Pa", 1},
                                                   {"N/mm^2", 1e6}, {"N/mm2", 1e6}, {"N/mm\u00b2", 1e6},
                                                   {"N/m^2", 1}, {"N/m2", 1}, {"N/m\u00b2", 1},
                                                   {"ksi", 6894757.293168361}, {"psi", 6894.757293168361}};
    const double factor = wanted == "Pa" ? pascals.at(stated) : pascals.at(stated) / 1e6;
    if (factor == 1)
        return curve;
    for (PlasticPoint &p : curve.points)
        p.stress *= factor;
    curve.notes << QString("Stresses converted by GridForge from %1 into the study's %2 (times %3). Units: %2 and "
                           "true plastic strain, for a model in %4, N, s.")
                       .arg(stated, wanted, stated == "MPa" ? "1e6" : stated == "Pa" ? "1e-6" : plasticNumber(factor), wanted == "Pa" ? "m" : "mm");
    return curve;
}

PlasticCheck checkPlasticCurve(const std::vector<PlasticPoint> &points)
{
    PlasticCheck check;
    if (points.empty()) {
        check.problems << "no rows: a plastic curve needs at least its yield point";
        return check;
    }
    if (points.front().strain != 0)
        check.problems << QString("row 1: the plastic strain is %1; the first row is the onset of yield, at plastic "
                                  "strain 0")
                              .arg(plasticNumber(points.front().strain));
    for (size_t i = 0; i < points.size(); ++i) {
        const PlasticPoint &p = points[i];
        const int row = int(i) + 1;
        if (!(p.stress > 0))
            check.problems << QString("row %1: the stress is %2; a yield stress is above 0").arg(row).arg(plasticNumber(p.stress));
        if (i == 0)
            continue;
        const PlasticPoint &before = points[i - 1];
        if (!(p.strain > before.strain))
            check.problems << QString("row %1: the plastic strain %2 is not above row %3's (%4); it must rise from row "
                                      "to row")
                                  .arg(row)
                                  .arg(plasticNumber(p.strain))
                                  .arg(row - 1)
                                  .arg(plasticNumber(before.strain));
        else if (p.stress < before.stress)
            check.warnings << QString("row %1: the stress falls from %2 to %3 (softening); ccx takes it, but the "
                                      "solution may not converge past it")
                                  .arg(row)
                                  .arg(plasticNumber(before.stress))
                                  .arg(plasticNumber(p.stress));
    }
    return check;
}

QString writePlasticBlock(const PlasticCurve &curve)
{
    QString out;
    for (const QString &note : curve.notes)
        out += "** " + note + "\n";
    out += "*PLASTIC\n";
    for (const PlasticPoint &p : curve.points)
        out += plasticNumber(p.stress) + ", " + plasticNumber(p.strain) + "\n";
    return out;
}

} // namespace gf::core
