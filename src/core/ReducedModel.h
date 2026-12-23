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

#include "core/ResultsSeries.h"

#include <QJsonObject>
#include <QString>

#include <map>
#include <vector>

namespace gf::core {

struct ReducedModel {
    // What it was trained over; the fields' shapes depend on it.
    struct Parameter {
        QString name, unit;
        double from = 0, to = 0, usual = 0;
    };
    // What it takes exactly, by known physics (a force, a modulus): any
    // value above 0.
    struct Factor {
        QString name, unit;
        double usual = 0;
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
        QString name;
        int components = 0;
        double constant = 1;             // times each input to its power
        std::map<QString, double> powers;
        std::vector<float> mean;         // by point, then component
        std::vector<std::vector<float>> shapes;
        std::vector<Process> processes;  // one a shape
    };
    QString name;
    std::vector<Parameter> parameters;
    std::vector<Factor> factors;
    std::vector<std::vector<double>> cases;  // trained on, each range as 0 to 1
    std::vector<Field> fields;
    double peakScatter = 0;  // of a peak about the model, a fraction
    ResultsSeries mesh;
    std::vector<std::vector<float>> positions;  // the constant, then one a parameter
    QJsonObject json;                           // model.json whole
};

ReducedModel readReducedModel(const QString &folder, QString *error);

struct Prediction {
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

} // namespace gf::core
