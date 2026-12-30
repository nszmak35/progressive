#ifndef PROGRESSIVE_ORBITAL_WORLD_H
#define PROGRESSIVE_ORBITAL_WORLD_H

#define DEG2RAD(d) ((d) * M_PI / 180.0)

static void tag_anim_end(Monitor *m);
static bool tag_slide_clip(const Monitor *m);
static bool tag_keeps_leaving(const Monitor *m);
static TagState *tag_ensure(Monitor *m, int t);
static bool wallpaper_frame(Monitor *m, double now);
static void tag_anim_factors(Monitor *m, bool leaving, double now, double *ox, float *alpha,
		double *kmul);
static void tag_blend_view(Monitor *m, double now, double *tx, double *tz, double *yaw,
		double *pitch, double *zoom);

static inline void
mon_center(Monitor *m, double *cx, double *cy)
{
	*cx = (m->w.x - m->m.x) + m->w.width / 2.0;
	*cy = (m->w.y - m->m.y) + m->w.height / 2.0;
}

static bool
world_project_cam(Monitor *m, const Camera *cam, V3 p, double *sx, double *sy, double *scale,
		double *depth)
{
	double cx, cy;

	mon_center(m, &cx, &cy);
	return cam_project(cam, p, cx, cy, sx, sy, scale, depth);
}

static bool
world_project(Monitor *m, V3 p, double *sx, double *sy, double *scale, double *depth)
{
	return world_project_cam(m, &m->cam, p, sx, sy, scale, depth);
}

static void
wake_monitor(Monitor *m)
{
	if (m && m->wlr_output && m->wlr_output->enabled) {
		m->animating = true;
		wlr_output_schedule_frame(m->wlr_output);
	}
}

static void
wake_all(void)
{
	Monitor *m;

	wl_list_for_each(m, &mons, link)
		wake_monitor(m);
}

static void
rect_set_rgba(struct wlr_scene_rect *r, const float *rgb, float a)
{
	float col[4];

	a = a < 0.0f ? 0.0f : (a > 1.0f ? 1.0f : a);
	col[0] = rgb[0] * a;
	col[1] = rgb[1] * a;
	col[2] = rgb[2] * a;
	col[3] = a;
	wlr_scene_rect_set_color(r, col);
}

/* ---------------------------------------------------------------- camera */

static CamState
cam_goal(Monitor *m)
{
	return m->cam.tweening ? m->cam.to : m->cam.cur;
}

static void
cam_use_curve(Monitor *m, Curve c)
{
	m->cam.curve = c;
}

static double
system_fit_zoom(Monitor *m, Body *b)
{
	double reach = b->ext > b->r ? b->ext : b->r;
	double side = MIN(m->w.width, m->w.height);
	double z;

	if (!cfg.focus_fit)
		return cam_goal(m).zoom;
	z = cfg.focus_fit_ratio * side / (2.0 * (reach + 40.0));
	if (z > 0.8)
		z = 1.0;   /* a lone window is shown pixel-exact */
	return clampd(z, cfg.zoom_min, cfg.zoom_max);
}

/* The body the camera should follow when `b` is focused */
static Body *
follow_target(Monitor *m, Body *b)
{
	return (!b->parent || uni_child_count(m->uni, b) > 0) ? b : b->parent;
}

static void
world_fly_to(Monitor *m, Body *b, double now, bool refit)
{
	CamState to = cam_goal(m);
	Body *f;

	if (!b || !uni_contains(m->uni, b))
		return;
	m->overview = false;
	f = follow_target(m, b);
	to.dist = cfg.camera_distance;
	if (refit)
		to.zoom = system_fit_zoom(m, f);
	if (m->mode == ModeSpace) {
		to.pitch = M_PI / 2.0;
		to.yaw = 0.0;
	}
	cam_use_curve(m, cfg.animation_curve_camera);
	cam_follow(&m->cam, f, now, cfg.animation_duration_camera, &to);
	wake_monitor(m);
}

static void
world_set_mode(Monitor *m, int mode, double now)
{
	CamState to = cam_goal(m);

	if (mode == m->mode)
		return;
	if (mode == ModeOrbital) {
		m->saved2d = to;
		to.pitch = DEG2RAD(cfg.orbital_pitch);
		to.yaw = DEG2RAD(cfg.orbital_yaw);
		if (m->saved3d.dist > 0.0) {
			to.pitch = m->saved3d.pitch;
			to.yaw = m->saved3d.yaw;
		}
	} else {
		m->saved3d = to;
		to.pitch = M_PI / 2.0;
		to.yaw = 0.0;
	}
	to.dist = cfg.camera_distance;
	m->mode = mode;
	m->mode_dir = mode == ModeOrbital ? 1 : -1;
	m->mode_t0 = now;
	m->mode_dur = cfg.animation_duration_mode;
	cam_use_curve(m, cfg.animation_curve_mode);
	cam_begin(&m->cam, &to, m->cam.follow, now, cfg.animation_duration_mode);
	wake_monitor(m);
	ipc_event_mode(m);
}

/* User takes over the camera: stop following */
static void
world_cam_manual(Monitor *m)
{
	CamState cur = m->cam.cur;

	cam_release(&m->cam);
	m->cam.cur = cur;
	m->cam.to = cur;
	m->overview = false;
	m->pan_coast = false;
}

static void
world_cam_nudge(Monitor *m, CamState to, double now, double dur)
{
	cam_use_curve(m, cfg.animation_curve_camera);
	if (m->cam.follow)
		cam_begin(&m->cam, &to, m->cam.follow, now, dur);
	else
		cam_goto(&m->cam, &to, now, dur);
	wake_monitor(m);
}

static void
world_zoom(Monitor *m, double factor, double now)
{
	CamState to = cam_goal(m);

	to.zoom = clampd(to.zoom * factor, cfg.zoom_min, cfg.zoom_max);
	world_cam_nudge(m, to, now, MAX(60, cfg.animation_duration_zoom));
}

/* After zoom_min / zoom_max changed */
static void
world_clamp_zoom(Monitor *m, double now)
{
	CamState to = cam_goal(m);
	int t;

	if (to.zoom < cfg.zoom_min || to.zoom > cfg.zoom_max) {
		to.zoom = clampd(to.zoom, cfg.zoom_min, cfg.zoom_max);
		world_cam_nudge(m, to, now, MAX(60, cfg.animation_duration_zoom));
	}
	if (m->saved3d.dist > 0.0)
		m->saved3d.zoom = clampd(m->saved3d.zoom, cfg.zoom_min, cfg.zoom_max);
	if (m->saved2d.dist > 0.0)
		m->saved2d.zoom = clampd(m->saved2d.zoom, cfg.zoom_min, cfg.zoom_max);
	for (t = 0; t < CFG_MAX_TAGS; t++) {
		TagState *ts = m->tags[t];

		if (!ts || t == m->tag)
			continue;
		ts->cam.cur.zoom = clampd(ts->cam.cur.zoom, cfg.zoom_min, cfg.zoom_max);
		ts->cam.to.zoom = clampd(ts->cam.to.zoom, cfg.zoom_min, cfg.zoom_max);
		if (ts->saved3d.dist > 0.0)
			ts->saved3d.zoom = clampd(ts->saved3d.zoom, cfg.zoom_min, cfg.zoom_max);
		if (ts->saved2d.dist > 0.0)
			ts->saved2d.zoom = clampd(ts->saved2d.zoom, cfg.zoom_min, cfg.zoom_max);
	}
}

static void
world_fly(Monitor *m, double fwd, double right, double up, double now)
{
	CamState to;
	double step = cfg.fly_step / MAX(0.05, cam_goal(m).zoom);
	double sy, cy;

	world_cam_manual(m);
	to = m->cam.cur;
	sy = sin(to.yaw);
	cy = cos(to.yaw);
	to.target.x += (right * cy - fwd * sy) * step;
	to.target.z += (-right * sy - fwd * cy) * step;
	if (m->mode == ModeOrbital)
		to.target.y += up * step;
	world_cam_nudge(m, to, now, MAX(0, cfg.animation_duration_fly));
}

static void
world_rotate(Monitor *m, double dyaw, double dpitch, double now)
{
	CamState to;

	if (m->mode != ModeOrbital)
		return;
	to = cam_goal(m);
	to.yaw += DEG2RAD(dyaw * cfg.rotate_step);
	to.pitch = clampd(to.pitch + DEG2RAD(dpitch * cfg.rotate_step), DEG2RAD(6.0), DEG2RAD(89.0));
	world_cam_nudge(m, to, now, MAX(0, cfg.animation_duration_fly));
}

/* Zooms out so that every system of the monitor is visible */
static void
world_overview(Monitor *m, double now)
{
	double minx = 1e30, maxx = -1e30, minz = 1e30, maxz = -1e30, zx, zz;
	CamState to;
	int i, roots = 0;

	for (i = 0; i < m->uni->n; i++) {
		const Body *b = m->uni->bodies[i];
		double reach = b->ext > b->r ? b->ext : b->r;

		if (b->parent)
			continue;
		roots++;
		minx = MIN(minx, b->pos.x - reach);
		maxx = MAX(maxx, b->pos.x + reach);
		minz = MIN(minz, b->pos.z - reach);
		maxz = MAX(maxz, b->pos.z + reach);
	}
	if (!roots)
		return;
	world_cam_manual(m);
	to = m->cam.cur;
	to.target = v3((minx + maxx) / 2.0, 0.0, (minz + maxz) / 2.0);
	zx = 0.9 * m->w.width / (maxx - minx + 80.0);
	zz = 0.9 * m->w.height / (maxz - minz + 80.0);
	to.zoom = clampd(MIN(zx, zz), cfg.zoom_min, 1.0);
	to.dist = cfg.camera_distance;
	if (m->mode == ModeSpace) {
		to.pitch = M_PI / 2.0;
		to.yaw = 0.0;
	}
	cam_use_curve(m, cfg.animation_curve_camera);
	cam_goto(&m->cam, &to, now, cfg.animation_duration_camera);
	m->overview = true;
	wake_monitor(m);
}

/* ----------------------------------------------------- body bookkeeping */

static Client *
body_client(Body *b)
{
	return b ? (Client *)b->user : NULL;
}

static Body *
world_pick_system(Monitor *m)
{
	Body *best = NULL;
	double best_d = 1e30, vx0 = m->w.x - m->m.x, vy0 = m->w.y - m->m.y;
	double W = m->w.width, H = m->w.height;
	int i;

	for (i = 0; i < m->uni->n; i++) {
		Body *b = m->uni->bodies[i];
		double sx, sy, sc, dp, reach, nx, ny;

		if (b->parent || !world_project(m, b->pos, &sx, &sy, &sc, &dp))
			continue;
		reach = (b->ext > b->r ? b->ext : b->r) * sc;
		nx = clampd(sx, vx0, vx0 + W);
		ny = clampd(sy, vy0, vy0 + H);
		if (hypot(sx - nx, sy - ny) > reach)
			continue;
		if (hypot(sx - (vx0 + W / 2.0), sy - (vy0 + H / 2.0)) < best_d) {
			best_d = hypot(sx - (vx0 + W / 2.0), sy - (vy0 + H / 2.0));
			best = b;
		}
	}
	return best;
}

static void
world_attach_client(Client *c, double now)
{
	Monitor *m = c->mon;
	Body *parent = NULL, *b;
	const char *role = c->role_rule ? c->role_rule : "auto";
	V3 pos = v3(0, 0, 0), target;
	double w = c->geom.width, h = c->geom.height;
	TagState *ts;
	Universe *u;
	bool shown;

	if (!m || c->body)
		return;
	if (c->tag < 0 || c->tag >= CFG_MAX_TAGS)
		c->tag = m->tag;
	if (!(ts = tag_ensure(m, c->tag)))
		return;
	u = ts->uni;
	shown = c->tag == m->tag;
	target = shown ? m->cam.cur.target : ts->cam.cur.target;
	target.y = 0.0;
	if (!strcmp(role, "planet") || !strcmp(role, "star")) {
		parent = NULL;
	} else if (shown && (cfg.follow_new_windows || !strcmp(role, "satellite"))) {
		/* camera locked on a system: join it */
		if (m->cam.follow && uni_contains(u, m->cam.follow))
			parent = m->cam.follow;
		else
			parent = world_pick_system(m);
	} else if (!shown && ts->cam.follow && uni_contains(u, ts->cam.follow) &&
			(cfg.follow_new_windows || !strcmp(role, "satellite"))) {
		parent = ts->cam.follow;
	}
	if (!parent)
		pos = uni_find_free_rect_spot(u, target, w, h);
	b = uni_add(u, c, w, h, parent, pos);
	if (!b)
		return;
	c->body = b;
	if (!strcmp(role, "star"))
		uni_set_kind(u, b, BODY_STAR);
	c->born_ms = shown ? now : 0.0;
	c->k_dirty = true;
	if (!shown)
		return;
	if (!parent)
		world_fly_to(m, b, now, true);
	else
		world_fly_to(m, parent, now, true);
}

static void
world_detach_client(Client *c)
{
	Monitor *m = c->mon;
	TagState *ts;

	if (!c->body || !m)
		return;
	ts = m->tags[c->tag];
	if (c->tag == m->tag) {
		if (m->cam.follow == c->body)
			m->cam.follow = NULL;
		if (m->focus_body == c->body)
			m->focus_body = NULL;
		if (m->attach_probe == c->body)
			m->attach_probe = NULL;
	} else if (ts) {
		/* the tag is not shown: its saved view must not point at the removed body */
		if (ts->cam.follow == c->body)
			ts->cam.follow = NULL;
		if (ts->focus_body == c->body)
			ts->focus_body = NULL;
	}
	if (m->tag_anim && m->tag_prev_cam.follow == c->body)
		m->tag_prev_cam.follow = NULL;
	uni_remove(client_uni(c), c->body);
	c->body = NULL;
	wake_monitor(m);
}

/* ------------------------------------------------------- colour transitions */

typedef struct {
	float from[4], to[4], cur[4];
	double t0;
	bool init, active;
} ColorFade;

static ColorFade root_fade, stars_fade;

/* The colour shown right now */
static const float *
color_fade_value(ColorFade *f, const float *target)
{
	if (!f->init) {
		memcpy(f->from, target, sizeof(f->from));
		memcpy(f->to, target, sizeof(f->to));
		memcpy(f->cur, target, sizeof(f->cur));
		f->init = true;
	}
	return f->cur;
}

/* Starts moving from what is shown now to `target` */
static void
color_fade_to(ColorFade *f, const float *target, double now)
{
	color_fade_value(f, target);
	if (!memcmp(f->to, target, sizeof(f->to)))
		return;
	memcpy(f->from, f->cur, sizeof(f->from));
	memcpy(f->to, target, sizeof(f->to));
	f->t0 = now;
	f->active = cfg.animation_duration_color > 0;
	if (!f->active)
		memcpy(f->cur, f->to, sizeof(f->cur));
}

/* Advances the transition; true while the colour is still on its way */
static bool
color_fade_tick(ColorFade *f, double now)
{
	double p, e;
	int i;

	if (!f->active)
		return false;
	p = (now - f->t0) / (double)MAX(1, cfg.animation_duration_color);
	if (p >= 1.0) {
		memcpy(f->cur, f->to, sizeof(f->cur));
		f->active = false;
		return false;
	}
	e = curve_eval(&cfg.animation_curve_color, p < 0.0 ? 0.0 : p);
	for (i = 0; i < 4; i++)
		f->cur[i] = (float)(f->from[i] + (f->to[i] - f->from[i]) * e);
	return true;
}

static float root_shown[4];                /* what root_bg shows now */

/* ---------------------------------------------------------------- stars */

/* The colour the stars fade towards */
static const float *
stars_goal(void)
{
	static float g[4];

	memcpy(g, cfg.star_color, sizeof(g));
	if (!cfg.starfield)
		g[3] = 0.0f;
	return g;
}

/* How many stars a monitor needs now */
static int
stars_wanted(void)
{
	const float *sc = color_fade_value(&stars_fade, stars_goal());

	if (cfg.star_count <= 0 || (!cfg.starfield && sc[3] <= 0.003f && !stars_fade.active))
		return 0;
	return MIN(cfg.star_count, 2000);
}

static void
stars_rebuild(Monitor *m)
{
	int i, n = stars_wanted();
	uint32_t seed = 2463534242u;
	const float *sc;

	for (i = 0; i < m->nstars; i++)
		if (m->stars[i].rect)
			wlr_scene_node_destroy(&m->stars[i].rect->node);
	free(m->stars);
	m->stars = NULL;
	m->nstars = 0;
	if (!n || !m->star_tree)
		return;
	m->stars = calloc((size_t)n, sizeof(StarDot));
	if (!m->stars)
		return;
	sc = color_fade_value(&stars_fade, stars_goal());
	memcpy(m->star_shown, sc, sizeof(m->star_shown));
	for (i = 0; i < n; i++) {
		StarDot *s = &m->stars[i];
		float col[4];
		float a;

		seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
		s->x = (seed & 0xffff) / 65536.0;
		seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
		s->y = (seed & 0xffff) / 65536.0;
		seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
		s->depth = 0.03f + 0.25f * ((seed & 0xff) / 255.0f) * ((seed & 0xff) / 255.0f);
		s->size = s->depth > 0.18f ? 2.0f : 1.0f;
		s->bright = 0.25f + 0.75f * (s->depth / 0.28f);
		a = (s->bright < 1.0f ? s->bright : 1.0f) * sc[3];
		col[0] = sc[0] * a;
		col[1] = sc[1] * a;
		col[2] = sc[2] * a;
		col[3] = a;
		s->rect = wlr_scene_rect_create(m->star_tree, (int)s->size, (int)s->size, col);
	}
	m->nstars = n;
	m->star_key[0] = 1e30;
}

static void
stars_recolor(Monitor *m)
{
	const float *sc = color_fade_value(&stars_fade, stars_goal());
	int i;

	for (i = 0; i < m->nstars; i++) {
		StarDot *s = &m->stars[i];
		float a = (s->bright < 1.0f ? s->bright : 1.0f) * sc[3], col[4];

		if (!s->rect)
			continue;
		col[0] = sc[0] * a;
		col[1] = sc[1] * a;
		col[2] = sc[2] * a;
		col[3] = a;
		wlr_scene_rect_set_color(s->rect, col);
	}
	memcpy(m->star_shown, sc, sizeof(m->star_shown));
}

static void
stars_update(Monitor *m, double now)
{
	double key[5];
	double W = m->m.width, H = m->m.height, ox, oy;
	int i;

	tag_blend_view(m, now, &key[0], &key[1], &key[2], &key[3], &key[4]);

	if (!m->nstars || W <= 0 || H <= 0)
		return;
	if (!memcmp(key, m->star_key, sizeof(key)) && m->star_w == m->m.width)
		return;
	memcpy(m->star_key, key, sizeof(key));
	m->star_w = m->m.width;
	ox = -(key[0] * key[4] + key[2] * W * 1.6) * cfg.star_parallax;
	oy = -(key[1] * key[4] + (key[3] - M_PI / 2.0) * H * 1.6) * cfg.star_parallax;
	for (i = 0; i < m->nstars; i++) {
		StarDot *s = &m->stars[i];
		double x = s->x * W + ox * s->depth;
		double y = s->y * H + oy * s->depth;
		int ix, iy;

		x -= W * floor(x / W);
		y -= H * floor(y / H);
		if (x < 0)
			x += W;
		if (y < 0)
			y += H;
		ix = (int)x;
		iy = (int)y;
		if (ix == s->ix && iy == s->iy)
			continue;
		s->ix = ix;
		s->iy = iy;
		wlr_scene_node_set_position(&s->rect->node, ix, iy);
	}
}

/* ----------------------------------------------------------- orbit rings */

typedef struct {
	struct wlr_buffer base;
	uint32_t *px;
	size_t stride;
	int *rects;              /* areas painted last time (x0, y0, x1, y1) */
	int nrects, rects_cap;
} PixBuf;

static void
pixbuf_destroy(struct wlr_buffer *b)
{
	PixBuf *p = wl_container_of(b, p, base);

	free(p->px);
	free(p->rects);
	free(p);
}

static bool
pixbuf_begin(struct wlr_buffer *b, uint32_t flags, void **data, uint32_t *format, size_t *stride)
{
	PixBuf *p = wl_container_of(b, p, base);

	(void)flags;
	*data = p->px;
	*format = DRM_FORMAT_ARGB8888;
	*stride = p->stride;
	return true;
}

static void
pixbuf_end(struct wlr_buffer *b)
{
	(void)b;
}

static const struct wlr_buffer_impl pixbuf_impl = {
	.destroy = pixbuf_destroy,
	.begin_data_ptr_access = pixbuf_begin,
	.end_data_ptr_access = pixbuf_end,
};

static PixBuf *
pixbuf_create(int w, int h)
{
	PixBuf *p = calloc(1, sizeof(*p));

	if (!p)
		return NULL;
	p->stride = (size_t)w * 4;
	p->px = calloc((size_t)w * (size_t)h, 4);
	if (!p->px) {
		free(p);
		return NULL;
	}
	wlr_buffer_init(&p->base, &pixbuf_impl, w, h);
	return p;
}

/* Paints one segment with a soft edge using single-precision math */
static void
raster_segment(PixBuf *p, double x0, double y0, double x1, double y1, double half,
		const float *rgb, float alpha)
{
	int w = p->base.width, h = p->base.height;
	int minx = (int)floor(MIN(x0, x1) - half - 1), maxx = (int)ceil(MAX(x0, x1) + half + 1);
	int miny = (int)floor(MIN(y0, y1) - half - 1), maxy = (int)ceil(MAX(y0, y1) + half + 1);
	float fx0 = (float)x0, fy0 = (float)y0;
	float dx = (float)(x1 - x0), dy = (float)(y1 - y0), len2 = dx * dx + dy * dy;
	float fhalf = (float)half, falpha = alpha * 255.0f;
	float cr = rgb[0], cg = rgb[1], cb = rgb[2];
	size_t row = p->stride / 4;
	int x, y;

	minx = MAX(minx, 0);
	miny = MAX(miny, 0);
	maxx = MIN(maxx, w - 1);
	maxy = MIN(maxy, h - 1);
	for (y = miny; y <= maxy; y++) {
		uint32_t *dst = &p->px[(size_t)y * row + (size_t)minx];
		float py = (float)(y + 0.5) - fy0;

		for (x = minx; x <= maxx; x++, dst++) {
			float px = (float)(x + 0.5) - fx0;
			float t = len2 > 1e-9f ? (px * dx + py * dy) / len2 : 0.0f;
			float ex, ey, cov;
			uint32_t a, old_a, r, g, b;

			t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
			ex = px - t * dx;
			ey = py - t * dy;
			cov = fhalf + 0.5f - sqrtf(ex * ex + ey * ey);
			if (cov <= 0.0f)
				continue;
			cov = cov > 1.0f ? 1.0f : cov;
			a = (uint32_t)(cov * falpha + 0.5f);
			old_a = *dst >> 24;
			if (a <= old_a)
				continue;
			r = (uint32_t)(cr * (float)a + 0.5f);
			g = (uint32_t)(cg * (float)a + 0.5f);
			b = (uint32_t)(cb * (float)a + 0.5f);
			*dst = (a << 24) | (r << 16) | (g << 8) | b;
		}
	}
}

static void
pixbuf_clear_rect(PixBuf *p, int minx, int miny, int maxx, int maxy)
{
	size_t row = p->stride / 4;
	int y, bytes;

	if (minx > maxx || miny > maxy)
		return;
	bytes = (maxx - minx + 1) * 4;
	for (y = miny; y <= maxy; y++)
		memset(&p->px[(size_t)y * row + (size_t)minx], 0, (size_t)bytes);
}

/* Erases what was painted into this texture last time */
static void
pixbuf_clear_old(PixBuf *p)
{
	int i;

	for (i = 0; i < p->nrects; i++) {
		int *r = &p->rects[i * 4];

		pixbuf_clear_rect(p, r[0], r[1], r[2], r[3]);
	}
	p->nrects = 0;
}

/* Remembers a rectangle to erase on the next reuse */
static void
pixbuf_record_rect(PixBuf *p, int minx, int miny, int maxx, int maxy)
{
	int *r;

	if (minx > maxx || miny > maxy || p->nrects >= p->rects_cap)
		return;
	r = &p->rects[p->nrects++ * 4];
	r[0] = minx; r[1] = miny; r[2] = maxx; r[3] = maxy;
}

static bool ring_instant;
static bool ring_force_cpu;
static int ring_cpu_budget;

#define RING_SEG_MIN 48
#define RING_CPU_BUDGET 6     /* perspective rings redrawn per frame */
#define RING_SEG_MAX 1200

static Ring *
ring_find(Monitor *m, int parent_id, int child_id)
{
	Ring *r;

	wl_list_for_each(r, &m->rings, link)
		if (r->parent_id == parent_id && r->child_id == child_id)
			return r;
	return NULL;
}

static void
ring_destroy(Ring *r)
{
	if (r->line)
		wlr_scene_node_destroy(&r->line->node);
	if (r->glow)
		wlr_scene_node_destroy(&r->glow->node);
	if (r->cpu)
		wlr_scene_node_destroy(&r->cpu->node);
	if (r->cpu_pool[0])
		wlr_buffer_drop(r->cpu_pool[0]);
	if (r->cpu_pool[1])
		wlr_buffer_drop(r->cpu_pool[1]);
	wl_list_remove(&r->link);
	free(r);
}

/* Takes the next pooled texture, resizing it only when the ring's box changes.
 * Two textures alternate so the scene never reads a buffer being painted. */
static PixBuf *
ring_pool_acquire(Ring *r, int w, int h, int nseg)
{
	int slot = 1 - r->cpu_cur;
	PixBuf *p = NULL;

	if (r->cpu_pool[slot]) {
		p = wl_container_of(r->cpu_pool[slot], p, base);
		if (p->base.width != w || p->base.height != h) {
			wlr_buffer_drop(r->cpu_pool[slot]);
			r->cpu_pool[slot] = NULL;
			p = NULL;
		}
	}
	if (!p) {
		p = pixbuf_create(w, h);
		if (!p)
			return NULL;
		r->cpu_pool[slot] = &p->base;
	}
	if (p->rects_cap < nseg) {
		int *nr = realloc(p->rects, sizeof(int) * 4 * (size_t)nseg);

		if (!nr)
			return NULL;
		p->rects = nr;
		p->rects_cap = nseg;
	}
	r->cpu_cur = slot;
	return p;
}

static Ring *
ring_get(Monitor *m, int parent_id, int child_id)
{
	Ring *r = ring_find(m, parent_id, child_id);

	if (r)
		return r;
	r = ecalloc(1, sizeof(*r));
	r->parent_id = parent_id;
	r->child_id = child_id;
	wl_list_insert(&m->rings, &r->link);
	return r;
}

static void
ring_hide_cpu(Ring *r)
{
	if (r->cpu)
		wlr_scene_node_set_enabled(&r->cpu->node, 0);
}

static void
ring_hide_gpu(Ring *r)
{
	if (r->line)
		wlr_scene_node_set_enabled(&r->line->node, 0);
	if (r->glow)
		wlr_scene_node_set_enabled(&r->glow->node, 0);
}

/* Circle ring on the GPU (used for the top-down view) */
static void
ring_draw_gpu(Monitor *m, Ring *r, double cx, double cy, double rad, float a)
{
	int th = MAX(1, (int)lround(cfg.orbit_thickness));
	int R = (int)lround(rad), D;
	float base[4] = { cfg.orbit_color[0], cfg.orbit_color[1], cfg.orbit_color[2], cfg.orbit_color[3] };
	float line_a = (float)cfg.orbit_opacity * a * base[3];

	ring_hide_cpu(r);
	if (R < 2 || R > 12000) {
		ring_hide_gpu(r);
		return;
	}
	{
		double W = m->m.width, H = m->m.height;
		double margin = th + (cfg.orbit_glow ? cfg.orbit_glow_width : 0.0) + 2.0;
		double nx = cx < 0 ? -cx : (cx > W ? cx - W : 0.0), ny = cy < 0 ? -cy : (cy > H ? cy - H : 0.0);
		double fx = MAX(fabs(cx), fabs(cx - W)), fy = MAX(fabs(cy), fabs(cy - H));

		if (R + margin < sqrt(nx * nx + ny * ny) || R - margin > sqrt(fx * fx + fy * fy)) {
			ring_hide_gpu(r);
			return;
		}
	}
	if (cfg.orbit_glow && cfg.orbit_glow_width > 0.5) {
		int gw = MAX(2, (int)lround(cfg.orbit_glow_width));
		int GR = R + gw / 2;

		D = 2 * GR;
		if (!r->glow)
			r->glow = wlr_scene_rect_create(m->space_tree, D, D, base);
		wlr_scene_node_set_enabled(&r->glow->node, 1);
		wlr_scene_node_set_position(&r->glow->node, (int)lround(cx) - GR, (int)lround(cy) - GR);
		wlr_scene_rect_set_size(r->glow, D, D);
		wlr_scene_rect_set_corner_radius(r->glow, GR);
		wlr_scene_rect_set_clipped_region(r->glow, (struct clipped_region){
			.corners = corner_radii_all(MAX(0, GR - gw)),
			.area = { gw, gw, MAX(0, D - 2 * gw), MAX(0, D - 2 * gw) } });
		rect_set_rgba(r->glow, base, (float)cfg.orbit_glow_opacity * a * base[3]);
	} else if (r->glow) {
		wlr_scene_node_set_enabled(&r->glow->node, 0);
	}
	{
		int OR = R + th / 2;
		D = 2 * OR;
		if (!r->line)
			r->line = wlr_scene_rect_create(m->space_tree, D, D, base);
		wlr_scene_node_set_enabled(&r->line->node, 1);
		wlr_scene_node_set_position(&r->line->node, (int)lround(cx) - OR, (int)lround(cy) - OR);
		wlr_scene_rect_set_size(r->line, D, D);
		wlr_scene_rect_set_corner_radius(r->line, OR);
		wlr_scene_rect_set_clipped_region(r->line, (struct clipped_region){
			.corners = corner_radii_all(MAX(0, OR - th)),
			.area = { th, th, MAX(0, D - 2 * th), MAX(0, D - 2 * th) } });
		rect_set_rgba(r->line, base, line_a);
	}
}

/* Clips the camera-space segment a-b against the near plane z = znear */
static bool
clip_near(double *ax, double *ay, double *az, double *bx, double *by, double *bz, double znear)
{
	if (*az < znear && *bz < znear)
		return false;
	if (*az < znear) {
		double t = (znear - *az) / (*bz - *az);

		*ax += (*bx - *ax) * t;
		*ay += (*by - *ay) * t;
		*az = znear;
	} else if (*bz < znear) {
		double t = (znear - *bz) / (*az - *bz);

		*bx += (*ax - *bx) * t;
		*by += (*ay - *by) * t;
		*bz = znear;
	}
	return true;
}

/* Liang-Barsky: clips a screen segment to the rectangle */
static bool
clip_rect(double *x0, double *y0, double *x1, double *y1, double rx0, double ry0, double rx1,
		double ry1)
{
	double dx = *x1 - *x0, dy = *y1 - *y0, t0 = 0.0, t1 = 1.0;
	double p[4] = { -dx, dx, -dy, dy };
	double q[4] = { *x0 - rx0, rx1 - *x0, *y0 - ry0, ry1 - *y0 };
	int i;

	for (i = 0; i < 4; i++) {
		if (fabs(p[i]) < 1e-12) {
			if (q[i] < 0.0)
				return false;
		} else {
			double t = q[i] / p[i];

			if (p[i] < 0.0) {
				if (t > t1)
					return false;
				if (t > t0)
					t0 = t;
			} else {
				if (t < t0)
					return false;
				if (t < t1)
					t1 = t;
			}
		}
	}
	{
		double nx0 = *x0 + t0 * dx, ny0 = *y0 + t0 * dy, nx1 = *x0 + t1 * dx, ny1 = *y0 + t1 * dy;

		*x0 = nx0; *y0 = ny0; *x1 = nx1; *y1 = ny1;
	}
	return true;
}

/* Rounds to nearest like lround(), without a libm call in the hot path */
static inline uint32_t
ring_key_num(double v)
{
	return (uint32_t)(int32_t)(v >= 0.0 ? v + 0.5 : v - 0.5);
}

/* Perspective ring */
static void
ring_draw_cpu(Monitor *m, Ring *r, Body *parent, double radius, float a)
{
	static double vx[RING_SEG_MAX + 1], vy[RING_SEG_MAX + 1], vz[RING_SEG_MAX + 1];
	static double sx0[RING_SEG_MAX], sy0[RING_SEG_MAX], sx1[RING_SEG_MAX], sy1[RING_SEG_MAX];
	static double sz[RING_SEG_MAX];
	static bool seg[RING_SEG_MAX];
	double inc = DEG2RAD(m->uni->p.inclination);
	double minx = 1e30, miny = 1e30, maxx = -1e30, maxy = -1e30, zmin = 1e30, zmax = -1e30;
	double cx, cy, cs, depth, vx0, vy0, vx1, vy1, ox, oy, focal, znear;
	double glow_w = cfg.orbit_glow ? cfg.orbit_glow_width : 0.0;
	uint32_t key = 2166136261u;
	int i, n, w, h, any = 0, pad;
	V3 eye, br, bu, bf;
	bool have_center;

	ring_hide_gpu(r);
	have_center = world_project(m, parent->pos, &cx, &cy, &cs, &depth);
	n = have_center ? (int)clampd(ceil(2.0 * M_PI * radius * cs / 16.0), RING_SEG_MIN, RING_SEG_MAX)
		: 240;
	mon_center(m, &cx, &cy);
	cam_basis(&m->cam, &eye, &br, &bu, &bf);
	focal = m->cam.cur.zoom * m->cam.cur.dist;
	znear = m->cam.cur.dist * 0.03 + 1.0;
	for (i = 0; i <= n; i++) {
		double ang = 2.0 * M_PI * (i % n) / n;
		V3 p = v3_add(parent->pos, v3(radius * cos(ang), radius * sin(ang) * sin(inc),
			radius * sin(ang) * cos(inc)));
		V3 v = v3_sub(p, eye);

		vx[i] = v3_dot(v, br);
		vy[i] = v3_dot(v, bu);
		vz[i] = v3_dot(v, bf);
	}
	pad = (ring_force_cpu || tag_slide_clip(m)) ? 0 : (int)ceil(glow_w / 2.0 + cfg.orbit_thickness) + 3;
	vx0 = -pad;
	vy0 = -pad;
	vx1 = m->m.width + pad;
	vy1 = m->m.height + pad;
	for (i = 0; i < n; i++) {
		double ax = vx[i], ay = vy[i], az = vz[i], bx = vx[i + 1], by = vy[i + 1], bz = vz[i + 1];
		double x0, y0, x1, y1;

		seg[i] = false;
		if (!clip_near(&ax, &ay, &az, &bx, &by, &bz, znear))
			continue;
		x0 = cx + ax * focal / az;
		y0 = cy - ay * focal / az;
		x1 = cx + bx * focal / bz;
		y1 = cy - by * focal / bz;
		if (!clip_rect(&x0, &y0, &x1, &y1, vx0, vy0, vx1, vy1))
			continue;
		sx0[i] = x0; sy0[i] = y0; sx1[i] = x1; sy1[i] = y1;
		sz[i] = (az + bz) / 2.0;
		seg[i] = true;
		any = 1;
		minx = MIN(minx, MIN(x0, x1));
		maxx = MAX(maxx, MAX(x0, x1));
		miny = MIN(miny, MIN(y0, y1));
		maxy = MAX(maxy, MAX(y0, y1));
		zmin = MIN(zmin, sz[i]);
		zmax = MAX(zmax, sz[i]);
	}
	if (!any || minx > maxx) {
		ring_hide_cpu(r);
		return;
	}
	ox = floor(MAX(minx - pad, vx0));
	oy = floor(MAX(miny - pad, vy0));
	w = MAX(2, (int)ceil(MIN(maxx + pad, vx1) - ox));
	h = MAX(2, (int)ceil(MIN(maxy + pad, vy1) - oy));

	for (i = 0; i < n; i++) {
		if (!seg[i])
			continue;
		key = (key ^ ring_key_num(sx0[i] * 2.0)) * 16777619u;
		key = (key ^ ring_key_num(sy0[i] * 2.0)) * 16777619u;
		key = (key ^ ring_key_num(sx1[i] * 2.0)) * 16777619u;
		key = (key ^ ring_key_num(sy1[i] * 2.0)) * 16777619u;
	}
	key ^= (uint32_t)w * 31u + (uint32_t)h + (uint32_t)n;
	{
		/* the cached texture also depends on the style, so a reload redraws it */
		double style[9] = { cfg.orbit_color[0], cfg.orbit_color[1], cfg.orbit_color[2],
			cfg.orbit_color[3], cfg.orbit_opacity, cfg.orbit_thickness, glow_w,
			cfg.orbit_glow_opacity, 1.0 };
		int si;

		for (si = 0; si < 9; si++)
			key = (key ^ ring_key_num(style[si] * 1000.0)) * 16777619u;
	}

	if (!r->cpu || key != (uint32_t)r->cpu_serial) {
		PixBuf *pb;
		float rgb[3] = { cfg.orbit_color[0], cfg.orbit_color[1], cfg.orbit_color[2] };
		float line_a = (float)cfg.orbit_opacity * cfg.orbit_color[3];
		float glow_a = (float)cfg.orbit_glow_opacity * cfg.orbit_color[3];
		double half = MAX(0.5, cfg.orbit_thickness / 2.0);
		double glow_half = glow_w > 0.5 ? glow_w / 2.0 : 0.0;
		double clear_half = MAX(half, glow_half);
		double zspan = zmax - zmin;
		double near_f[RING_SEG_MAX];

		if (ring_cpu_budget <= 0) {
			m->rings_pending = true;
			if (r->cpu)
				wlr_scene_node_set_enabled(&r->cpu->node, 1);
			return;
		}
		ring_cpu_budget--;
		if (!(pb = ring_pool_acquire(r, w, h, n)))
			return;
		/* erase the previous drawing, then paint the new one into the reused texture */
		pixbuf_clear_old(pb);
		for (i = 0; i < n; i++) {
			double x0, y0, x1, y1;
			int cx0, cy0, cx1, cy1;

			if (!seg[i])
				continue;
			x0 = sx0[i] - ox; y0 = sy0[i] - oy;
			x1 = sx1[i] - ox; y1 = sy1[i] - oy;
			cx0 = MAX((int)floor(MIN(x0, x1) - clear_half - 1), 0);
			cy0 = MAX((int)floor(MIN(y0, y1) - clear_half - 1), 0);
			cx1 = MIN((int)ceil(MAX(x0, x1) + clear_half + 1), w - 1);
			cy1 = MIN((int)ceil(MAX(y0, y1) + clear_half + 1), h - 1);
			if (cx0 <= cx1 && cy0 <= cy1) {
				pixbuf_clear_rect(pb, cx0, cy0, cx1, cy1);
				pixbuf_record_rect(pb, cx0, cy0, cx1, cy1);
			}
			near_f[i] = 1.0;
			if (zspan > 1.0)
				near_f[i] = 1.0 - (sz[i] - zmin) / zspan;
			near_f[i] = 0.4 + 0.6 * near_f[i];
		}
		if (glow_w > 0.5) {
			for (i = 0; i < n; i++) {
				if (!seg[i])
					continue;
				raster_segment(pb, sx0[i] - ox, sy0[i] - oy, sx1[i] - ox, sy1[i] - oy,
					glow_half, rgb, glow_a * (float)near_f[i]);
			}
		}
		for (i = 0; i < n; i++) {
			if (!seg[i])
				continue;
			raster_segment(pb, sx0[i] - ox, sy0[i] - oy, sx1[i] - ox, sy1[i] - oy,
				half, rgb, line_a * (float)near_f[i]);
		}
		if (!r->cpu)
			r->cpu = wlr_scene_buffer_create(m->space_tree, &pb->base);
		else
			wlr_scene_buffer_set_buffer(r->cpu, &pb->base);
		r->cpu_serial = (int)key;
	}
	if (!r->cpu)
		return;
	wlr_scene_node_set_enabled(&r->cpu->node, 1);
	wlr_scene_node_set_position(&r->cpu->node, (int)ox, (int)oy);
	wlr_scene_buffer_set_dest_size(r->cpu, w, h);
	wlr_scene_buffer_set_opacity(r->cpu, a);
}

static void
ring_update(Monitor *m, Body *parent, Body *child, double radius, double dt, double now)
{
	Ring *r = ring_get(m, parent->id, child ? child->id : 0);
	double step = dt * 1000.0 / MAX(60, cfg.animation_duration_orbit);
	double sx, sy, sc, depth;
	bool topdown;
	float a;

	(void)now;
	r->seen = true;
	if (ring_instant)
		r->alpha = 1.0f;
	r->alpha = (float)MIN(1.0, r->alpha + step);
	a = (float)curve_eval(&cfg.animation_curve_opafadein, r->alpha);
	topdown = fabs(m->cam.cur.pitch - M_PI / 2.0) < 0.004 && fabs(m->uni->p.inclination) < 0.01;
	if (topdown && !ring_force_cpu && !tag_slide_clip(m) &&
			world_project(m, parent->pos, &sx, &sy, &sc, &depth))
		ring_draw_gpu(m, r, sx, sy, radius * sc, a);
	else
		ring_draw_cpu(m, r, parent, radius, a);
}

static void
rings_frame(Monitor *m, double dt, double now)
{
	Ring *r, *tmp;
	int i;

	ring_cpu_budget = ring_force_cpu ? 1 << 20 : RING_CPU_BUDGET;
	ring_instant = m->rings_born_full;
	m->rings_born_full = false;
	m->rings_pending = false;
	wl_list_for_each(r, &m->rings, link)
		r->seen = false;
	if (m->orbits_visible && cfg.orbit_visible) {
		for (i = 0; i < m->uni->n; i++) {
			Body *p = m->uni->bodies[i], *kids[256];
			int n, k;

			if (!(n = uni_children(m->uni, p, kids, 256)))
				continue;
			if (p->kind == BODY_STAR) {
				for (k = 0; k < n; k++)
					ring_update(m, p, kids[k], kids[k]->ring_r, dt, now);
			} else {
				ring_update(m, p, NULL, kids[0]->ring_r, dt, now);
			}
		}
	}
	wl_list_for_each_safe(r, tmp, &m->rings, link) {
		if (r->seen)
			continue;
		r->alpha -= (float)(dt * 1000.0 / MAX(60, cfg.animation_duration_orbit));
		if (r->alpha <= 0.0f) {
			ring_destroy(r);
			continue;
		}
		/* fading out: keep the last geometry, only change opacity */
		{
			float a = (float)curve_eval(&cfg.animation_curve_opafadeout, r->alpha);
			float base[4] = { cfg.orbit_color[0], cfg.orbit_color[1], cfg.orbit_color[2], 1 };
			if (r->line)
				rect_set_rgba(r->line, base, (float)cfg.orbit_opacity * a);
			if (r->glow)
				rect_set_rgba(r->glow, base, (float)cfg.orbit_glow_opacity * a);
			if (r->cpu)
				wlr_scene_buffer_set_opacity(r->cpu, a);
		}
	}
}

/* ------------------------------------------------- orbit rings of a tag switch */

static void
ring_set_opacity(Ring *r, float a)
{
	float base[4] = { cfg.orbit_color[0], cfg.orbit_color[1], cfg.orbit_color[2], 1 };

	if (r->line)
		rect_set_rgba(r->line, base, (float)cfg.orbit_opacity * a);
	if (r->glow)
		rect_set_rgba(r->glow, base, (float)cfg.orbit_glow_opacity * a);
	if (r->cpu)
		wlr_scene_buffer_set_opacity(r->cpu, a);
}

/* The rings of the tag that is left move into their own tree */
static void
rings_move_out(Monitor *m)
{
	Ring *r, *tmp;

	wl_list_for_each_safe(r, tmp, &m->rings, link) {
		if (r->line)
			wlr_scene_node_reparent(&r->line->node, m->out_tree);
		if (r->glow)
			wlr_scene_node_reparent(&r->glow->node, m->out_tree);
		if (r->cpu)
			wlr_scene_node_reparent(&r->cpu->node, m->out_tree);
		wl_list_remove(&r->link);
		wl_list_insert(&m->rings_out, &r->link);
	}
}

static void
rings_destroy_out(Monitor *m)
{
	Ring *r, *tmp;

	wl_list_for_each_safe(r, tmp, &m->rings_out, link)
		ring_destroy(r);
}

/* Redraws the rings that are on screen as bitmaps */
static void
rings_cut_to_screen(Monitor *m, double now)
{
	if (wl_list_empty(&m->rings))
		return;
	ring_force_cpu = true;
	rings_frame(m, 0.0, now);
	ring_force_cpu = false;
}

/* During a tag switch the rings of both tags move with their windows */
static void
tag_layers_frame(Monitor *m, double now)
{
	Ring *r;
	double ox, tk;
	float al;

	if (!m->tag_anim)
		return;
	tag_anim_factors(m, false, now, &ox, &al, &tk);
	wlr_scene_node_set_position(&m->space_tree->node, m->m.x + (int)lround(ox), m->m.y);
	tag_anim_factors(m, true, now, &ox, &al, &tk);
	wlr_scene_node_set_position(&m->out_tree->node, m->m.x + (int)lround(ox), m->m.y);
	if (!wl_list_empty(&m->rings_out))
		wl_list_for_each(r, &m->rings_out, link)
			ring_set_opacity(r, (float)curve_eval(&cfg.animation_curve_opafadein, r->alpha) * al);
}

/* -------------------------------------------------------------- shockwaves */

static void
shock_add(Monitor *m, V3 pos, double world_r, double min_px, double max_px, float strength,
		double now)
{
	Shock *s;

	if (!cfg.impact_effects)
		return;
	s = ecalloc(1, sizeof(*s));
	s->pos = pos;
	s->world_r = world_r;
	s->min_px = min_px;
	s->max_px = max_px;
	s->strength = strength;
	s->start_ms = now;
	s->ring = wlr_scene_rect_create(layers[LyrFloat], 2, 2, cfg.impact_color);
	s->echo = wlr_scene_rect_create(layers[LyrFloat], 2, 2, cfg.impact_color);
	wlr_scene_node_set_enabled(&s->echo->node, 0);
	wlr_scene_node_set_position(&s->ring->node, m->m.x, m->m.y);
	wl_list_insert(&m->shocks, &s->link);
}

/* One circle of a shockwave: radius rad, line thickness th, opacity a */
static void
shock_ring_draw(Monitor *m, struct wlr_scene_rect *ring, double cx, double cy, double rad,
		int th, float a)
{
	int R = (int)lround(rad), D = 2 * R + 2;

	if (a < 0.01f || R < 2) {
		wlr_scene_node_set_enabled(&ring->node, 0);
		return;
	}
	wlr_scene_node_set_enabled(&ring->node, 1);
	wlr_scene_node_set_position(&ring->node, m->m.x + (int)lround(cx) - R - 1,
		m->m.y + (int)lround(cy) - R - 1);
	wlr_scene_rect_set_size(ring, D, D);
	wlr_scene_rect_set_corner_radius(ring, R + 1);
	wlr_scene_rect_set_clipped_region(ring, (struct clipped_region){
		.corners = corner_radii_all(MAX(0, R + 1 - th)),
		.area = { th, th, MAX(0, D - 2 * th), MAX(0, D - 2 * th) } });
	rect_set_rgba(ring, cfg.impact_color, a * cfg.impact_color[3]);
}

/* Wave that spreads from the point of impact */
static void
shocks_frame(Monitor *m, double now)
{
	Shock *s, *tmp;
	double dur = MAX(80, cfg.animation_duration_impact);

	wl_list_for_each_safe(s, tmp, &m->shocks, link) {
		double p = (now - s->start_ms) / dur, p2, e, e2, rad, rad2, reach, sx, sy, sc, depth, fall;
		int th, th2;
		float a1, a2;

		if (p >= 1.0) {
			wlr_scene_node_destroy(&s->ring->node);
			wlr_scene_node_destroy(&s->echo->node);
			wl_list_remove(&s->link);
			free(s);
			continue;
		}
		if (p < 0.0)
			p = 0.0;
		if (!world_project(m, s->pos, &sx, &sy, &sc, &depth)) {
			wlr_scene_node_set_enabled(&s->ring->node, 0);
			wlr_scene_node_set_enabled(&s->echo->node, 0);
			continue;
		}
		reach = clampd(s->world_r * sc, s->min_px, s->max_px);
		e = curve_eval(&cfg.animation_curve_impact, p);
		rad = 12.0 + reach * e;
		fall = 0.55 + 0.45 * sqrt(12.0 / rad);
		th = MAX(1, (int)lround(1.0 + 5.0 * s->strength * (1.0 - p)));
		a1 = (float)(pow(1.0 - p, 1.5) * (0.35 + 0.65 * s->strength) * fall);
		shock_ring_draw(m, s->ring, sx, sy, rad, th, a1);

		p2 = (p - 0.14) / 0.86;
		if (p2 > 0.0) {
			e2 = curve_eval(&cfg.animation_curve_impact, p2);
			rad2 = 8.0 + 0.7 * reach * e2;
			th2 = MAX(1, (int)lround(1.0 + 2.0 * s->strength * (1.0 - p2)));
			a2 = (float)(pow(1.0 - p2, 1.8) * 0.4 * (0.35 + 0.65 * s->strength) *
				(0.55 + 0.45 * sqrt(8.0 / rad2)));
			shock_ring_draw(m, s->echo, sx, sy, rad2, th2, a2);
		}
	}
}

static void
world_impact(Monitor *m, const Impact *ev, double now)
{
	float strength = (float)clampd(ev->speed / 2200.0, 0.15, 1.0);
	Client *ca = body_client(ev->a), *cb = body_client(ev->b);

	/* The camera follows the system the user flew to */
	{
		Body *f = m->cam.follow;

		if (f && !f->parent && (ev->a_id == f->id || ev->b_id == f->id) &&
				ev->speed >= cfg.collision_min_speed && uni_contains(m->uni, f) &&
				uni_child_count(m->uni, f) == 0)
			world_cam_manual(m);
	}
	shock_add(m, ev->point, 120.0 + ev->speed * 0.22, 90.0, 900.0, strength, now);
	if (cfg.impact_effects) {
		if (ca) { ca->pulse_ms = now; ca->pulse_amp = (float)cfg.pulse_strength * strength; }
		if (cb) { cb->pulse_ms = now; cb->pulse_amp = (float)cfg.pulse_strength * strength; }
	}
	ipc_event_impact(ca ? ca->id : 0, cb ? cb->id : 0, ev->speed, ev->freed);
}

static void
world_do_pull(Monitor *m, Body *d, Body *x, double now)
{
	Client *cx = body_client(x), *cd = body_client(d);
	bool cam_lost = m->cam.follow && uni_is_ancestor(x, m->cam.follow);

	if (!uni_attach_group(m->uni, x, d, v3_len(d->vel)))
		return;
	if (cam_lost || (m->cam.follow && uni_is_ancestor(d, m->cam.follow)))
		world_cam_manual(m);
	shock_add(m, x->pos, 150.0, 90.0, 420.0, 0.3f, now);
	if (cx) {
		if (cfg.impact_effects) {
			cx->pulse_ms = now;
			cx->pulse_amp = (float)cfg.pulse_strength * 0.5f;
		}
		cx->k_dirty = true;
		decor_colors(cx);
	}
	if (cd) {
		cd->k_dirty = true;
		decor_colors(cd);
	}
}

/* The body dragged with move2 touched an orbit */
static void
world_do_attach(Monitor *m, Body *d, Body *p, double now)
{
	Client *cd = body_client(d);

	m->attach_probe = NULL;
	if (!uni_attach_group(m->uni, d, p, v3_len(d->vel)))
		return;
	if (m->cam.follow && (m->cam.follow == d || uni_is_ancestor(d, m->cam.follow)))
		world_cam_manual(m);
	shock_add(m, d->pos, 150.0, 90.0, 420.0, 0.35f, now);
	if (cd) {
		if (cfg.impact_effects) {
			cd->pulse_ms = now;
			cd->pulse_amp = (float)cfg.pulse_strength * 0.5f;
		}
		cd->k_dirty = true;
		decor_colors(cd);
	}
}

/* The effect of every detach */
static void
world_burst(Monitor *m, Body *b, double now, double world_r, float strength)
{
	Client *cb = body_client(b);

	if (!cfg.impact_effects)
		return;
	shock_add(m, b->pos, world_r, 120.0, 600.0, strength, now);
	if (cb) {
		cb->pulse_ms = now;
		cb->pulse_amp = (float)cfg.pulse_strength * 0.5f;
	}
}

/* detach on a planet or star */
static bool
world_disband(Monitor *m, Body *b, double now)
{
	double reach = b->ext > b->r ? b->ext : b->r;

	if (!uni_disband(m->uni, b))
		return false;
	world_burst(m, b, now, reach * 0.35, 0.3f);
	return true;
}

/* ------------------------------------------------------------ placement */

/* True while a body still needs frames */
static bool
body_active(const Universe *u, const Body *b)
{
	if (b->dragging || b->has_settle || b->capture_id || u->time < b->immune_until)
		return true;
	if (b->parent)
		return fabs(b->omega_cur) > 1e-4 || fabs(b->omega) > 1e-4 ||
			fabs(b->ring_r - b->ring_target) > 0.05 ||
			fabs(wrap_pi(b->off_target - b->off)) > 1e-3;
	return v3_len(b->vel) > 0.5;
}

static int
zcmp(const void *a, const void *b)
{
	const Client *ca = *(Client *const *)a, *cb = *(Client *const *)b;

	return ca->z_depth < cb->z_depth ? 1 : (ca->z_depth > cb->z_depth ? -1 : 0);
}

static float
client_open_alpha(Client *c, double now, double *scale_out)
{
	double p, e;
	const char *type = c->born_tag ? "fade" : cfg.animation_type_open;

	*scale_out = 1.0;
	if (c->born_ms <= 0.0) {
		c->born_tag = false;
		return 1.0f;
	}
	p = (now - c->born_ms) / MAX(1, cfg.animation_duration_open);
	if (p >= 1.0 || !strcmp(type, "none")) {
		c->born_ms = 0.0;
		c->born_tag = false;
		return 1.0f;
	}
	e = curve_eval(&cfg.animation_curve_open, p < 0 ? 0 : p);
	if (!strcmp(type, "zoom"))
		*scale_out = lerpd(cfg.zoom_initial_ratio, 1.0, e);
	return (float)lerpd(cfg.fadein_begin_opacity,
		1.0, curve_eval(&cfg.animation_curve_opafadein, p < 0 ? 0 : p));
}

static bool
tag_slide_clip(const Monitor *m)
{
	return m->tag_anim && !cfg.tag_slide_fullview && !strcmp(cfg.animation_type_tag, "slide");
}

static bool
tag_keeps_leaving(const Monitor *m)
{
	const char *type = cfg.animation_type_tag;

	if (!m->tag_anim)
		return false;
	if (!strcmp(type, "slide"))
		return true;
	if (cfg.tag_animation_only_open)
		return false;
	if (!strcmp(type, "zoom"))
		return strcmp(cfg.animation_type_close, "none") != 0;
	return !strcmp(type, "fade");
}

/* How long the tag animation runs */
static double
tag_anim_ms(const Monitor *m)
{
	double d = MAX(1, cfg.animation_duration_tag);

	if (strcmp(cfg.animation_type_tag, "slide") && tag_keeps_leaving(m))
		d = MAX(d, MAX(60, cfg.animation_duration_close));
	return d;
}

/* How the tag switch changes a window */
static void
tag_anim_factors(Monitor *m, bool leaving, double now, double *ox, float *alpha, double *kmul)
{
	const char *type = cfg.animation_type_tag;
	double p, e;

	*ox = 0.0;
	*alpha = 1.0f;
	*kmul = 1.0;
	if (!m->tag_anim)
		return;
	p = clampd((now - m->tag_t0) / (double)MAX(1, cfg.animation_duration_tag), 0.0, 1.0);
	e = curve_eval(&cfg.animation_curve_tag, p);
	if (!strcmp(type, "slide")) {
		double dist = m->tag_span > 0.0 ? m->tag_span : m->m.width * cfg.tag_slide_distance;

		*ox = leaving ? -m->tag_dir * dist * e : m->tag_dir * dist * (1.0 - e);
		if (leaving)
			*alpha = (float)clampd(lerpd(1.0, cfg.tag_slide_fadeout, e), 0.0, 1.0);
	} else if (!strcmp(type, "fade") || !strcmp(type, "zoom")) {
		/* the windows of the new tag play the open animation (client_open_alpha) */
		if (leaving) {
			double pc = clampd((now - m->tag_t0) / MAX(60.0, (double)cfg.animation_duration_close),
				0.0, 1.0);

			*alpha = (float)clampd(lerpd(cfg.fadeout_begin_opacity, 0.0,
				curve_eval(&cfg.animation_curve_opafadeout, pc)), 0.0, 1.0);
			if (!strcmp(type, "zoom") && !strcmp(cfg.animation_type_close, "zoom"))
				*kmul = lerpd(1.0, cfg.zoom_initial_ratio,
					clampd(curve_eval(&cfg.animation_curve_close, pc), 0.0, 1.0));
		}
	}
}

/* The view the background (stars, wallpaper) follows */
static void
tag_blend_view(Monitor *m, double now, double *tx, double *tz, double *yaw, double *pitch,
		double *zoom)
{
	*tx = m->cam.cur.target.x;
	*tz = m->cam.cur.target.z;
	*yaw = m->cam.cur.yaw;
	*pitch = m->cam.cur.pitch;
	*zoom = m->cam.cur.zoom;
	if (m->tag_anim) {
		double q = clampd((now - m->tag_t0) / (double)MAX(1, cfg.animation_duration_tag), 0.0, 1.0);
		const CamState *o = &m->tag_prev_cam.cur;

		q = clampd(curve_eval(&cfg.animation_curve_tag, q), 0.0, 1.0);
		*tx = lerpd(o->target.x, *tx, q);
		*tz = lerpd(o->target.z, *tz, q);
		*yaw = lerpd(o->yaw, *yaw, q);
		*pitch = lerpd(o->pitch, *pitch, q);
		*zoom = lerpd(o->zoom, *zoom, q);
	}
}

static void
client_hide_node(Client *c)
{
	if (c->scene && c->enabled) {
		c->enabled = false;
		wlr_scene_node_set_enabled(&c->scene->node, false);
	}
}

/* Set when a window moved or changed its scale during the last placement */
static bool world_clients_moved;

#ifdef XWAYLAND
static bool
xw_sync_position(Monitor *m, Client *c, double k, double now)
{
	struct wlr_xwayland_surface *xs;
	int w, h, wx, wy, maxx, maxy;

	if (!client_is_x11(c) || client_is_unmanaged(c) || !c->surface.xwayland || c->isfullscreen)
		return false;
	xs = c->surface.xwayland;
	w = xs->width;
	h = xs->height;
	if (w <= 0 || h <= 0)
		return false;
	wx = c->geom.x + (int)lround(c->bw * k);
	wy = c->geom.y + (int)lround(c->bw * k);
	maxx = MAX(m->m.x, m->m.x + m->m.width - w);
	maxy = MAX(m->m.y, m->m.y + m->m.height - h);
	wx = MAX(m->m.x, MIN(wx, maxx));
	wy = MAX(m->m.y, MIN(wy, maxy));
	if (wx == xs->x && wy == xs->y) {
		c->xw_pending = false;
		return false;
	}
	if (!c->xw_pending || wx != c->xw_x || wy != c->xw_y) {
		c->xw_x = wx;
		c->xw_y = wy;
		c->xw_ms = now;
		c->xw_pending = true;
		return true;
	}
	if (now - c->xw_ms < 150.0)
		return true;
	wlr_xwayland_surface_configure(xs, wx, wy, (uint16_t)w, (uint16_t)h);
	c->xw_pending = false;
	return false;
}
#endif

static Client *
float_ref_pick(Monitor *m, Client *c)
{
	Client *p = client_get_parent(c), *it;

	if (p && p != c && !client_is_unmanaged(p) && p->mon == m && p->tag == c->tag && p->scene)
		return p;
	wl_list_for_each(it, &fstack, flink) {
		if (it != c && it->mon == m && it->tag == c->tag && !client_is_unmanaged(it) &&
				it->body && !it->isfloat && it->scene && client_surface(it) &&
				client_surface(it)->mapped)
			return it;
	}
	return NULL;
}

/* Dialogs are not bodies of the world, but they live on the canvas */
static bool
world_place_floats(Monitor *m, double now)
{
	Client *c;
	bool more = false;
	struct wlr_box mon_box = { 0, 0, m->m.width, m->m.height };

	wl_list_for_each(c, &clients, link) {
		Client *r;
		double k, tox, tk, cx, cy;
		float ta;
		int vw, vh, x, y, cut_l = 0, cut_r = 0;
		bool leaving, vis, changed;
		struct wlr_box vb, isect;

		if (c->mon != m || !c->scene || !c->isfloat || c->body || c->isfullscreen ||
				client_is_unmanaged(c) || !client_surface(c) || !client_surface(c)->mapped)
			continue;
		leaving = m->tag_anim && c->tag == m->tag_prev && c->tag != m->tag && tag_keeps_leaving(m);
		if (c->tag != m->tag && !leaving)
			continue;
		r = c->ref;
		if (!r || r == c || r->mon != m || r->tag != c->tag || !r->scene)
			r = c->ref = float_ref_pick(m, c);
		if (!r || r->k <= 0.0)
			continue;       /* nothing to follow */
		if (!r->scene->node.enabled) {
			if (c->enabled) {
				c->enabled = false;
				wlr_scene_node_set_enabled(&c->scene->node, false);
			}
			continue;
		}
		tag_anim_factors(m, leaving, now, &tox, &ta, &tk);
		k = clampd(r->k, 0.01, 8.0);
		vw = MAX(1, (int)lround(c->geom.width * k));
		vh = MAX(1, (int)lround(c->geom.height * k));
		cx = (r->geom.x - m->m.x) + r->geom.width * r->k / 2.0;
		cy = (r->geom.y - m->m.y) + r->geom.height * r->k / 2.0;
		x = (int)lround(cx - vw / 2.0);
		y = (int)lround(cy - vh / 2.0);
		vb = (struct wlr_box){ x - 120, y - 120, vw + 240, vh + 240 };
		vis = wlr_box_intersection(&isect, &vb, &mon_box);
		if (vis && tag_slide_clip(m)) {
			int lx = x - (int)lround(tox);

			cut_l = MAX(0, -lx);
			cut_r = MAX(0, lx + vw - m->m.width);
			if (cut_l + cut_r >= vw)
				vis = false;
		}
		if (vis != c->enabled) {
			c->enabled = vis;
			wlr_scene_node_set_enabled(&c->scene->node, vis);
		}
		if (!vis)
			continue;
		changed = fabs(c->k - k) > 1e-6 || c->geom.x != m->m.x + x || c->geom.y != m->m.y + y;
		{
			bool cuts_changed = c->cut_l != cut_l || c->cut_r != cut_r;

			c->cut_l = cut_l;
			c->cut_r = cut_r;
			/* only touch the scene buffers when something visible actually changed */
			if (c->k_dirty || cuts_changed || fabs(c->k - k) > 1e-6 ||
					decor_sig(c, k) != c->dsig) {
				PgScaleData d = { .client = c, .zoom = k, .scale_x = k, .scale_y = k };

				client_get_clip(c, &d.clip);
				wlr_scene_node_for_each_buffer(&c->scene_surface->node,
					pg_canvas_buffer_apply, &d);
				pg_canvas_popups(c, k, k, (int)lround(c->bw * k));
				decor_apply(c, k);
				c->k = k;
				c->k_dirty = false;
			}
		}
		if (c->geom.x != m->m.x + x || c->geom.y != m->m.y + y) {
			c->geom.x = m->m.x + x;
			c->geom.y = m->m.y + y;
			wlr_scene_node_set_position(&c->scene->node, c->geom.x, c->geom.y);
			changed = true;
		}
		if (changed)
			world_clients_moved = true;
		if (m->tag_anim)
			more = true;
#ifdef XWAYLAND
		if (!m->tag_anim && xw_sync_position(m, c, k, now))
			more = true;
#endif
	}
	return more;
}

/* Menus, tooltips and other unmanaged X11 windows */
static void
world_place_unmanaged(Monitor *m)
{
#ifdef XWAYLAND
	Client *u;

	wl_list_for_each(u, &unmanaged_list, ulink) {
		Client *p = u->ref;
		struct wlr_xwayland_surface *us, *ps;
		struct wlr_surface *surf;
		double k;
		int vx, vy, w, h;
		bool changed;

		if (!p || p->mon != m || !u->scene || !u->scene_surface || !client_is_x11(u) ||
				!client_is_x11(p) || !u->surface.xwayland || !p->surface.xwayland ||
				!(surf = client_surface(u)) || !surf->mapped)
			continue;
		if (!p->scene || !p->scene->node.enabled) {
			wlr_scene_node_set_enabled(&u->scene->node, false);
			continue;
		}
		if (p->k <= 0.0)
			continue;
		us = u->surface.xwayland;
		ps = p->surface.xwayland;
		k = clampd(p->k, 0.01, 8.0);
		w = MAX(1, surf->current.width);
		h = MAX(1, surf->current.height);
		vx = p->geom.x + (int)lround(p->bw * k) + (int)lround((us->x - ps->x) * k);
		vy = p->geom.y + (int)lround(p->bw * k) + (int)lround((us->y - ps->y) * k);
		changed = fabs(u->k - k) > 1e-6 || u->geom.x != vx || u->geom.y != vy ||
			u->geom.width != w || u->geom.height != h;
		u->geom = (struct wlr_box){ vx, vy, w, h };
		u->k = k;
		wlr_scene_node_set_enabled(&u->scene->node, true);
		if (changed) {
			PgScaleData d = { .client = u, .zoom = k, .scale_x = k, .scale_y = k,
				.clip = { 0, 0, w, h } };

			wlr_scene_node_set_position(&u->scene->node, vx, vy);
			wlr_scene_node_for_each_buffer(&u->scene_surface->node, pg_canvas_buffer_apply, &d);
			world_clients_moved = true;
		}
	}
#else
	(void)m;
#endif
}

static bool
world_place_clients(Monitor *m, double now)
{
	Client *c, *order[512];
	int n = 0, i;
	bool more = false;
	bool sorted = fabs(m->cam.cur.pitch - M_PI / 2.0) > 0.02 ||
		(m->tag_anim && fabs(m->tag_prev_cam.cur.pitch - M_PI / 2.0) > 0.02);
	struct wlr_box mon_box = { 0, 0, m->m.width, m->m.height };

	wl_list_for_each(c, &clients, link) {
		double sx, sy, sc, depth, anim_k, k, tox, tk;
		float alpha, talpha;
		int x, y, vw, vh;
		int cut_l = 0, cut_r = 0;
		bool vis, leaving;
		const Camera *cam;
		struct wlr_box vb, isect;

		if (c->mon != m || !c->scene || client_is_unmanaged(c))
			continue;
		/* a window of another tag is hidden, except while its tag is leaving */
		leaving = m->tag_anim && c->tag == m->tag_prev && c->tag != m->tag && tag_keeps_leaving(m);
		if (c->tag != m->tag && !leaving) {
			client_hide_node(c);
			continue;
		}
		if (!c->body || c->isfullscreen || !client_surface(c) || !client_surface(c)->mapped) {
			/* dialogs and fullscreen windows are not placed by the world */
			if (m->tag_anim && !leaving && (c->isfloat || c->isfullscreen) && c->enabled) {
				double tox0, tk0;
				float ta0;

				tag_anim_factors(m, false, now, &tox0, &ta0, &tk0);
				wlr_scene_node_set_position(&c->scene->node, c->geom.x + (int)lround(tox0), c->geom.y);
				more = true;
			}
			continue;
		}
		cam = leaving ? &m->tag_prev_cam : &m->cam;
		if (!c->resize) {
			struct wlr_box g;
			client_get_geometry(c, &g);
			if (g.width > 0 && g.height > 0 && (g.width + 2 * (int)c->bw != c->geom.width ||
					g.height + 2 * (int)c->bw != c->geom.height)) {
				c->geom.width = g.width + 2 * (int)c->bw;
				c->geom.height = g.height + 2 * (int)c->bw;
				uni_set_size(client_uni(c), c->body, c->geom.width, c->geom.height);
				c->k_dirty = true;
			}
		}
		vis = world_project_cam(m, cam, c->body->pos, &sx, &sy, &sc, &depth);
		c->z_depth = leaving ? -1e9 : depth;
		alpha = client_open_alpha(c, now, &anim_k);
		if (c->born_ms > 0.0)
			more = true;
		if (c->pulse_ms > 0.0) {
			double p = (now - c->pulse_ms) / MAX(80, cfg.animation_duration_impact);
			if (p >= 1.0) {
				c->pulse_ms = 0.0;
			} else {
				double e = curve_eval(&cfg.animation_curve_impact, p < 0 ? 0 : p);
				anim_k *= 1.0 - c->pulse_amp * sin(M_PI * e) * (1.0 - 0.4 * p);
				more = true;
			}
		}
		tag_anim_factors(m, leaving, now, &tox, &talpha, &tk);
		alpha *= talpha;
		k = clampd(sc * anim_k * tk, 0.01, 8.0);
		vw = MAX(1, (int)lround(c->geom.width * k));
		vh = MAX(1, (int)lround(c->geom.height * k));
		x = (int)lround(sx - vw / 2.0 + tox);
		y = (int)lround(sy - vh / 2.0);
		vb = (struct wlr_box){ x - 120, y - 120, vw + 240, vh + 240 };
		vis = vis && wlr_box_intersection(&isect, &vb, &mon_box);
		if (vis && tag_slide_clip(m)) {
			/* the slide shows each tag as its own screen: what sticks out of it is cut */
			int lx = x - (int)lround(tox);

			cut_l = MAX(0, -lx);
			cut_r = MAX(0, lx + vw - m->m.width);
			if (cut_l + cut_r >= vw)
				vis = false;
		}
		if (vis != c->enabled) {
			c->enabled = vis;
			wlr_scene_node_set_enabled(&c->scene->node, vis);
		}
		if (!vis)
			continue;
		if (fabs(c->k - k) > 1e-6)
			world_clients_moved = true;
		c->cut_l = cut_l;
		c->cut_r = cut_r;
		{
			PgScaleData d = { .client = c, .zoom = k, .scale_x = k, .scale_y = k };

			client_get_clip(c, &d.clip);
			wlr_scene_node_for_each_buffer(&c->scene_surface->node, pg_canvas_buffer_apply, &d);
			pg_canvas_popups(c, k, k, (int)lround(c->bw * k));
			if (c->k_dirty || decor_sig(c, k) != c->dsig) {
				decor_apply(c, k);
				c->k = k;
				c->k_dirty = false;
			}
		}
		if (c->geom.x != m->m.x + x || c->geom.y != m->m.y + y)
			world_clients_moved = true;
		c->geom.x = m->m.x + x;
		c->geom.y = m->m.y + y;
		wlr_scene_node_set_position(&c->scene->node, c->geom.x, c->geom.y);
#ifdef XWAYLAND
		if (!leaving && !m->tag_anim && xw_sync_position(m, c, k, now))
			more = true;
#endif
		{
			float target = c->focus_state == BorderFocus ? cfg.scenefx_opacity_active
				: cfg.scenefx_opacity_inactive;

			if (c->focus_t0 > 0.0) {
				double p = (now - c->focus_t0) / MAX(1, cfg.animation_duration_focus);

				if (p >= 1.0) {
					c->focus_t0 = 0.0;
					c->base_opa = target;
				} else {
					c->base_opa = (float)lerpd(c->focus_from, target,
						curve_eval(&cfg.animation_curve_focus, p < 0 ? 0 : p));
					more = true;
				}
			} else {
				c->base_opa = target;
			}
			client_set_opacity(c, alpha * c->base_opa);
			decor_set_alpha(c, talpha);
		}
		if ((sorted || leaving) && n < 512)
			order[n++] = c;
	}
	if (n > 1 || (n == 1 && m->tag_anim)) {
		static uint64_t last_hash;
		uint64_t hash = 1469598103934665603ull;

		qsort(order, (size_t)n, sizeof(order[0]), zcmp);
		for (i = 0; i < n; i++)
			hash = (hash ^ (uint64_t)(uintptr_t)order[i]) * 1099511628211ull;
		if (hash != last_hash || m->tag_anim) {
			last_hash = hash;
			for (i = 0; i < n; i++)
				wlr_scene_node_raise_to_top(&order[i]->scene->node);
		}
	}
	if (world_place_floats(m, now))
		more = true;
	world_place_unmanaged(m);
	return more;
}

/* One simulation + render-preparation step */
static bool
world_frame(Monitor *m, double now, double dt)
{
	Impact ev;
	bool more = false;
	int i;

	if (m->pan_coast) {
		if (m->cam.follow || m->cam.tweening || (m == pan_mon && cursor_mode == CurPan)) {
			m->pan_coast = false;
		} else {
			CamState s = m->cam.cur;
			double f = exp(-MAX(0.1, cfg.pan_friction) * dt);

			if (m->mode == ModeSpace) {
				s.target.x += m->pan_vx * dt;
				s.target.z += m->pan_vz * dt;
			} else {
				s.yaw += m->pan_vyaw * dt;
				s.pitch = clampd(s.pitch + m->pan_vpitch * dt, DEG2RAD(6.0), DEG2RAD(89.0));
			}
			m->cam.cur = m->cam.to = s;
			m->pan_vx *= f; m->pan_vz *= f; m->pan_vyaw *= f; m->pan_vpitch *= f;
			if (fabs(m->pan_vx) < 3.0 && fabs(m->pan_vz) < 3.0 &&
					fabs(m->pan_vyaw) < 0.015 && fabs(m->pan_vpitch) < 0.015)
				m->pan_coast = false;
			else
				more = true;
		}
	}
	if (m->tag_anim) {
		if (now - m->tag_t0 >= tag_anim_ms(m))
			tag_anim_end(m);
		else
			more = true;
	}
	uni_step(m->uni, dt);
	while (uni_pop_event(m->uni, &ev))
		world_impact(m, &ev, now);
	cam_update(&m->cam, now);
	if (m->attach_probe) {
		Body *d = m->attach_probe;

		if (!d->dragging || !uni_contains(m->uni, d)) {
			m->attach_probe = NULL;
		} else {
			Body *p = uni_attach_probe(m->uni, d);

			if (p) {
				world_do_attach(m, d, p, now);
			} else {
				Body *pulled[16];
				int np = uni_pull_probe(m->uni, d, pulled, 16), j;

				for (j = 0; j < np; j++)
					world_do_pull(m, d, pulled[j], now);
			}
			more = true;
		}
	}
	if (wallpaper_frame(m, now))
		more = true;
	if (cam_moving(&m->cam))
		more = true;
	for (i = 0; i < m->uni->n && !more; i++)
		if (body_active(m->uni, m->uni->bodies[i]))
			more = true;
	if (world_place_clients(m, now))
		more = true;
	if (world_clients_moved) {
		world_clients_moved = false;
		if (cursor_mode == CurNormal || cursor_mode == CurPressed)
			motionnotify(0, NULL, 0, 0, 0, 0);
	}
	rings_frame(m, dt, now);
	if (m->rings_pending)
		more = true;
	tag_layers_frame(m, now);
	shocks_frame(m, now);
	/* rootcolor and star_color move smoothly after a reload */
	if (color_fade_tick(&root_fade, now))
		more = true;
	if (memcmp(root_shown, color_fade_value(&root_fade, cfg.rootcolor), sizeof(root_shown))) {
		memcpy(root_shown, root_fade.cur, sizeof(root_shown));
		wlr_scene_rect_set_color(root_bg, root_shown);
	}
	if (color_fade_tick(&stars_fade, now))
		more = true;
	if (stars_wanted() != m->nstars)
		stars_rebuild(m);
	if (memcmp(m->star_shown, color_fade_value(&stars_fade, stars_goal()), sizeof(m->star_shown))) {
		stars_recolor(m);
		more = true;
	}
	stars_update(m, now);
	if (!wl_list_empty(&m->shocks))
		more = true;
	{
		Ring *r;
		wl_list_for_each(r, &m->rings, link)
			if ((!r->seen && r->alpha > 0.0f) || (r->seen && r->alpha < 1.0f))
				more = true;
	}
	return more;
}

/* True when an opaque fullscreen window hides the whole orbital world */
static bool
world_covered(Monitor *m)
{
	Client *c = focustop(m);
	struct wlr_surface *s;

	if (!c || !c->isfullscreen || !c->scene || m->tag_anim)
		return false;
	if (c->mon != m || c->tag != m->tag || !c->scene->node.enabled)
		return false;
	s = client_surface(c);
	if (!s || !s->mapped || s->current.width <= 0 || s->current.height <= 0)
		return false;
	return c->geom.x <= m->m.x && c->geom.y <= m->m.y &&
		c->geom.x + c->geom.width >= m->m.x + m->m.width &&
		c->geom.y + c->geom.height >= m->m.y + m->m.height;
}

/* ----------------------------------------------------- dragging & fling */

#define FLING_SAMPLES 24
static struct { double t; V3 p; } fling_hist[FLING_SAMPLES];
static int fling_n;
static V3 drag_offset;
static double drag_plane_y;

static bool
world_cursor_point(Monitor *m, double lx, double ly, double plane_y, V3 *out)
{
	double cx, cy;

	mon_center(m, &cx, &cy);
	return cam_unproject(&m->cam, lx - m->m.x, ly - m->m.y, cx, cy, plane_y, out);
}

static void
fling_push(double now, V3 p)
{
	if (fling_n == FLING_SAMPLES) {
		memmove(&fling_hist[0], &fling_hist[1], sizeof(fling_hist[0]) * (FLING_SAMPLES - 1));
		fling_n--;
	}
	fling_hist[fling_n].t = now;
	fling_hist[fling_n].p = p;
	fling_n++;
}

static V3
fling_velocity(double now)
{
	int i, first = -1;
	double window = MAX(20, cfg.fling_sample_ms);

	for (i = 0; i < fling_n; i++) {
		if (now - fling_hist[i].t <= window) {
			first = i;
			break;
		}
	}
	if (first < 0 || first >= fling_n - 1)
		return v3(0, 0, 0);
	{
		double dt = (fling_hist[fling_n - 1].t - fling_hist[first].t) / 1000.0;
		if (dt < 0.004)
			return v3(0, 0, 0);
		return v3_scale(v3_sub(fling_hist[fling_n - 1].p, fling_hist[first].p), 1.0 / dt);
	}
}

static void
world_drag_begin(Client *c, double lx, double ly, double now, bool attach)
{
	Monitor *m = c->mon;
	V3 hit;

	if (!m || !c->body)
		return;
	/* the camera must not ride along with the window being dragged */
	if (m->cam.follow && uni_is_ancestor(c->body, m->cam.follow))
		world_cam_manual(m);
	{
		int came_from = c->body->parent ? c->body->parent->id : 0;

		if (c->body->parent) {
			uni_detach(m->uni, c->body);
			if (!attach)
				c->body->immune_until = 0.0;
		}
		c->body->probe_skip = attach ? came_from : 0;
	}
	drag_plane_y = c->body->pos.y;
	if (!world_cursor_point(m, lx, ly, drag_plane_y, &hit))
		hit = c->body->pos;
	drag_offset = v3_sub(c->body->pos, hit);
	c->body->dragging = true;
	c->body->probing = attach;
	m->attach_probe = attach ? c->body : NULL;
	c->body->has_settle = false;
	c->body->drag_pos = c->body->pos;
	c->body->vel = v3(0, 0, 0);
	fling_n = 0;
	fling_push(now, c->body->pos);
	wake_monitor(m);
}

static void
world_drag_move(Client *c, double lx, double ly, double now)
{
	Monitor *m = c->mon;
	V3 hit, target;

	if (!m || !c->body || !c->body->dragging)
		return;
	if (!world_cursor_point(m, lx, ly, drag_plane_y, &hit))
		return;
	target = v3_add(hit, drag_offset);
	c->body->drag_pos = target;
	fling_push(now, target);
	c->body->vel = v3_scale(fling_velocity(now), cfg.fling_gain);
	wake_monitor(m);
}

static void
world_drag_end(Client *c, double now)
{
	Monitor *m = c->mon;
	V3 v;
	double sp;

	if (!m || !c->body || !c->body->dragging)
		return;
	v = v3_scale(fling_velocity(now), cfg.fling_gain);
	sp = v3_len(v);
	if (sp > m->uni->p.max_speed)
		v = v3_scale(v, m->uni->p.max_speed / sp);
	if (c->body->probing) {
		bool system = uni_child_count(m->uni, c->body) > 0;
		int i;

		for (i = 0; i < m->uni->n && !system; i++)
			system = m->uni->bodies[i]->capture_id == c->body->id;
		if (system)
			v = v3(0, 0, 0);
	}
	c->body->dragging = false;
	c->body->probing = false;
	if (m->attach_probe == c->body)
		m->attach_probe = NULL;
	c->body->pos = c->body->drag_pos;
	c->body->vel = v;
	/* a released window is a free planet */
	wake_monitor(m);
}

#endif
