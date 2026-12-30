/* Orbital core implementation */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "orbit.h"

#define MAX_SUBSTEP (1.0 / 180.0)
#define CAPTURE_TIMEOUT 3.0
#define GOLDEN_ANGLE 2.39996322972865332
#define MAX_DEPTH 24

static inline double deg2rad(double d) { return d * M_PI / 180.0; }

double
body_radius(double w, double h, double scale)
{
	double r = 0.5 * sqrt(fmax(w, 1.0) * fmax(h, 1.0)) * scale;
	return r < 8.0 ? 8.0 : r;
}

/* Half extents of the window rectangle as the physics sees it */
static void
body_half_extents(double w, double h, double scale, double *hx, double *hz)
{
	(void)scale;
	*hx = 0.5 * fmax(w, 1.0);
	*hz = 0.5 * fmax(h, 1.0);
}

double
body_mass(double w, double h, double scale)
{
	double m = (fmax(w, 1.0) * fmax(h, 1.0)) / 1.0e6 * scale;
	return m < 0.05 ? 0.05 : m;
}

void
orbit_params_default(OrbitParams *p)
{
	p->orbit_gap = 36.0;
	p->orbit_speed = 14.0;
	p->star_kepler = 1.0;
	p->inclination = 0.0;
	p->settle_rate = 5.0;
	p->mass_scale = 1.0;
	p->collision_scale = 1.12;
	p->drag = 1.7;
	p->stop_speed = 40.0;
	p->restitution = 0.82;
	p->max_speed = 7000.0;
	p->collision_min_speed = 25.0;
	p->scatter = 0.9;
	p->scatter_min = 260.0;
	p->fling_gain = 1.0;
}

static void
cache_params(Universe *u)
{
	double inc = deg2rad(u->p.inclination);

	u->sin_inc = sin(inc);
	u->cos_inc = cos(inc);
}

void
uni_init(Universe *u, const OrbitParams *p)
{
	memset(u, 0, sizeof(*u));
	if (p)
		u->p = *p;
	else
		orbit_params_default(&u->p);
	cache_params(u);
	u->next_id = 1;
	u->layout_dirty = true;
}

void
uni_free(Universe *u)
{
	int i;

	for (i = 0; i < u->n; i++)
		free(u->bodies[i]);
	free(u->bodies);
	free(u->by_depth);
	free(u->roots);
	memset(u, 0, sizeof(*u));
}

void
uni_set_params(Universe *u, const OrbitParams *p)
{
	int i;

	u->p = *p;
	cache_params(u);
	for (i = 0; i < u->n; i++) {
		Body *b = u->bodies[i];
		b->r = body_radius(b->w, b->h, p->collision_scale);
		body_half_extents(b->w, b->h, p->collision_scale, &b->hx, &b->hz);
		b->mass = body_mass(b->w, b->h, p->mass_scale);
	}
	u->layout_dirty = true;
}

bool
uni_contains(const Universe *u, const Body *b)
{
	int i;

	for (i = 0; i < u->n; i++)
		if (u->bodies[i] == b)
			return true;
	return false;
}

bool
uni_is_ancestor(const Body *ancestor, const Body *b)
{
	int guard = 0;

	while (b && guard++ < 64) {
		if (b == ancestor)
			return true;
		b = b->parent;
	}
	return false;
}

Body *
uni_root_of(Body *b)
{
	int guard = 0;

	while (b && b->parent && guard++ < 64)
		b = b->parent;
	return b;
}

int
uni_children(const Universe *u, const Body *p, Body **out, int max)
{
	int i, n = 0, j;

	for (i = 0; i < u->n; i++) {
		Body *b = u->bodies[i];
		if (b->parent != p)
			continue;
		if (n >= max)
			break;
		/* insertion sort by creation order */
		j = n++;
		while (j > 0 && out[j - 1]->order > b->order) {
			out[j] = out[j - 1];
			j--;
		}
		out[j] = b;
	}
	return n;
}

int
uni_child_count(const Universe *u, const Body *p)
{
	int i, n = 0;

	for (i = 0; i < u->n; i++)
		if (u->bodies[i]->parent == p)
			n++;
	return n;
}

/* ---------------------------------------------------------------- layout */

static void
rel_from_orbit(const Universe *u, double radius, double a, V3 *rel, V3 *drel)
{
	double si = u->sin_inc, ci = u->cos_inc;
	double ca = cos(a), sa = sin(a);

	*rel = v3(radius * ca, radius * sa * si, radius * sa * ci);
	if (drel)
		*drel = v3(-radius * sa, radius * ca * si, radius * ca * ci);
}

static void
sat_update_pos(const Universe *u, Body *b)
{
	V3 rel, drel;

	if (!b->parent)
		return;
	rel_from_orbit(u, b->ring_r, b->angle + b->off, &rel, &drel);
	b->pos = v3_add(b->parent->pos, rel);
	b->vel = v3_add(b->parent->vel, v3_scale(drel, b->omega_cur));
}

void
uni_layout(Universe *u)
{
	int i, d, k;
	int counts[MAX_DEPTH + 2];
	double base = deg2rad(u->p.orbit_speed);

	u->layout_dirty = false;

	/* depth */
	u->max_depth = 0;
	for (i = 0; i < u->n; i++) {
		Body *b = u->bodies[i];
		int dep = 0, guard = 0;
		Body *p = b->parent;
		while (p && guard++ < MAX_DEPTH) {
			dep++;
			p = p->parent;
		}
		b->depth = dep;
		if (dep > u->max_depth)
			u->max_depth = dep;
	}

	/* counting sort by depth */
	if (u->by_depth_cap < u->n) {
		u->by_depth_cap = u->n + 16;
		u->by_depth = realloc(u->by_depth, sizeof(int) * (size_t)u->by_depth_cap);
	}
	memset(counts, 0, sizeof(counts));
	for (i = 0; i < u->n; i++)
		counts[u->bodies[i]->depth + 1]++;
	for (d = 1; d <= MAX_DEPTH + 1; d++)
		counts[d] += counts[d - 1];
	for (i = 0; i < u->n; i++)
		u->by_depth[counts[u->bodies[i]->depth]++] = i;

	/* bottom-up: extents, masses, orbit targets */
	for (d = u->max_depth; d >= 0; d--) {
		for (i = 0; i < u->n; i++) {
			Body *b = u->bodies[i];
			Body *kids[256];
			int n;

			if (b->depth != d)
				continue;
			n = uni_children(u, b, kids, 256);
			b->sys_mass = b->mass;
			for (k = 0; k < n; k++)
				b->sys_mass += kids[k]->sys_mass;
			if (n == 0) {
				b->ext = b->r;
				continue;
			}
			if (b->kind == BODY_STAR) {
				double R = b->r + u->p.orbit_gap, R1 = 0.0, ring = 0.0;
				for (k = 0; k < n; k++) {
					ring = R + kids[k]->ext;
					kids[k]->ring_target = ring;
					kids[k]->off_target = 0.0;
					if (k == 0)
						R1 = ring;
					kids[k]->omega = base * pow(R1 / ring, u->p.star_kepler);
					R = ring + kids[k]->ext + u->p.orbit_gap;
				}
				b->ext = ring + kids[n - 1]->ext;
			} else {
				double maxext = 0.0, R;
				for (k = 0; k < n; k++)
					if (kids[k]->ext > maxext)
						maxext = kids[k]->ext;
				R = b->r + u->p.orbit_gap + maxext;
				if (n >= 2) {
					double need = (2.0 * maxext + u->p.orbit_gap) / (2.0 * sin(M_PI / n));
					if (need > R)
						R = need;
				}
				for (k = 0; k < n; k++) {
					kids[k]->ring_target = R;
					kids[k]->off_target = k * 2.0 * M_PI / n;
					kids[k]->omega = base;
				}
				b->ext = R + maxext;
			}
		}
	}
}

/* ------------------------------------------------------------ hierarchy */

static void
orbit_state_from_world(const Universe *u, Body *b, Body *np)
{
	V3 rel = v3_sub(b->pos, np->pos);
	double inc = deg2rad(u->p.inclination);
	double z0 = rel.z * cos(inc) + rel.y * sin(inc);
	double total = atan2(z0, rel.x);
	Body *kids[256];
	int n = uni_children(u, np, kids, 256), k;
	Body *leader = NULL;

	b->ring_r = hypot(rel.x, z0);
	for (k = 0; k < n; k++) {
		if (kids[k] != b) {
			leader = kids[k];
			break;
		}
	}
	if (np->kind == BODY_PLANET && leader) {
		b->angle = leader->angle;
		b->off = wrap_pi(total - leader->angle);
	} else {
		b->angle = total;
		b->off = 0.0;
	}
}

static void
reparent(Universe *u, Body *b, Body *np)
{
	if (b->adopted_from && (!np || np->id != b->adopt_parent))
		b->adopted_from = 0;
	if (np == NULL) {
		b->parent = NULL;
		b->ring_r = b->off = b->angle = 0.0;
		b->immune_until = u->time + 0.6;
		u->layout_dirty = true;
		return;
	}
	orbit_state_from_world(u, b, np);
	b->parent = np;
	b->has_settle = false;
	b->omega_cur = np->kind == BODY_PLANET ? deg2rad(u->p.orbit_speed) : b->omega_cur;
	u->layout_dirty = true;
}

Body *
uni_add(Universe *u, void *user, double w, double h, Body *parent, V3 pos)
{
	Body *b = calloc(1, sizeof(*b));
	Body *kids[256];
	int n;

	if (!b)
		return NULL;
	if (u->n == u->cap) {
		int ncap = u->cap ? u->cap * 2 : 16;
		Body **nb = realloc(u->bodies, sizeof(Body *) * (size_t)ncap);
		if (!nb) {
			free(b);
			return NULL;
		}
		u->bodies = nb;
		u->cap = ncap;
	}
	b->id = u->next_id++;
	b->user = user;
	b->kind = BODY_PLANET;
	b->w = w;
	b->h = h;
	b->r = body_radius(w, h, u->p.collision_scale);
	body_half_extents(w, h, u->p.collision_scale, &b->hx, &b->hz);
	b->mass = body_mass(w, h, u->p.mass_scale);
	b->sys_mass = b->mass;
	b->ext = b->r;
	b->order = u->next_order++;
	b->birth = u->time;
	b->immune_until = u->time + 0.5;
	b->pos = pos;
	b->omega = b->omega_cur = deg2rad(u->p.orbit_speed);
	u->bodies[u->n++] = b;

	if (parent) {
		Body *sib0 = NULL;
		n = uni_children(u, parent, kids, 256);
		if (n > 0)
			sib0 = kids[0];
		b->parent = parent;
		if (sib0) {
			b->ring_r = sib0->ring_r;
			b->angle = parent->kind == BODY_PLANET ? sib0->angle : n * GOLDEN_ANGLE;
			b->omega_cur = sib0->omega_cur;
		} else {
			/* first satellite: the orbit grows out of the planet */
			b->ring_r = parent->r * 0.6;
			b->angle = -M_PI / 2.0;
		}
		uni_layout(u);
		b->off = parent->kind == BODY_PLANET ? b->off_target : 0.0;
		if (parent->kind == BODY_STAR)
			b->ring_r = parent->r;
		sat_update_pos(u, b);
	}
	u->layout_dirty = true;
	return b;
}

void
uni_set_size(Universe *u, Body *b, double w, double h)
{
	if (fabs(b->w - w) < 0.5 && fabs(b->h - h) < 0.5)
		return;
	b->w = w;
	b->h = h;
	b->r = body_radius(w, h, u->p.collision_scale);
	body_half_extents(w, h, u->p.collision_scale, &b->hx, &b->hz);
	b->mass = body_mass(w, h, u->p.mass_scale);
	u->layout_dirty = true;
}

void
uni_detach(Universe *u, Body *b)
{
	Body *old = b->parent;
	int old_id, i;

	if (!old)
		return;
	old_id = old->id;
	reparent(u, b, NULL);
	for (i = 0; i < u->n; i++) {
		Body *s = u->bodies[i];

		if (s->adopted_from != b->id)
			continue;
		if (s->parent && s->parent->id == old_id && s->adopt_parent == old_id) {
			reparent(u, s, b);
		} else if (!s->parent && s->capture_id) {
			s->capture_id = b->id;      /* still in flight: now heading back to b */
			s->adopted_from = 0;
		}
	}
}

bool
uni_attach(Universe *u, Body *child, Body *parent)
{
	if (!parent || child == parent || uni_is_ancestor(child, parent))
		return false;
	if (child->parent == parent)
		return true;
	if (parent->depth + 1 >= MAX_DEPTH - 1)
		return false;
	reparent(u, child, parent);
	child->vel = v3(0, 0, 0);
	return true;
}

void
uni_set_kind(Universe *u, Body *b, BodyKind kind)
{
	Body *kids[256];
	int n, k;

	if (b->kind == kind)
		return;
	n = uni_children(u, b, kids, 256);
	if (kind == BODY_STAR) {
		for (k = 0; k < n; k++) {
			kids[k]->angle += kids[k]->off;
			kids[k]->off = 0.0;
		}
	} else if (n > 0) {
		double lead = kids[0]->angle + kids[0]->off;
		for (k = 0; k < n; k++) {
			double total = kids[k]->angle + kids[k]->off;
			kids[k]->angle = lead;
			kids[k]->off = wrap_pi(total - lead);
			kids[k]->omega_cur = kids[0]->omega_cur;
		}
		kids[0]->angle = lead;
	}
	b->kind = kind;
	u->layout_dirty = true;
}

Body *
uni_planetary_target(const Universe *u, const Body *f)
{
	Body *kids[256], *newest = NULL;
	int n, k;

	if (f->parent)
		return (Body *)f;
	n = uni_children(u, f, kids, 256);
	for (k = 0; k < n; k++) {
		if (f->swap_partner && kids[k]->id == f->swap_partner)
			return kids[k];
		if (!newest || kids[k]->order > newest->order)
			newest = kids[k];
	}
	return newest;
}

Body *
uni_stack_target(const Universe *u, const Body *f, int dir)
{
	Body *kids[256];
	const Body *centre = uni_child_count(u, f) > 0 ? f : f->parent;
	int n, k, idx = -1;

	if (!centre)
		return NULL;
	n = uni_children(u, centre, kids, 256);
	if (n <= 0)
		return NULL;
	for (k = 0; k < n; k++)
		if (centre->swap_partner && kids[k]->id == centre->swap_partner)
			idx = k;
	if (idx < 0)
		return dir > 0 ? kids[0] : kids[n - 1];
	return dir > 0 ? kids[(idx + 1) % n] : kids[(idx - 1 + n) % n];
}

bool
uni_swap_with_parent(Universe *u, Body *c)
{
	Body *p = c->parent, *g, *kids[256];
	V3 old_pos, old_vel;
	BodyKind kind;
	int n, k, order;

	if (!p || c->dragging || p->dragging)
		return false;
	g = p->parent;
	old_pos = p->pos;
	old_vel = p->vel;

	/* the other satellites of the old centre follow the new centre */
	n = uni_children(u, p, kids, 256);
	for (k = 0; k < n; k++)
		if (kids[k] != c)
			reparent(u, kids[k], c);

	/* c takes the place of p: in p's parent system, or as an independent body */
	if (g) {
		reparent(u, c, g);
	} else {
		reparent(u, c, NULL);
		c->vel = old_vel;
		c->has_settle = true;
		c->settle_pos = old_pos;
		c->settle_age = 0.0;
	}
	reparent(u, p, c);

	kind = c->kind;
	c->kind = p->kind;
	p->kind = kind;
	order = c->order;
	c->order = p->order;
	p->order = order;
	c->swap_partner = p->id;
	p->swap_partner = c->id;
	u->layout_dirty = true;
	return true;
}

void
uni_remove(Universe *u, Body *b)
{
	Body *kids[256];
	int n, i, k;

	n = uni_children(u, b, kids, 256);
	if (n > 0) {
		if (b->parent) {
			for (k = 0; k < n; k++)
				reparent(u, kids[k], b->parent);
		} else {
			Body *heir = kids[0];
			for (k = 1; k < n; k++)
				if (kids[k]->w * kids[k]->h > heir->w * heir->h)
					heir = kids[k];
			for (k = 0; k < n; k++)
				if (kids[k] != heir)
					reparent(u, kids[k], heir);
			heir->vel = b->vel;
			reparent(u, heir, NULL);
			heir->kind = b->kind;
			heir->has_settle = true;
			heir->settle_pos = b->pos;
			heir->settle_age = 0.0;
			heir->immune_until = u->time + 0.8;
		}
	}
	for (i = 0; i < u->n; i++) {
		if (u->bodies[i] == b) {
			u->bodies[i] = u->bodies[--u->n];
			break;
		}
	}
	/* drop cooldown records of this body */
	for (i = 0; i < u->ncool; ) {
		if (u->cool[i].a == b->id || u->cool[i].b == b->id)
			u->cool[i] = u->cool[--u->ncool];
		else
			i++;
	}
	free(b);
	u->layout_dirty = true;
}

/* -------------------------------------------------------------- physics */

static bool
pair_cooling(Universe *u, const Body *a, const Body *b)
{
	int i;

	for (i = 0; i < u->ncool; ) {
		if (u->cool[i].until <= u->time) {
			u->cool[i] = u->cool[--u->ncool];
			continue;
		}
		if ((u->cool[i].a == a->id && u->cool[i].b == b->id) ||
				(u->cool[i].a == b->id && u->cool[i].b == a->id))
			return true;
		i++;
	}
	return false;
}

static void
pair_cool_start(Universe *u, const Body *a, const Body *b)
{
	if (u->ncool >= UNI_MAX_COOL)
		u->cool[0] = u->cool[--u->ncool];
	u->cool[u->ncool].a = a->id;
	u->cool[u->ncool].b = b->id;
	u->cool[u->ncool].until = u->time + 0.3;
	u->ncool++;
}

static double
clamp_speed(V3 *v, double max)
{
	double s = v3_len(*v);

	if (s > max) {
		*v = v3_scale(*v, max / s);
		s = max;
	}
	return s;
}

int
uni_disband(Universe *u, Body *b)
{
	Body *group[256];
	V3 recoil = v3(0, 0, 0);
	double moved = 0.0;
	int i, n = 0, freed = 0;

	if (!b || b->parent || b->dragging)
		return 0;
	for (i = 0; i < u->n && n < 256; i++)
		if (u->bodies[i] != b && uni_is_ancestor(b, u->bodies[i]))
			group[n++] = u->bodies[i];
	if (n == 0)
		return 0;
	/* nothing may still be on its way to join this system */
	for (i = 0; i < u->n; i++) {
		if (u->bodies[i]->capture_id == b->id) {
			u->bodies[i]->capture_id = 0;
			u->bodies[i]->adopted_from = 0;
		}
	}
	for (i = 0; i < n; i++) {
		Body *s = group[i];
		V3 orb = v3_sub(s->vel, b->vel);       /* its orbital motion */
		V3 away = v3_norm_or(v3_sub(s->pos, b->pos), v3(1, 0, 0));
		double kick = clampd(0.3 * u->p.scatter * v3_len(orb) + 0.35 * u->p.scatter_min,
			0.35 * u->p.scatter_min, 1.3 * u->p.scatter_min);
		V3 dv = v3_scale(away, kick);
		V3 before = s->vel, rel_v;
		double radial;

		s->vel = v3_add(s->vel, dv);
		rel_v = v3_sub(s->vel, b->vel);
		radial = v3_dot(rel_v, away);
		if (radial < kick)
			s->vel = v3_add(s->vel, v3_scale(away, kick - radial));
		clamp_speed(&s->vel, fmin(650.0, u->p.max_speed));
		rel_v = v3_sub(s->vel, b->vel);
		radial = v3_dot(rel_v, away);
		if (radial < 0.0)
			s->vel = v3_sub(s->vel, v3_scale(away, radial));
		dv = v3_sub(s->vel, before);
		recoil = v3_sub(recoil, v3_scale(dv, s->mass));
		moved += s->mass;
	}
	for (i = 0; i < n; i++) {
		Body *s = group[i];

		s->parent = NULL;
		s->ring_r = s->off = s->angle = 0.0;
		s->capture_id = 0;
		s->adopted_from = 0;
		s->immune_until = u->time + 0.9;
		freed++;
	}
	/* the centre recoils a little (momentum), the rest of the system flies on */
	b->vel = v3_add(b->vel, v3_scale(recoil, 0.5 / (b->mass + moved)));
	clamp_speed(&b->vel, fmin(650.0, u->p.max_speed));
	u->layout_dirty = true;
	return freed;
}

/* Releases every descendant of `a` into free flight */
static int
dissolve(Universe *u, Body *a, const Body *other, V3 point, V3 normal_a_to_other,
		V3 dv, double impact_speed)
{
	int i, freed = 0;
	double other_mass = other->sys_mass;
	double a_mass = a->sys_mass;
	V3 away = v3_scale(normal_a_to_other, -1.0);

	for (i = 0; i < u->n; i++) {
		int idx = u->by_depth ? u->by_depth[i] : i;
		Body *s;
		double ratio, speed;
		V3 dir_r, dir_p, dir, kick;

		if (idx >= u->n)
			continue;
		s = u->bodies[idx];
		if (!s->parent || !uni_is_ancestor(a, s) || s == a)
			continue;
		dir_r = v3_norm_or(v3_sub(s->pos, point), away);
		dir_p = v3_norm_or(v3_sub(s->pos, a->pos), away);
		dir = v3_norm_or(v3_add(v3_add(v3_scale(dir_r, 0.6), v3_scale(dir_p, 0.4)),
				v3_scale(away, 0.25)), away);
		ratio = other_mass / (a_mass + other_mass);
		speed = u->p.scatter * impact_speed * (0.35 + 0.65 * ratio) *
			(1.0 + 0.4 * (1.0 - s->mass / fmax(a_mass, 0.05)));
		if (speed < u->p.scatter_min)
			speed = u->p.scatter_min;
		if (speed > u->p.max_speed * 0.9)
			speed = u->p.max_speed * 0.9;
		kick = v3_scale(dir, speed);
		s->vel = v3_add(v3_add(s->vel, dv), kick);
		clamp_speed(&s->vel, u->p.max_speed);
		freed++;
	}
	for (i = 0; i < u->n; i++) {
		Body *s = u->bodies[i];
		if (s->parent && s != a && uni_is_ancestor(a, s)) {
			s->parent = NULL;
			s->ring_r = s->off = s->angle = 0.0;
			s->immune_until = u->time + 0.7;
		}
	}
	if (freed)
		u->layout_dirty = true;
	return freed;
}

static void
push_event(Universe *u, Body *a, Body *b, V3 point, V3 n, double speed, int freed)
{
	Impact *e;

	if (u->nevents >= UNI_MAX_EVENTS) {
		memmove(&u->events[0], &u->events[1], sizeof(Impact) * (UNI_MAX_EVENTS - 1));
		u->nevents = UNI_MAX_EVENTS - 1;
	}
	e = &u->events[u->nevents++];
	e->a = a;
	e->b = b;
	e->a_id = a->id;
	e->b_id = b->id;
	e->point = point;
	e->normal = n;
	e->speed = speed;
	e->time = u->time;
	e->freed = freed;
}

static double
rect_contact(const Body *a, const Body *b, V3 n)
{
	double ax = fabs(n.x), az = fabs(n.z), sx = a->hx + b->hx, sz = a->hz + b->hz;
	double t = 1e30;

	if (ax > 1e-9)
		t = sx / ax;
	if (az > 1e-9 && sz / az < t)
		t = sz / az;
	return t < 1e30 ? t : 0.0;
}

static void
collide_roots(Universe *u, double h)
{
	int i, j, nroots = 0;
	Body **roots;

	if (u->roots_cap < u->n + 1) {
		int ncap = u->n + 16;
		Body **nb = realloc(u->roots, sizeof(Body *) * (size_t)ncap);

		if (!nb)
			return;
		u->roots = nb;
		u->roots_cap = ncap;
	}
	roots = u->roots;
	for (i = 0; i < u->n; i++)
		if (!u->bodies[i]->parent)
			roots[nroots++] = u->bodies[i];

	for (i = 0; i < nroots; i++) {
		Body *a = roots[i];

		for (j = i + 1; j < nroots; j++) {
			Body *b = roots[j];
			V3 d;
			double d2, dist, contact;
			double ia, ib, vn, pen, speed, reach2, sx, sz;
			V3 n, rel, point, dva, dvb;
			bool impact, soft;

			if (a->probing || b->probing)
				continue;
			/* broad phase without a square root: most pairs miss */
			d = v3_sub(b->pos, a->pos);
			d2 = v3_dot(d, d);
			sx = a->hx + b->hx;
			sz = a->hz + b->hz;
			reach2 = sx * sx + sz * sz;
			if (d2 >= reach2)
				continue;
			dist = sqrt(d2);
			n = dist > 1e-6 ? v3_scale(d, 1.0 / dist) : v3(1, 0, 0);
			/* the body of a window is the window */
			contact = rect_contact(a, b, n);
			if (dist >= contact)
				continue;
			ia = a->dragging ? 0.0 : 1.0 / a->sys_mass;
			ib = b->dragging ? 0.0 : 1.0 / b->sys_mass;
			if (ia + ib <= 0.0)
				continue;

			soft = u->time < a->immune_until || u->time < b->immune_until;
			pen = fmin(contact - dist, (soft ? 360.0 : 6000.0) * h);
			if (!a->dragging)
				a->pos = v3_sub(a->pos, v3_scale(n, pen * ia / (ia + ib)));
			if (!b->dragging)
				b->pos = v3_add(b->pos, v3_scale(n, pen * ib / (ia + ib)));
			if (soft)
				continue;
			/* a real contact ends a settle */
			a->has_settle = false;
			b->has_settle = false;

			rel = v3_sub(b->vel, a->vel);
			vn = v3_dot(rel, n);
			if (vn >= 0.0)
				continue;
			speed = -vn;
			{
				/* bounciness fades in smoothly */
				double tt = clampd((speed - 30.0) / 90.0, 0.0, 1.0);
				double e = u->p.restitution * tt * tt * (3.0 - 2.0 * tt);
				double jmag = -(1.0 + e) * vn / (ia + ib);
				dva = v3_scale(n, -jmag * ia);
				dvb = v3_scale(n, jmag * ib);
				a->vel = v3_add(a->vel, dva);
				b->vel = v3_add(b->vel, dvb);
				clamp_speed(&a->vel, u->p.max_speed);
				clamp_speed(&b->vel, u->p.max_speed);
			}
			point = v3_add(a->pos, v3_scale(n, 0.5 * contact));
			impact = speed >= u->p.collision_min_speed &&
				u->time >= a->immune_until && u->time >= b->immune_until &&
				!pair_cooling(u, a, b);
			if (impact) {
				int fa = dissolve(u, a, b, point, n, dva, speed);
				int fb = dissolve(u, b, a, point, v3_scale(n, -1.0), dvb, speed);
				pair_cool_start(u, a, b);
				push_event(u, a, b, point, n, speed, fa + fb);
			}
		}
	}
}

static void
substep(Universe *u, double h)
{
	int i;
	double settle_f;

	if (u->layout_dirty)
		uni_layout(u);
	u->time += h;

	for (i = 0; i < u->n; i++) {
		Body *b = u->bodies[i], *t, *kids[256];
		double dist, ring = 0.0, best = 1e30;
		int nk, k;
		V3 rel, rad;

		if (!b->capture_id || b->parent || b->dragging)
			continue;
		t = uni_find(u, b->capture_id);
		if (!t || t == b || uni_is_ancestor(b, t) || t->depth + 1 >= MAX_DEPTH - 1) {
			b->capture_id = 0;
			b->adopted_from = 0;
			continue;
		}
		rel = v3_sub(b->pos, t->pos);
		dist = v3_len(rel);
		nk = uni_children(u, t, kids, 256);
		for (k = 0; k < nk; k++) {
			double off = fabs(dist - kids[k]->ring_r);

			if (kids[k] != b && off < best) {
				best = off;
				ring = kids[k]->ring_r;
			}
		}
		if (best <= b->r || u->time >= b->capture_at) {
			b->capture_id = 0;
			reparent(u, b, t);              /* touched the orbit: joins the system */
			continue;
		}
		if (best < 1e30) {
			/* gentle pull towards the nearest orbit */
			V3 vrel = v3_sub(b->vel, t->vel), vt;
			double vr, want, f = fmin(1.0, 10.0 * h);

			rad = v3_norm_or(rel, v3(1, 0, 0));
			vr = v3_dot(vrel, rad);
			vt = v3_sub(vrel, v3_scale(rad, vr));
			want = clampd((ring - dist) * 6.0, -600.0, 600.0);
			vr += (want - vr) * f;
			vt = v3_scale(vt, exp(-1.2 * h));
			b->vel = v3_add(t->vel, v3_add(v3_scale(rad, vr), vt));
		}
	}

	/* 1 */
	for (i = 0; i < u->n; i++) {
		Body *b = u->bodies[i];
		double speed, damp;

		if (b->parent)
			continue;
		if (b->dragging) {
			b->pos = b->drag_pos;
			clamp_speed(&b->vel, u->p.max_speed);
			continue;
		}
		if (b->has_settle && (b->settle_age += h) > 1.5)
			b->has_settle = false;      /* blocked or too slow */
		if (b->has_settle) {
			const double k = 70.0, c = 2.0 * sqrt(70.0);
			V3 err = v3_sub(b->settle_pos, b->pos);
			V3 acc = v3_sub(v3_scale(err, k), v3_scale(b->vel, c));
			b->vel = v3_add(b->vel, v3_scale(acc, h));
			if (v3_len(err) < 0.5 && v3_len(b->vel) < 5.0) {
				b->pos = b->settle_pos;
				b->vel = v3(0, 0, 0);
				b->has_settle = false;
			}
		}
		b->pos = v3_add(b->pos, v3_scale(b->vel, h));
		speed = v3_len(b->vel);
		damp = u->p.drag + (u->p.stop_speed > 0.0 ? 9.0 * clampd(1.0 - speed / u->p.stop_speed, 0.0, 1.0) : 0.0);
		if (b->has_settle)
			damp = 0.0;
		b->vel = v3_scale(b->vel, exp(-damp * h));
		if (!b->has_settle && v3_len(b->vel) < 0.6)
			b->vel = v3(0, 0, 0);
	}

	/* 2 */
	collide_roots(u, h);
	collide_roots(u, h);

	/* 3 */
	settle_f = approach_factor(u->p.settle_rate, h);
	for (i = 0; i < u->n; i++) {
		int idx = u->by_depth[i];
		Body *b;

		if (idx >= u->n)
			continue;
		b = u->bodies[idx];
		if (!b->parent)
			continue;
		b->omega_cur += (b->omega - b->omega_cur) * settle_f;
		b->angle += b->omega_cur * h;
		if (b->angle > 1.0e6 || b->angle < -1.0e6)
			b->angle = fmod(b->angle, 2.0 * M_PI);
		b->ring_r += (b->ring_target - b->ring_r) * settle_f;
		b->off += wrap_pi(b->off_target - b->off) * settle_f;
		sat_update_pos(u, b);
	}
}

void
uni_step(Universe *u, double dt)
{
	int n, i;
	double h;

	if (dt <= 0.0)
		return;
	if (dt > 0.1)
		dt = 0.1;
	if (u->layout_dirty)
		uni_layout(u);
	n = (int)ceil(dt / MAX_SUBSTEP);
	if (n < 1)
		n = 1;
	h = dt / n;
	for (i = 0; i < n; i++)
		substep(u, h);
}

bool
uni_pop_event(Universe *u, Impact *out)
{
	if (u->nevents <= 0)
		return false;
	*out = u->events[0];
	memmove(&u->events[0], &u->events[1], sizeof(Impact) * (size_t)(u->nevents - 1));
	u->nevents--;
	return true;
}

V3
uni_find_free_spot(const Universe *u, V3 near, double radius)
{
	int i, j;

	for (i = 0; i < 3000; i++) {
		double rr = i == 0 ? 0.0 : 36.0 * sqrt((double)i);
		double a = i * GOLDEN_ANGLE;
		V3 c = v3(near.x + rr * cos(a), near.y, near.z + rr * sin(a));
		bool ok = true;

		for (j = 0; j < u->n && ok; j++) {
			const Body *b = u->bodies[j];
			double reach;

			if (b->parent)
				continue;
			reach = b->ext > b->r ? b->ext : b->r;
			if (v3_len(v3_sub(c, b->pos)) < reach + radius + u->p.orbit_gap)
				ok = false;
		}
		if (ok)
			return c;
	}
	return near;
}

V3
uni_find_free_rect_spot(const Universe *u, V3 near, double w, double h)
{
	double hxn = 0.5 * fmax(w, 1.0), hzn = 0.5 * fmax(h, 1.0);
	int i, j;

	for (i = 0; i < 3000; i++) {
		double rr = i == 0 ? 0.0 : 36.0 * sqrt((double)i);
		double a = i * GOLDEN_ANGLE;
		V3 c = v3(near.x + rr * cos(a), near.y, near.z + rr * sin(a));
		bool ok = true;

		for (j = 0; j < u->n && ok; j++) {
			const Body *b = u->bodies[j];
			V3 d;
			double dist, need, nx, nz;

			if (b->parent)
				continue;
			d = v3_sub(c, b->pos);
			dist = v3_len(d);
			nx = dist > 1e-6 ? fabs(d.x) / dist : 1.0;
			nz = dist > 1e-6 ? fabs(d.z) / dist : 0.0;
			if (b->ext > b->r + 1.0) {
				/* a system: its reach is a circle, the new window is a rectangle */
				need = b->ext + hxn * nx + hzn * nz;
			} else {
				double sx = b->hx + hxn, sz = b->hz + hzn;

				need = 1e30;
				if (nx > 1e-9)
					need = sx / nx;
				if (nz > 1e-9 && sz / nz < need)
					need = sz / nz;
				if (need >= 1e30)
					need = 0.0;
			}
			if (dist < need + u->p.orbit_gap)
				ok = false;
		}
		if (ok)
			return c;
	}
	return near;
}

Body *
uni_find(const Universe *u, int id)
{
	int i;

	for (i = 0; i < u->n; i++)
		if (u->bodies[i]->id == id)
			return u->bodies[i];
	return NULL;
}

Body *
uni_attach_probe(const Universe *u, Body *d)
{
	Body *best = NULL, *kids[256];
	double best_score = 1e30;
	bool touching_skip = false;
	int i, k, n;

	for (i = 0; i < u->n; i++) {
		Body *p = u->bodies[i];
		double dist;

		if (p == d || uni_is_ancestor(d, p))
			continue;                      /* itself and its own satellites */
		dist = v3_len(v3_sub(d->pos, p->pos));
		n = uni_children(u, p, kids, 256);
		if (n == 0) {
			/* no orbit to join: such a window is pulled in by d instead */
			if (p->id == d->probe_skip && dist <= d->r + p->r + 24.0)
				touching_skip = true;
			continue;
		}
		for (k = 0; k < n; k++) {
			double off = fabs(dist - kids[k]->ring_r);

			if (p->id == d->probe_skip) {
				/* the system the drag started in: only a target again once it was left */
				if (off <= d->r)
					touching_skip = true;
				continue;
			}
			if (off <= d->r && off < best_score) {
				best_score = off;
				best = p;
			}
		}
	}
	if (d->probe_skip && !touching_skip)
		d->probe_skip = 0;
	return best;
}

int
uni_pull_probe(const Universe *u, const Body *d, Body **out, int max)
{
	Body *kids[256];
	int nk = uni_children(u, d, kids, 256), i, k, n = 0;

	for (i = 0; i < u->n && n < max; i++) {
		Body *x = u->bodies[i];
		double dist;
		bool touch;

		if (x == d || x->parent || x->dragging || x->id == d->probe_skip)
			continue;
		dist = v3_len(v3_sub(d->pos, x->pos));
		touch = dist <= d->r + x->r + 24.0;
		for (k = 0; k < nk && !touch; k++)
			touch = fabs(dist - kids[k]->ring_r) <= x->r;
		if (touch)
			out[n++] = x;
	}
	return n;
}

bool
uni_attach_group(Universe *u, Body *d, Body *p, double speed)
{
	Body *kids[256];
	int n, k;

	(void)speed;
	if (!d || !p || d == p || uni_is_ancestor(d, p) || p->depth + 1 >= MAX_DEPTH - 1)
		return false;
	n = uni_children(u, d, kids, 256);
	for (k = 0; k < n; k++) {
		Body *s = kids[k];

		/* it keeps its own orbital motion (inertia) and a share of the drag */
		s->vel = v3_add(v3_sub(s->vel, d->vel), v3_scale(d->vel, 0.15));
		clamp_speed(&s->vel, fmin(650.0, u->p.max_speed));
		reparent(u, s, NULL);
		s->immune_until = u->time + CAPTURE_TIMEOUT + 0.3;
		s->adopted_from = d->id;           /* set after reparent(), which clears it */
		s->adopt_parent = p->id;
		s->capture_id = p->id;
		s->capture_at = u->time + CAPTURE_TIMEOUT;
	}
	d->dragging = false;
	d->probing = false;
	d->has_settle = false;
	reparent(u, d, p);
	d->vel = v3(0, 0, 0);
	u->layout_dirty = true;
	return true;
}
