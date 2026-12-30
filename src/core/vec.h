/* Small math toolbox shared by the orbital core */
#ifndef PROGRESSIVE_CORE_VEC_H
#define PROGRESSIVE_CORE_VEC_H

#include <math.h>
#include <stdbool.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { double x, y, z; } V3;

static inline V3 v3(double x, double y, double z) { V3 v = { x, y, z }; return v; }
static inline V3 v3_add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 v3_sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 v3_scale(V3 a, double s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline double v3_dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 v3_cross(V3 a, V3 b)
{
	return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline double v3_len(V3 a) { return sqrt(v3_dot(a, a)); }
static inline V3 v3_norm_or(V3 a, V3 fallback)
{
	double l = v3_len(a);
	return l > 1e-9 ? v3_scale(a, 1.0 / l) : fallback;
}
static inline V3 v3_lerp(V3 a, V3 b, double t)
{
	return v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

static inline double clampd(double v, double lo, double hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}
static inline double lerpd(double a, double b, double t) { return a + (b - a) * t; }

/* Wrap an angle to [-pi, pi) */
static inline double wrap_pi(double a)
{
	const double tau = 2.0 * M_PI;

	return a - tau * floor((a + M_PI) / tau);
}

/* Frame-rate independent exponential approach */
static inline double approach_factor(double rate, double dt)
{
	return 1.0 - exp(-rate * dt);
}

/* CSS-style cubic bezier easing: control points (x1,y1) (x2,y2) */
typedef struct { double x1, y1, x2, y2; } Curve;

static inline Curve curve_make(double x1, double y1, double x2, double y2)
{
	Curve c = { x1, y1, x2, y2 };
	return c;
}

static inline double bez_axis(double a, double b, double t)
{
	double u = 1.0 - t;
	return 3.0 * u * u * t * a + 3.0 * u * t * t * b + t * t * t;
}

/* Evaluate the curve at progress x in [0,1] */
static inline double curve_eval(const Curve *c, double x)
{
	double lo = 0.0, hi = 1.0, t = x;
	int i;

	if (x <= 0.0)
		return 0.0;
	if (x >= 1.0)
		return 1.0;
	for (i = 0; i < 6; i++) {
		double u = 1.0 - t;
		double cx = bez_axis(c->x1, c->x2, t) - x;
		double dx = 3.0 * u * u * c->x1 + 6.0 * u * t * (c->x2 - c->x1) +
			3.0 * t * t * (1.0 - c->x2);
		if (fabs(cx) < 1e-6)
			return bez_axis(c->y1, c->y2, t);
		if (fabs(dx) < 1e-6)
			break;
		t -= cx / dx;
		if (t < 0.0 || t > 1.0)
			break;
	}
	t = x;
	for (i = 0; i < 40; i++) {
		double cx = bez_axis(c->x1, c->x2, t);
		if (fabs(cx - x) < 1e-6)
			break;
		if (cx < x)
			lo = t;
		else
			hi = t;
		t = 0.5 * (lo + hi);
	}
	return bez_axis(c->y1, c->y2, t);
}

#endif
