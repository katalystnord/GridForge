#pragma once

// A small trained model run without Python (docs/parameter-studies.md): the
// fields of a part of a few parameters, on one reference mesh, as a mean
// and a few shapes, a Gaussian process saying how much of each. What it
// gives is a prediction, never a result: every file of it says so, with
// the range it was trained over, whether this case is in it, and the error
// it showed on solves it had not seen (toolkits spec 6).
//
// A model is a folder, as examples/plate-hole-model/train.py writes it:
//   model.json   what it is, its inputs, ranges, measured errors, processes
//   mesh.vtu     the reference mesh with its sets (core/MeshRun)
//   arrays.bin   32-bit floats, little-endian: for each point of the mesh,
//                the position (a constant, then for each parameter how it
//                moves), then each field's mean and shapes
// Its fields are a part's DISP and STRESS, or a flow's velocity and
// pressure; "numbers" are what the study gave of itself (a flow's pressure
// drop, the forces on its walls), each learnt for itself.

#include "core/ResultsSeries.h"
#include "core/Sweep.h"

#include <QJsonObject>
#include <QString>

#include <map>
#include <vector>

namespace gf::core {

struct ReducedModel {
    // Each input's own value in the study the model stands for, as a
    // parameter study's plan names it; a script beside model.json.
    // What it was trained over; the fields' shapes depend on it.
    struct Parameter {
        QString name, unit;
        double from = 0, to = 0, usual = 0;
        SweepParameter where;
        // The study it was trained on typed none: its material card's.
        bool fromCard = false;
    };
    // What it takes exactly, by known physics (a force, a modulus): any
    // value above 0.
    struct Factor {
        QString name, unit;
        double usual = 0;
        SweepParameter where;
    };
    // sigma^2 exp(-|(x - x') / length|^2 / 2) + noise, on the training
    // cases' parameters (each range as 0 to 1).
    struct Process {
        double variance = 0, noise = 0, scale = 1;
        std::vector<double> lengths, targets;
        std::vector<double> weights;              // K^-1 targets
        std::vector<std::vector<double>> factor;  // K's Cholesky factor
    };
    struct Field {
        QString name, unit;
        int components = 0;
        double constant = 1;             // times each input to its power
        std::map<QString, double> powers;
        std::vector<float> mean;         // by point, then component
        std::vector<std::vector<float>> shapes;
        std::vector<Process> processes;  // one a shape
    };
    struct Number {
        QString name, unit;
        double mean = 0;
        Process process;
    };
    QString name;
    std::vector<Number> numbers;
    std::vector<Parameter> parameters;
    std::vector<Factor> factors;
    std::vector<std::vector<double>> cases;  // trained on, each range as 0 to 1
    std::vector<Field> fields;
    double peakScatter = 0;  // of a peak about the model, a fraction
    ResultsSeries mesh;
    std::vector<std::vector<float>> positions;  // the constant, then one a parameter
    QJsonObject json;                           // model.json whole
};

// With `fields` false only what model.json says of it (the window's form):
// predict needs the fields.
ReducedModel readReducedModel(const QString &folder, QString *error, bool fields = true);

// Whether the study is the one the model was trained on, its inputs' own
// values apart: any other part, support, mesh or material is another
// problem, of which the model knows nothing. study.json, and its folder.
bool modelIsOf(const ReducedModel &model, const QJsonObject &study, const QString &studyFolder);

// The same inputs to be solved, as a parameter study of one case; its
// paths as given. *error if the model does not say where an input goes.
Sweep solveInstead(const ReducedModel &model, const QString &modelFolder, const std::map<QString, double> &inputs,
                   const QString &study, QString *error);

struct Prediction {
    // What it comes to: a part's largest von Mises stress and displacement,
    // a flow's own numbers; one standard deviation, -1 where none is known.
    struct Number {
        QString name, unit;
        double value = 0, deviation = -1;
    };
    std::vector<Number> numbers;
    ResultsSeries series;      // DISP, STRESS, the stresses derived from it,
                               // and the von Mises stress's own uncertainty
    bool inside = false;       // every parameter in its range
    QStringList outside;       // "radius 5 mm, trained over 1.5 to 3.5 mm"
    double peak = 0, peakDeviation = 0;  // von Mises; one standard deviation
    double displacement = 0;   // the largest
    std::map<QString, double> inputs;    // every input, those not given as usual
};

// At these inputs, by name; one not given takes its usual value. *error for
// a name it does not have, a factor not above 0, or a shape that cannot be
// (a parameter so far out that the mesh turns inside out).
Prediction predict(const ReducedModel &model, const std::map<QString, double> &inputs, QString *error);

// results.json for a prediction: "trust": "surrogate", with "prediction":
// its inputs, "inside", the ranges, and the errors measured when it was
// trained.
QJsonObject predictionReport(const ReducedModel &model, const Prediction &p);

// A report's numbers, those of an older one too, in words: "largest von
// Mises stress 76.2 MPa, give or take 0.5" (two standard deviations, only
// inside the range).
QStringList predictedNumbers(const QJsonObject &report);

// How far off the model was on solves it had not seen, in what it is judged
// by: "its peak von Mises stress was 0.41 % off on average, 0.94 % at worst,
// on 24 solves it had not seen"; empty if that was never measured. Of a
// model.json, or a report's "prediction".
QString measuredWords(const QJsonObject &modelOrPrediction);

// A report's prediction in words, a line each, for wherever it is shown:
// that it is one, at what, and how far to trust it.
QStringList predictionWords(const QJsonObject &report);

// How far the prediction is from its own solve (solveInstead's table), in
// words; empty if there is none solved at the same inputs.
QString againstSolve(const QJsonObject &report, const SweepTable &solved);

} // namespace gf::core
