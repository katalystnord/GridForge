# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""How far each point is from yielding: the yield stress over the von Mises
stress, on every node of a solve's results."""
import numpy as np

from gridforge import toolkit

VON_MISES = "von Mises stress (derived)"
MOST = 1000.0  # where there is next to no stress the factor has no end


def work(job):
    limit = job.value("yield stress")
    results = job.results()
    points, least = [], None
    for k, point in enumerate(results):
        if VON_MISES not in point.fields:
            raise toolkit.Refused("the results hold no von Mises stress: ask the solve's step for stress")
        stress = point.fields[VON_MISES]
        factor = np.minimum(limit / np.maximum(stress, limit / MOST), MOST)
        points.append(toolkit.TimePoint(point.time, {**point.fields, "safety factor": factor}, point.name))
        n = int(np.argmin(factor))
        if least is None or factor[n] < least[0]:
            least = factor[n], point.time, results.mesh.points[n]
        job.progress((k + 1) / len(results), f"time point {k + 1} of {len(results)}")
    factor, time, (x, y, z) = least
    said = f"least safety factor {factor:.3g}, at time {time:g}, at ({x:.4g}, {y:.4g}, {z:.4g})"
    job.log(said)
    if factor < 1:
        job.warning("the part yields: the stresses there are not to be trusted if the solve had no plastic curve")
    job.write_results(results.mesh, points, solver="Safety factor 1.0.0", components=results.components, notes=[said], show="safety factor",
                      provenance=results.provenance + [f"safety factor: {limit:g} over the von Mises stress"])


toolkit.main(work)
