#!/usr/bin/env python3
# Copyright (C) 2026 Katalyst Nord
# SPDX-License-Identifier: LGPL-2.1-or-later
"""How far k-omega SST's friction in a pipe depends on the cells at its wall.

The developed flow in a smooth round pipe (10 mm bore, water), in one
dimension: the k-omega SST model as OpenFOAM writes it, with its
omegaWallFunction and nutUSpaldingWallFunction, by finite volumes over the
radius. Each line is a mesh whose first cell's centre stands at the y+ given,
the cells growing by 1.2, and its friction against Prandtl's law for smooth
pipes. Needs numpy; about a minute.

    python3 wall-spacing.py
"""
import math

import numpy as np

R, NU = 0.005, 1.005e-6  # the bore's radius, m; water's kinematic viscosity, m^2/s
KAPPA, E = 0.41, 9.8
BETA_STAR, A1, C1 = 0.09, 0.31, 10


def solve_tridiagonal(a, b, c, d):
    b, d = b.copy(), d.copy()
    for i in range(1, len(b)):
        m = a[i] / b[i - 1]
        b[i] -= m * c[i - 1]
        d[i] -= m * d[i - 1]
    x = np.empty(len(b))
    x[-1] = d[-1] / b[-1]
    for i in range(len(b) - 2, -1, -1):
        x[i] = (d[i] - c[i] * x[i + 1]) / b[i]
    return x


def wall_viscosity(u, y):
    """Spalding's law: the eddy viscosity that gives its friction."""
    ut = max(math.sqrt(NU * u / y), 1e-9)
    for _ in range(30):
        ku = min(KAPPA * u / ut, 50)
        fk = math.exp(ku) - 1 - ku * (1 + 0.5 * ku)
        f = -ut * y / NU + u / ut + (fk - ku**3 / 6) / E
        slope = y / NU + u / ut**2 + ku * fk / E / ut
        new = ut + f / slope
        if abs(new - ut) < 1e-10 * ut:
            break
        ut = max(new, 1e-9)
    return max(0, ut * ut * y / u - NU)


def prandtl(re):
    x = 0.02
    for _ in range(50):
        x = 1 / (2 * math.log10(re * math.sqrt(x)) - 0.8) ** 2
    return x


def friction(faces, speed):
    """The friction factor and the first centre's y+; `faces` by their
    distance from the wall, 0 to R."""
    yf = np.array(faces)
    y, rf = 0.5 * (yf[1:] + yf[:-1]), R - yf
    vol, d, n = 0.5 * (rf[:-1] ** 2 - rf[1:] ** 2), np.diff(y), len(yf) - 1
    weight = (yf[1:-1] - y[:-1]) / d

    def at_faces(q):
        return q[:-1] + (q[1:] - q[:-1]) * weight

    def gradient(q, wall):
        return np.diff(np.concatenate([[wall], at_faces(q), [q[-1]]])) / np.diff(yf)

    def diffusion(gamma):
        g = at_faces(gamma) * rf[1:-1] / d
        a, c = np.zeros(n), np.zeros(n)
        a[1:], c[:-1] = -g, -g
        return a, -(a + c), c

    ut = speed * math.sqrt(prandtl(speed * 2 * R / NU) / 8)
    u = np.minimum(y * ut**2 / NU, ut * (np.log(np.maximum(y * ut / NU, 1.01)) / KAPPA + 5.2))
    k = 3 * ut**2 * np.minimum(1, (y * ut / NU / 15) ** 2) + 1e-10
    omega = 6 * NU / (0.075 * y**2) + np.sqrt(k) / (BETA_STAR**0.25 * KAPPA * y)
    nut, last = 0.5 * k / omega, 0
    for it in range(12000):
        # The velocity, driven to the mean speed asked.
        at_wall = NU + wall_viscosity(u[0], y[0])
        a, b, c = diffusion(NU + nut)
        b[0] += R * at_wall / y[0]
        x = solve_tridiagonal(a, b, c, vol)
        u += 0.5 * (x * speed * np.sum(vol) / np.sum(x * vol) - u)
        # The model's blending functions and eddy viscosity.
        s2 = gradient(u, 0) ** 2
        cross = 2 * 0.856 * gradient(k, k[0]) * gradient(omega, omega[0]) / omega
        p, q = np.sqrt(k) / (BETA_STAR * omega * y), 500 * NU / (y**2 * omega)
        f1 = np.tanh(np.minimum(np.minimum(np.maximum(p, q), 4 * 0.856 * k / (np.maximum(cross, 1e-10) * y**2)), 10) ** 4)
        f2 = np.tanh(np.minimum(np.maximum(2 * p, q), 100) ** 2)

        def mix(inner, outer):
            return f1 * (inner - outer) + outer

        limit = np.maximum(A1 * omega, f2 * np.sqrt(s2))
        nut = A1 * k / limit
        made = nut * s2
        # The wall cell: omegaWallFunction, not blended.
        uk = BETA_STAR**0.25 * math.sqrt(k[0])
        if uk * y[0] / NU < 11.53:
            wall_omega = 6 * NU / (0.075 * y[0] ** 2)
        else:
            wall_omega = uk / (math.sqrt(BETA_STAR) * KAPPA * y[0])
            made[0] = at_wall * u[0] / y[0] * uk / (KAPPA * y[0])
        # omega, then k, each under-relaxed by 0.7.
        a, b, c = diffusion(NU + mix(0.5, 0.856) * nut)
        crossing = (1 - f1) * cross
        b += vol * (mix(0.075, 0.0828) * omega + np.maximum(-crossing, 0) / omega)
        b /= 0.7
        s = vol * (mix(5 / 9, 0.44) * np.minimum(s2, C1 / A1 * BETA_STAR * omega * limit) + np.maximum(crossing, 0))
        s += 0.3 * b * omega
        a[0], b[0], c[0], s[0] = 0, 1, 0, wall_omega
        omega = solve_tridiagonal(a, b, c, s)
        a, b, c = diffusion(NU + mix(0.85, 1) * nut)
        b = (b + vol * BETA_STAR * omega) / 0.7
        k = np.maximum(solve_tridiagonal(a, b, c, vol * np.minimum(made, C1 * BETA_STAR * k * omega) + 0.3 * b * k), 1e-14)
        if it % 500 == 499:
            tau = (NU + wall_viscosity(u[0], y[0])) * u[0] / y[0]
            if abs(tau - last) < 1e-7 * tau:
                break
            last = tau
    else:
        print("  (the next line had not settled)")
    return 8 * tau / speed**2, y[0] * math.sqrt(tau) / NU


def mesh(first, growth=1.2):
    """Faces from the wall, the first cell `first` thick, to the axis."""
    faces, t = [0.0], first
    while faces[-1] + t < R / 2 and t < 0.6e-3:
        faces.append(faces[-1] + t)
        t *= growth
    rest = max(3, round((R - faces[-1]) / min(t, 0.6e-3)))
    return faces + list(np.linspace(faces[-1], R, rest + 1)[1:])


if __name__ == "__main__":
    for speed in (1.005, 10.05, 50.25):
        re = speed * 2 * R / NU
        law = prandtl(re)
        print(f"Re {re:.0f}, Prandtl's law {law:.5f}")
        for wanted in (0.05, 0.1, 0.2, 0.5, 1, 2, 3, 5, 8, 12, 20, 30, 40, 60, 100, 200):
            first = 2 * wanted * NU / (speed * math.sqrt(law / 8))
            if first > R / 4:
                break
            f, yplus = friction(mesh(first), speed)
            print(f"  y+ {yplus:6.2f}  {f:.5f}  {100 * (f / law - 1):+6.1f} %", flush=True)
