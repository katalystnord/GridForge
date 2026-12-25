#pragma once

// What the window's support and load form holds, and the study.json entry
// it stands for (study spec 4.6), both ways. Pure, so the form's rules are
// tested without a window. The form follows the precedents in
// docs/survey/loads-and-supports.md: a support holds every direction and
// releases each one; a movement or a force is one magnitude in a direction
// (an axis, a face's normal, an edge) or given by components.

#include "core/Direction.h"

#include <QJsonObject>
#include <QString>

#include <array>
#include <vector>

namespace gf::core {

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

// One direction of a support, or of a movement given by components: free,
// held where it is, or moved by a value.
struct AxisState {
    enum class Kind { Free, Held, Value };
    Kind kind = Kind::Free;
    double value = 0;
};

struct LoadChoice {
    enum class Kind {
        Fixed,     // a support: held in x, y and z
        Axes,      // a support: each direction free, held or moved
        Symmetry,  // a support: no movement across the face
        Elastic,   // a support: the faces rest on something that gives
        Move,      // a step's given movement
        Force,     // a total force, spread over the faces by area
        Moment,    // a turning of the faces about their middle
        Pressure,  // normal to the faces, positive inward
        Unbalance, // a mass going round off its axis, held by the faces (4.12)
        Bolt,      // the faces' shanks tightened to a force each (study spec 4.14)
        // Heat's (study spec 4.11), temperatures in degrees Celsius here
        // and in kelvin in the entry.
        Temperature,  // held at one
        HeatFlux,     // per area, positive into the part
        Film,         // a coefficient, to a temperature around it
        HeatSource,   // made inside the solids, in all or per volume
        Radiation,    // an emissivity, to a temperature around it
    };
    Kind kind = Kind::Fixed;
    QString group;
    Direction direction;     // Move, Force, Moment, Unbalance (about it, by the right hand)
    Vec3 unit;               // Move, Force, Moment along a Normal or an Edge: the outward normal
                             // or the edge's own way, as measured on the geometry
    double magnitude = 0;    // Elastic: a stress per length; Move: a length; Force, Bolt: N; Moment: N times the length; Pressure: a stress; Unbalance: g mm;
                             // Temperature: degrees C; HeatFlux; Film: the coefficient;
                             // Radiation: the emissivity
    bool pushesOnly = false; // Elastic: the faces may lift off
    double along = 0;        // Elastic: its stiffness along the faces; 0: they slide freely
    bool total = true;       // HeatSource: the magnitude is the heat in all, else per volume
    double around = 20;      // Film, Radiation: the temperature around it, degrees C
    QString cavity;          // Radiation: with the other faces of this one; empty, with what is around it
    bool closed = false;     // the cavity: nothing is seen past its faces, so `around` is not asked for
    // Over time, against time in s, as the magnitude and `around` are given;
    // empty: the one value. Both may repeat.
    std::vector<std::array<double, 2>> magnitudes, arounds;
    bool repeats = false;
    // Force, Moment, Pressure, in a response over time (study spec 4.13): the share of it
    // against time in s; empty: all of it, at once. It may repeat too.
    std::vector<std::array<double, 2>> shares;
    bool byFrequency = false;  // against Hz, a frequency response's, not seconds
    double lag = 0;          // Force, Moment, Pressure, Unbalance, in a frequency response: degrees behind the others
    bool othersHeld = false; // Move in a direction: the other directions held, else free
    AxisState axes[3];       // Axes, and Move given by components
    Vec3 components;         // Force, Moment, Unbalance given by components
    // Force: through this point, else evenly over the faces.
    bool through = false;
    Vec3 at;
};

// The entry study.json holds for the choice. Empty, with *error saying why,
// when it cannot be written: no group, nothing held, a force of nothing, a
// movement along a direction off x, y and z.
QJsonObject entryOf(const LoadChoice &choice, QString *error);

// The choice an entry stands for, to show it again. A bare displacement is
// a step's movement, or with `support` a support given per direction.
LoadChoice choiceOf(const QJsonObject &entry, bool support = false);
// A choice taken along to another step, one that shakes the part or one that does not.
LoadChoice carried(LoadChoice choice, bool shaken);

} // namespace gf::core
