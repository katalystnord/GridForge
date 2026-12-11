#pragma once

// An OpenFOAM® field file read: a volScalarField, volVectorField or
// volSymmTensorField as OpenFOAM writes it in ASCII (the user guide's
// "File format" and "Data file format" sections: a FoamFile header, then
// dimensions, internalField and boundaryField, each a dictionary entry).
// A value is "uniform X" or "nonuniform List<T> N ( ... )"; a vector is
// "(x y z)", a symmetric tensor "(xx xy xz yy yz zz)", in that order, as
// OpenFOAM writes them. Comments (// and /* */) are skipped.

#include <QString>

#include <map>
#include <vector>

namespace gf::openfoam {

// Values of one field on the cells or on one patch's faces: `components`
// numbers each (1, 3 or 6), one after another; a uniform value is one
// tuple, `uniform` true.
struct FieldValues {
    bool uniform = false;
    std::vector<double> data;
};

struct FieldFile {
    QString cls;         // "volVectorField", ...
    int components = 0;  // 1, 3 or 6
    FieldValues internal;
    std::map<QString, FieldValues> patches;  // each patch's "value", where it has one
    QString error;       // empty when read
    bool ok() const { return error.isEmpty(); }
};

FieldFile parseField(const QByteArray &text);
FieldFile readField(const QString &path);

} // namespace gf::openfoam
