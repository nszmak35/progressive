/* Orbital core: the physical model behind the ORBITAL layout */
#ifndef PROGRESSIVE_CORE_ORBIT_H
#define PROGRESSIVE_CORE_ORBIT_H

#include <stdbool.h>
#include <stddef.h>
#include "vec.h"

typedef enum {
	BODY_PLANET = 0,
	BODY_STAR = 1
} BodyKind;

typedef struct OrbitParams {
	/* Orbit layout */
	double orbit_gap;
	double orbit_speed;        /* degrees per second */
	double star_kepler;
	double inclination;
	double settle_rate;
	/* Physics */
	double mass_scale;
	double collision_scale;
	double drag;
	double stop_speed;
	double restitution;        /* bounciness of collisions, 0..1 */
	double max_speed;          /* hard cap for any body, units/s */
	double collision_min_speed;
	double scatter;
	double scatter_min;
	double fling_gain;
} OrbitParams;

typedef struct Body Body;
struct Body {
	int id;
	void *user;
	BodyKind kind;
	Body *parent;

	double w, h;               /* visual size (window incl */
	double r;                  /* collision / orbit radius */
	double hx, hz;
	double mass;               /* own mass */
	double sys_mass;           /* own mass plus all descendants */

	V3 pos, vel;               /* world position and velocity */

	/* Orbit state, valid while parent != NULL */
	double angle, off, off_target;
	double ring_r, ring_target;
	double omega, omega_cur;   /* radians per second (target / eased) */
	double ext;

	int order;                 /* creation sequence, defines orbit slots */
	int depth;                 /* 0 for independent bodies */

	bool dragging;             /* kinematic: follows drag_pos */
	V3 drag_pos;
	bool has_settle;
	V3 settle_pos;
	double settle_age;         /* seconds since the settle began */
	double immune_until;
	double birth;              /* simulation time of creation */
	int swap_partner;

	/* move2 (attach by dragging) */
	bool probing;              /* dragged with move2 */
	int adopted_from;
	int adopt_parent;          /* id of the body it was adopted into */
	int capture_id;            /* in free flight */
	double capture_at;         /* simulation time */
	int probe_skip;            /* move2 started inside this system */
};

typedef struct Impact {
	Body *a, *b;               /* may dangle later */
	int a_id, b_id;
	V3 point, normal;
	double speed;              /* approach speed along the normal */
	double time;
	int freed;
} Impact;

#define UNI_MAX_EVENTS 64
#define UNI_MAX_COOL 128

typedef struct Universe {
	Body **bodies;
	int n, cap;
	int *by_depth;
	int by_depth_cap;
	Body **roots;
	int roots_cap;
	OrbitParams p;
	double sin_inc, cos_inc;   /* cached sin/cos of p.inclination */
	double time;
	double accum;
	int next_id, next_order;
	bool layout_dirty;
	int max_depth;
	Impact events[UNI_MAX_EVENTS];
	int nevents;
	struct { int a, b; double until; } cool[UNI_MAX_COOL];
	int ncool;
} Universe;

void orbit_params_default(OrbitParams *p);

void uni_init(Universe *u, const OrbitParams *p);
void uni_free(Universe *u);
void uni_set_params(Universe *u, const OrbitParams *p);

/* Create a body */
Body *uni_add(Universe *u, void *user, double w, double h, Body *parent, V3 pos);
/* Destroy a body */
void uni_remove(Universe *u, Body *b);
void uni_set_size(Universe *u, Body *b, double w, double h);
/* Satellite -> independent planet, keeping position and orbital momentum */
void uni_detach(Universe *u, Body *b);
bool uni_attach(Universe *u, Body *child, Body *parent);
/* Independent planet or star: its whole orbit system dissolves */
int uni_disband(Universe *u, Body *b);
void uni_set_kind(Universe *u, Body *b, BodyKind kind);
/* The body that a "planetary swap" on `f` would promote */
Body *uni_planetary_target(const Universe *u, const Body *f);
Body *uni_find(const Universe *u, int id);
Body *uni_attach_probe(const Universe *u, Body *d);
/* Independent windows that the dragged body `d` pulls in */
int uni_pull_probe(const Universe *u, const Body *d, Body **out, int max);
/* `d` joins the system of `p` as a satellite */
bool uni_attach_group(Universe *u, Body *d, Body *p, double speed);
Body *uni_stack_target(const Universe *u, const Body *f, int dir);
/* `c` takes the place of its parent */
bool uni_swap_with_parent(Universe *u, Body *c);

void uni_layout(Universe *u);
void uni_step(Universe *u, double dt);

int uni_children(const Universe *u, const Body *p, Body **out, int max);
int uni_child_count(const Universe *u, const Body *p);
bool uni_is_ancestor(const Body *ancestor, const Body *b);
Body *uni_root_of(Body *b);
bool uni_contains(const Universe *u, const Body *b);

V3 uni_find_free_spot(const Universe *u, V3 near, double radius);
/* The same for a window of size w x h */
V3 uni_find_free_rect_spot(const Universe *u, V3 near, double w, double h);

bool uni_pop_event(Universe *u, Impact *out);

double body_radius(double w, double h, double scale);
double body_mass(double w, double h, double scale);

#endif
