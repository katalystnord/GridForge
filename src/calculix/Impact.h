#pragma once

// Parts that hit each other (study spec 4.15): what ccx's explicit steps leave in
// job.dat and the results, as a table over time and in words.

#include "core/ResultsSeries.h"
#include "core/Setup.h"
#include "core/TimeTable.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <set>
#include <vector>

namespace gf::calculix {

// What job.dat says at the times kept: how hard each contact pair presses, in the
// set-up's order (0 where ccx lists none: they do not touch), and the energy of all
// that moves.
struct ImpactRow {
    double time = 0;
    std::vector<double> forces;
    double moving = 0;
    std::map<QString, std::set<long long>> left;  // by its set's name in capitals: a part that tears, its elements still there
};
std::vector<ImpactRow> impactRows(const QString &dat, const gf::core::Setup &setup);

// Marks in every time point the elements that have torn away by then, as cells' kTornName, 1
// for torn; nothing where no material tears. Before the table, which leaves them out.
void markTorn(gf::core::ResultsSeries &results, const gf::core::Setup &setup, const gf::core::ResultsSeries &mesh,
              const std::vector<ImpactRow> &rows);
// How near to tearing the parts that may came, in a word each: all steps' materials that tear.
QStringList tearingNotes(const gf::core::ResultsSeries &results, const gf::core::Setup &setup);

// A row to each time kept: each pair's force, each part's speed, the largest
// displacement and von Mises stress, and the energy in motion and in strain.
// Empty for other steps.
gf::core::TimeTable impactTable(const gf::core::ResultsSeries &results, const gf::core::Setup &setup,
                                const gf::core::ResultsSeries &mesh, const std::vector<ImpactRow> &rows);

// results.json's "impact" but for its table: how long and how hard each pair
// presses, how each part moves at the end, the energy it began with, the largest.
QJsonObject impactReport(const gf::core::TimeTable &table, const gf::core::ResultsSeries &results, const gf::core::Setup &setup,
                         const gf::core::ResultsSeries &mesh);
QStringList impactWords(const QJsonObject &report, gf::core::Units units);
// What a reader must be told: nothing touched, still touching at the end, a touch
// too short for the times kept, or energy from nowhere.
QStringList impactNotes(const QJsonObject &report, const gf::core::TimeTable &table, const gf::core::Setup &setup);

// How far ccx.log says an impact has got, 0 to 1: its steps are of one length.
// Nodes of tied faces that ccx.log says it joined to nothing; empty when none.
QString looseNodes(const QByteArray &log);

double impactFraction(const QByteArray &log, const gf::core::OverTime &over);

} // namespace gf::calculix
