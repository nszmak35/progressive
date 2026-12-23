/* Python configuration loader */
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <ctype.h>
#include <fnmatch.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "config.h"

enum { T_BOOL, T_INT, T_FLOAT, T_DOUBLE, T_STR, T_COLOR, T_CURVE };

typedef struct {
	const char *cls, *key;
	int type;
	size_t off;
} Field;

#define F(cls, name, type) { cls, #name, type, offsetof(Config, name) }

static const Field fields[] = {
	F("Appearance", sloppyfocus, T_BOOL),
	F("Appearance", bypass_surface_visibility, T_BOOL),
	F("Appearance", rootcolor, T_COLOR),
	F("Appearance", fullscreen_bg, T_COLOR),
	F("Appearance", rootimage, T_STR),
	F("Appearance", rootimage_zoom, T_DOUBLE),
	F("Appearance", rootimage_pan, T_DOUBLE),
	F("Appearance", rootimage_animations, T_BOOL),
	F("Appearance", rootimage_stars_visible, T_BOOL),

	F("Tags", tags, T_INT),
	F("Appearance", scenefx_opacity_inactive, T_FLOAT),
	F("Appearance", scenefx_opacity_active, T_FLOAT),
	F("Appearance", scenefx_shadow, T_BOOL),
	F("Appearance", scenefx_shadow_color, T_COLOR),
	F("Appearance", scenefx_shadow_color_focus, T_COLOR),
	F("Appearance", scenefx_shadow_blur_sigma, T_INT),
	F("Appearance", scenefx_shadow_blur_sigma_focus, T_INT),
	F("Appearance", scenefx_corner_radius, T_INT),

	F("Blur", blur, T_BOOL),
	F("Blur", blur_xray, T_BOOL),
	F("Blur", blur_radius, T_INT),
	F("Blur", blur_num_passes, T_INT),
	F("Blur", blur_noise, T_FLOAT),
	F("Blur", blur_brightness, T_FLOAT),
	F("Blur", blur_contrast, T_FLOAT),
	F("Blur", blur_saturation, T_FLOAT),

	F("Border_Details", borderpx, T_INT),
	F("Border_Details", borderspx, T_INT),
	F("Border_Details", borderepx, T_INT),
	F("Border_Details", borderspx_offset, T_INT),
	F("Border_Details", borderepx_negative_offset, T_INT),
	F("Border_Details", urgentcolor, T_COLOR),
	F("Border_Details", bordercolor, T_COLOR),
	F("Border_Details", focuscolor, T_COLOR),
	F("Border_Details", borderscolor, T_COLOR),
	F("Border_Details", borders_focuscolor, T_COLOR),
	F("Border_Details", borders_urgentcolor, T_COLOR),
	F("Border_Details", borderecolor, T_COLOR),
	F("Border_Details", bordere_focuscolor, T_COLOR),
	F("Border_Details", bordere_urgentcolor, T_COLOR),
	F("Border_Details", border_color_type, T_STR),

	F("Animations", animation_type_open, T_STR),
	F("Animations", animation_type_close, T_STR),
	F("Animations", animation_type_tag, T_STR),
	F("Animations", animation_duration_tag, T_INT),
	F("Animations", animation_curve_tag, T_CURVE),
	F("Animations", tag_slide_distance, T_DOUBLE),
	F("Animations", tag_slide_fadeout, T_FLOAT),
	F("Animations", tag_slide_fullview, T_BOOL),
	F("Animations", tag_animation_only_open, T_BOOL),
	F("Animations", zoom_initial_ratio, T_FLOAT),
	F("Animations", fadein_begin_opacity, T_FLOAT),
	F("Animations", fadeout_begin_opacity, T_FLOAT),
	F("Animations", animation_duration_open, T_INT),
	F("Animations", animation_duration_close, T_INT),
	F("Animations", animation_duration_focus, T_INT),
	F("Animations", animation_duration_camera, T_INT),
	F("Animations", animation_duration_mode, T_INT),
	F("Animations", animation_duration_zoom, T_INT),
	F("Animations", animation_duration_impact, T_INT),
	F("Animations", animation_duration_orbit, T_INT),
	F("Animations", animation_duration_fly, T_INT),
	F("Animations", animation_duration_color, T_INT),
	F("Animations", animation_curve_open, T_CURVE),
	F("Animations", animation_curve_close, T_CURVE),
	F("Animations", animation_curve_focus, T_CURVE),
	F("Animations", animation_curve_camera, T_CURVE),
	F("Animations", animation_curve_mode, T_CURVE),
	F("Animations", animation_curve_impact, T_CURVE),
	F("Animations", animation_curve_opafadein, T_CURVE),
	F("Animations", animation_curve_opafadeout, T_CURVE),
	F("Animations", animation_curve_color, T_CURVE),

	F("Input", modkey, T_STR),
	F("Input", keyboard_layout, T_STR),
	F("Input", keyboard_options, T_STR),
	F("Input", repeat_rate, T_INT),
	F("Input", repeat_delay, T_INT),
	F("Input", cursor_size, T_INT),
	F("Input", cursor_theme, T_STR),
	F("Input", tap_to_click, T_BOOL),
	F("Input", tap_and_drag, T_BOOL),
	F("Input", drag_lock, T_BOOL),
	F("Input", natural_scrolling, T_BOOL),
	F("Input", disable_while_typing, T_BOOL),
	F("Input", left_handed, T_BOOL),
	F("Input", middle_button_emulation, T_BOOL),
	F("Input", scroll_method, T_STR),
	F("Input", click_method, T_STR),
	F("Input", send_events_mode, T_STR),
	F("Input", accel_profile, T_STR),
	F("Input", button_map, T_STR),
	F("Input", accel_speed, T_DOUBLE),
	F("Input", swipe_min_threshold, T_INT),

	F("Orbital", orbit_gap, T_DOUBLE),
	F("Orbital", orbit_speed, T_DOUBLE),
	F("Orbital", star_kepler, T_DOUBLE),
	F("Orbital", inclination, T_DOUBLE),
	F("Orbital", orbit_settle_rate, T_DOUBLE),
	F("Orbital", window_width, T_INT),
	F("Orbital", window_height, T_INT),
	F("Orbital", orbit_visible, T_BOOL),
	F("Orbital", orbit_color, T_COLOR),
	F("Orbital", orbit_opacity, T_DOUBLE),
	F("Orbital", orbit_thickness, T_DOUBLE),
	F("Orbital", orbit_glow, T_BOOL),
	F("Orbital", orbit_glow_width, T_DOUBLE),
	F("Orbital", orbit_glow_opacity, T_DOUBLE),
	F("Orbital", mass_scale, T_DOUBLE),
	F("Orbital", collision_scale, T_DOUBLE),
	F("Orbital", drag, T_DOUBLE),
	F("Orbital", stop_speed, T_DOUBLE),
	F("Orbital", restitution, T_DOUBLE),
	F("Orbital", max_speed, T_DOUBLE),
	F("Orbital", collision_min_speed, T_DOUBLE),
	F("Orbital", scatter, T_DOUBLE),
	F("Orbital", scatter_min, T_DOUBLE),
	F("Orbital", fling_gain, T_DOUBLE),
	F("Orbital", fling_sample_ms, T_INT),
	F("Orbital", impact_effects, T_BOOL),
	F("Orbital", impact_color, T_COLOR),
	F("Orbital", pulse_strength, T_DOUBLE),
	F("Orbital", star_glow, T_BOOL),
	F("Orbital", star_glow_color, T_COLOR),
	F("Orbital", star_glow_sigma, T_INT),
	F("Orbital", starfield, T_BOOL),
	F("Orbital", star_count, T_INT),
	F("Orbital", star_color, T_COLOR),
	F("Orbital", star_parallax, T_DOUBLE),
	F("Orbital", start_mode, T_STR),
	F("Orbital", zoom_min, T_DOUBLE),
	F("Orbital", zoom_max, T_DOUBLE),
	F("Orbital", zoom_step, T_DOUBLE),
	F("Orbital", camera_distance, T_DOUBLE),
	F("Orbital", orbital_pitch, T_DOUBLE),
	F("Orbital", orbital_yaw, T_DOUBLE),
	F("Orbital", fly_step, T_DOUBLE),
	F("Orbital", rotate_step, T_DOUBLE),
	F("Orbital", follow_new_windows, T_BOOL),
	F("Orbital", focus_fit, T_BOOL),
	F("Orbital", focus_fit_ratio, T_DOUBLE),
	F("Orbital", pan_inertia, T_BOOL),
	F("Orbital", pan_friction, T_DOUBLE),
};

static void
set_color(float *dst, unsigned long v, bool has_alpha)
{
	if (!has_alpha)
		v = (v << 8) | 0xff;
	dst[0] = ((v >> 24) & 0xff) / 255.0f;
	dst[1] = ((v >> 16) & 0xff) / 255.0f;
	dst[2] = ((v >> 8) & 0xff) / 255.0f;
	dst[3] = (v & 0xff) / 255.0f;
}

static void
color_hex(float *dst, unsigned long v)
{
	set_color(dst, v, true);
}

static char *
xstrdup(const char *s)
{
	char *d = strdup(s ? s : "");
	return d;
}

static void
set_str(char **dst, const char *s)
{
	char *n = xstrdup(s);
	if (!n)
		return;
	free(*dst);
	*dst = n;
}

static void
warnf(void (*warn)(const char *), const char *fmt, const char *a, const char *b)
{
	char buf[512];

	if (!warn)
		return;
	snprintf(buf, sizeof(buf), fmt, a ? a : "", b ? b : "");
	warn(buf);
}

static bool
parse_color(PyObject *v, float *dst)
{
	if (PyUnicode_Check(v)) {
		const char *s = PyUnicode_AsUTF8(v), *p;
		char *end;
		size_t digits;
		unsigned long n;

		if (!s)
			return false;
		p = s;
		if (p[0] == '#')
			p++;
		else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
			p += 2;
		digits = strlen(p);
		if (digits != 6 && digits != 8)
			return false;
		n = strtoul(p, &end, 16);
		if (*end)
			return false;
		set_color(dst, n, digits == 8);
		return true;
	}
	if (PyLong_Check(v) && !PyBool_Check(v)) {
		unsigned long n = PyLong_AsUnsignedLong(v);
		if (PyErr_Occurred()) {
			PyErr_Clear();
			return false;
		}
		set_color(dst, n, n > 0xffffffUL);
		return true;
	}
	if (PyList_Check(v) || PyTuple_Check(v)) {
		Py_ssize_t n = PySequence_Size(v), i;
		if (n != 4)
			return false;
		for (i = 0; i < 4; i++) {
			PyObject *it = PySequence_GetItem(v, i);
			double d;
			if (!it)
				return false;
			d = PyFloat_AsDouble(it);
			Py_DECREF(it);
			if (PyErr_Occurred()) {
				PyErr_Clear();
				return false;
			}
			dst[i] = (float)(d < 0.0 ? 0.0 : (d > 1.0 ? 1.0 : d));
		}
		return true;
	}
	return false;
}

static bool
parse_curve(PyObject *v, Curve *dst)
{
	double d[4];
	int i;

	if (PyUnicode_Check(v)) {
		const char *s = PyUnicode_AsUTF8(v);
		if (!s || sscanf(s, " %lf , %lf , %lf , %lf", &d[0], &d[1], &d[2], &d[3]) != 4)
			return false;
	} else if (PyList_Check(v) || PyTuple_Check(v)) {
		if (PySequence_Size(v) != 4)
			return false;
		for (i = 0; i < 4; i++) {
			PyObject *it = PySequence_GetItem(v, i);
			if (!it)
				return false;
			d[i] = PyFloat_AsDouble(it);
			Py_DECREF(it);
			if (PyErr_Occurred()) {
				PyErr_Clear();
				return false;
			}
		}
	} else {
		return false;
	}
	if (d[0] < 0 || d[0] > 1 || d[2] < 0 || d[2] > 1)
		return false;
	*dst = curve_make(d[0], d[1], d[2], d[3]);
	return true;
}

static bool
assign(Config *c, const Field *f, PyObject *v)
{
	char *base = (char *)c + f->off;

	switch (f->type) {
	case T_BOOL: {
		int t;

		if (PyUnicode_Check(v)) {
			const char *u = PyUnicode_AsUTF8(v);

			if (!u)
				return false;
			if (!strcasecmp(u, "true") || !strcasecmp(u, "yes") || !strcasecmp(u, "on") ||
					!strcmp(u, "1"))
				t = 1;
			else if (!strcasecmp(u, "false") || !strcasecmp(u, "no") || !strcasecmp(u, "off") ||
					!strcmp(u, "0"))
				t = 0;
			else
				return false;
			*(bool *)base = t != 0;
			return true;
		}
		t = PyObject_IsTrue(v);
		if (t < 0) {
			PyErr_Clear();
			return false;
		}
		*(bool *)base = t != 0;
		return true;
	}
	case T_INT: {
		double d;
		if (PyBool_Check(v) || !(PyLong_Check(v) || PyFloat_Check(v)))
			return false;
		d = PyFloat_AsDouble(v);
		if (PyErr_Occurred()) {
			PyErr_Clear();
			return false;
		}
		*(int *)base = (int)(d < 0 ? d - 0.5 : d + 0.5);
		return true;
	}
	case T_FLOAT:
	case T_DOUBLE: {
		double d;
		if (PyBool_Check(v) || !(PyLong_Check(v) || PyFloat_Check(v)))
			return false;
		d = PyFloat_AsDouble(v);
		if (PyErr_Occurred()) {
			PyErr_Clear();
			return false;
		}
		if (f->type == T_FLOAT)
			*(float *)base = (float)d;
		else
			*(double *)base = d;
		return true;
	}
	case T_STR: {
		const char *s;
		if (!PyUnicode_Check(v))
			return false;
		s = PyUnicode_AsUTF8(v);
		if (!s)
			return false;
		set_str((char **)base, s);
		return true;
	}
	case T_COLOR:
		return parse_color(v, (float *)base);
	case T_CURVE:
		return parse_curve(v, (Curve *)base);
	}
	return false;
}

static const Field *
find_field(const char *cls, const char *key)
{
	size_t i;

	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
		if (!strcmp(fields[i].cls, cls) && !strcmp(fields[i].key, key))
			return &fields[i];
	return NULL;
}

/* ------------------------------------------------------------- tables */

static void
free_keys(Config *c)
{
	size_t i;
	for (i = 0; i < c->nkeys; i++) {
		free(c->keys[i].key);
		free(c->keys[i].action);
		free(c->keys[i].sarg);
	}
	free(c->keys);
	c->keys = NULL;
	c->nkeys = 0;
}

static void
free_buttons(Config *c)
{
	size_t i;
	for (i = 0; i < c->nbuttons; i++) {
		free(c->buttons[i].action);
		free(c->buttons[i].sarg);
	}
	free(c->buttons);
	c->buttons = NULL;
	c->nbuttons = 0;
}

static void
free_gestures(Config *c)
{
	size_t i;
	for (i = 0; i < c->ngestures; i++) {
		free(c->gestures[i].kind);
		free(c->gestures[i].dir);
		free(c->gestures[i].action);
		free(c->gestures[i].sarg);
	}
	free(c->gestures);
	c->gestures = NULL;
	c->ngestures = 0;
}

static void
free_rules(Config *c)
{
	size_t i;
	for (i = 0; i < c->nrules; i++) {
		free(c->rules[i].appid);
		free(c->rules[i].title);
		free(c->rules[i].role);
	}
	free(c->rules);
	c->rules = NULL;
	c->nrules = 0;
}

static void
free_monrules(Config *c)
{
	size_t i;
	for (i = 0; i < c->nmonrules; i++) {
		free(c->monrules[i].name);
		free(c->monrules[i].transform);
	}
	free(c->monrules);
	c->monrules = NULL;
	c->nmonrules = 0;
}

static void
free_autostart(Config *c)
{
	size_t i;
	for (i = 0; i < c->nautostart; i++)
		free(c->autostart[i]);
	free(c->autostart);
	c->autostart = NULL;
	c->nautostart = 0;
}

void
config_free(Config *c)
{
	free(c->border_color_type);
	free(c->animation_type_open);
	free(c->animation_type_close);
	free(c->animation_type_tag);
	free(c->rootimage);
	free(c->modkey);
	free(c->keyboard_layout);
	free(c->keyboard_options);
	free(c->cursor_theme);
	free(c->scroll_method);
	free(c->click_method);
	free(c->send_events_mode);
	free(c->accel_profile);
	free(c->button_map);
	free(c->start_mode);
	free_keys(c);
	free_buttons(c);
	free_gestures(c);
	free_rules(c);
	free_monrules(c);
	free_autostart(c);
	memset(c, 0, sizeof(*c));
}

static uint32_t
parse_mods(const char *s)
{
	uint32_t m = 0;
	char buf[128], *tok, *save = NULL;

	snprintf(buf, sizeof(buf), "%s", s ? s : "");
	for (tok = strtok_r(buf, "|+ ", &save); tok; tok = strtok_r(NULL, "|+ ", &save)) {
		if (!strcasecmp(tok, "MODKEY"))
			m |= CFG_MODKEY;
		else if (!strcasecmp(tok, "SUPER") || !strcasecmp(tok, "LOGO") ||
				!strcasecmp(tok, "MOD4"))
			m |= CFG_MOD_LOGO;
		else if (!strcasecmp(tok, "ALT") || !strcasecmp(tok, "MOD1"))
			m |= CFG_MOD_ALT;
		else if (!strcasecmp(tok, "CTRL") || !strcasecmp(tok, "CONTROL"))
			m |= CFG_MOD_CTRL;
		else if (!strcasecmp(tok, "SHIFT"))
			m |= CFG_MOD_SHIFT;
	}
	return m;
}

static char *
item_str(PyObject *seq, Py_ssize_t i)
{
	PyObject *it, *s;
	char *out = NULL;
	const char *u;

	if (i >= PySequence_Size(seq))
		return NULL;
	it = PySequence_GetItem(seq, i);
	if (!it)
		return NULL;
	if (it == Py_None) {
		Py_DECREF(it);
		return NULL;
	}
	if (PyBool_Check(it))
		s = PyUnicode_FromString(it == Py_True ? "1" : "0");
	else
		s = PyObject_Str(it);
	Py_DECREF(it);
	if (!s) {
		PyErr_Clear();
		return NULL;
	}
	u = PyUnicode_AsUTF8(s);
	if (u)
		out = strdup(u);
	Py_DECREF(s);
	return out;
}

static void
split_action_args(PyObject *row, Py_ssize_t first, char **action, char **sarg, double *darg)
{
	*action = item_str(row, first);
	*sarg = item_str(row, first + 1);
	*darg = *sarg ? strtod(*sarg, NULL) : 0.0;
}

#define GROW(arr, n) do { \
	void *tmp_ = realloc((arr), sizeof(*(arr)) * ((n) + 1)); \
	if (!tmp_) goto oom; \
	(arr) = tmp_; memset(&(arr)[(n)], 0, sizeof(*(arr))); } while (0)

static bool
load_keys(Config *c, PyObject *list, void (*warn)(const char *))
{
	Py_ssize_t n, i;

	free_keys(c);
	if (!list || !(PyList_Check(list) || PyTuple_Check(list)))
		return true;
	n = PySequence_Size(list);
	for (i = 0; i < n; i++) {
		PyObject *row = PySequence_GetItem(list, i);
		CfgKey *k;
		char *mods;

		if (!row)
			continue;
		if (!(PyList_Check(row) || PyTuple_Check(row)) || PySequence_Size(row) < 3) {
			warnf(warn, "keys: entry %s is malformed (need [mods, key, action, ...])", NULL, NULL);
			Py_DECREF(row);
			continue;
		}
		GROW(c->keys, c->nkeys);
		k = &c->keys[c->nkeys];
		mods = item_str(row, 0);
		k->mods = parse_mods(mods);
		free(mods);
		k->key = item_str(row, 1);
		split_action_args(row, 2, &k->action, &k->sarg, &k->darg);
		if (!k->key || !k->action) {
			free(k->key);
			free(k->action);
			free(k->sarg);
			Py_DECREF(row);
			continue;
		}
		c->nkeys++;
		Py_DECREF(row);
	}
	return true;
oom:
	return false;
}

static uint32_t
button_code(const char *s, int *scroll)
{
	*scroll = 0;
	if (!s)
		return 0;
	if (!strcasecmp(s, "BTN_LEFT"))
		return 0x110;
	if (!strcasecmp(s, "BTN_RIGHT"))
		return 0x111;
	if (!strcasecmp(s, "BTN_MIDDLE"))
		return 0x112;
	if (!strcasecmp(s, "BTN_SIDE"))
		return 0x113;
	if (!strcasecmp(s, "BTN_EXTRA"))
		return 0x114;
	if (!strcasecmp(s, "SCROLL_UP"))
		*scroll = -1;
	else if (!strcasecmp(s, "SCROLL_DOWN"))
		*scroll = 1;
	return 0;
}

static bool
load_buttons(Config *c, PyObject *list, void (*warn)(const char *))
{
	Py_ssize_t n, i;

	free_buttons(c);
	if (!list || !(PyList_Check(list) || PyTuple_Check(list)))
		return true;
	n = PySequence_Size(list);
	for (i = 0; i < n; i++) {
		PyObject *row = PySequence_GetItem(list, i);
		CfgButton *b;
		char *click, *mods, *btn;

		if (!row)
			continue;
		if (!(PyList_Check(row) || PyTuple_Check(row)) || PySequence_Size(row) < 4) {
			warnf(warn, "buttons: entry %s is malformed (need [click, mods, button, action, ...])", NULL, NULL);
			Py_DECREF(row);
			continue;
		}
		GROW(c->buttons, c->nbuttons);
		b = &c->buttons[c->nbuttons];
		click = item_str(row, 0);
		mods = item_str(row, 1);
		btn = item_str(row, 2);
		b->click = (click && !strcasecmp(click, "ClkRoot")) ? CFG_CLK_ROOT : CFG_CLK_CLIENT;
		b->mods = parse_mods(mods);
		b->button = button_code(btn, &b->scroll);
		free(click);
		free(mods);
		if (!b->button && !b->scroll) {
			warnf(warn, "buttons: unknown button name '%s'", btn, NULL);
			free(btn);
			Py_DECREF(row);
			continue;
		}
		free(btn);
		split_action_args(row, 3, &b->action, &b->sarg, &b->darg);
		if (!b->action) {
			free(b->sarg);
			Py_DECREF(row);
			continue;
		}
		c->nbuttons++;
		Py_DECREF(row);
	}
	return true;
oom:
	return false;
}

static bool
has_word_root(const char *s)
{
	size_t i;

	if (!s)
		return false;
	for (i = 0; s[i]; i++)
		if (!strncasecmp(s + i, "root", 4))
			return true;
	return false;
}

/* Gestures (touchpad) */
static bool
load_gestures(Config *c, PyObject *list, void (*warn)(const char *))
{
	Py_ssize_t n, i;

	free_gestures(c);
	if (!list || !(PyList_Check(list) || PyTuple_Check(list)))
		return true;
	n = PySequence_Size(list);
	for (i = 0; i < n; i++) {
		PyObject *row = PySequence_GetItem(list, i);
		CfgGesture *g;
		char *fingers, *target = NULL;
		bool zoomlike, ok = true;
		Py_ssize_t first;

		if (!row)
			continue;
		if (!(PyList_Check(row) || PyTuple_Check(row)) || PySequence_Size(row) < 4) {
			warnf(warn, "gestures: entry %s is malformed (need [kind, ..., fingers, action, ...])", NULL, NULL);
			Py_DECREF(row);
			continue;
		}
		GROW(c->gestures, c->ngestures);
		g = &c->gestures[c->ngestures];
		g->kind = item_str(row, 0);
		zoomlike = g->kind && (!strcasecmp(g->kind, "TZOOM") || !strcasecmp(g->kind, "TROTATE"));
		if (zoomlike && PySequence_Size(row) < 5) {
			warnf(warn, "gestures: %s needs [kind, target, direction, fingers, action, ...]", g->kind, NULL);
			ok = false;
		}
		if (ok && zoomlike) {
			target = item_str(row, 1);
			g->click = has_word_root(target) ? CFG_CLK_ROOT : CFG_CLK_CLIENT;
			g->dir = item_str(row, 2);
			fingers = item_str(row, 3);
			first = 4;
		} else {
			g->dir = item_str(row, 1);   /* SWIPE / PINCH: the direction; TRAVEL */
			fingers = item_str(row, 2);
			first = 3;
		}
		free(target);
		g->fingers = fingers ? atoi(fingers) : 3;
		free(fingers);
		if (ok)
			split_action_args(row, first, &g->action, &g->sarg, &g->darg);
		if (ok && g->kind && !strcasecmp(g->kind, "TRAVEL"))
			g->mods = parse_mods(g->dir);
		if (ok && g->kind && !zoomlike && strcasecmp(g->kind, "TRAVEL") &&
				strcasecmp(g->kind, "SWIPE") && strcasecmp(g->kind, "PINCH")) {
			warnf(warn, "gestures: unknown kind '%s' (SWIPE, TRAVEL, TZOOM, TROTATE, PINCH)", g->kind, NULL);
			ok = false;
		}
		if (!ok || !g->kind || !g->dir || !g->action || g->fingers < 1) {
			free(g->kind);
			free(g->dir);
			free(g->action);
			free(g->sarg);
			Py_DECREF(row);
			continue;
		}
		c->ngestures++;
		Py_DECREF(row);
	}
	return true;
oom:
	return false;
}

static PyObject *
dict_get(PyObject *d, const char *k)
{
	PyObject *v = PyDict_GetItemString(d, k);
	return (v && v != Py_None) ? v : NULL;
}

static char *
dict_str(PyObject *d, const char *k)
{
	PyObject *v = dict_get(d, k);
	const char *s;

	if (!v || !PyUnicode_Check(v) || !(s = PyUnicode_AsUTF8(v)))
		return NULL;
	return strdup(s);
}

static int
dict_int(PyObject *d, const char *k, int def)
{
	PyObject *v = dict_get(d, k);
	long n;

	if (!v)
		return def;
	if (PyBool_Check(v))
		return v == Py_True;
	if (!PyLong_Check(v))
		return def;
	n = PyLong_AsLong(v);
	if (PyErr_Occurred()) {
		PyErr_Clear();
		return def;
	}
	return (int)n;
}

static bool
load_rules(Config *c, PyObject *list)
{
	Py_ssize_t n, i;

	free_rules(c);
	if (!list || !(PyList_Check(list) || PyTuple_Check(list)))
		return true;
	n = PySequence_Size(list);
	for (i = 0; i < n; i++) {
		PyObject *d = PySequence_GetItem(list, i);
		CfgRule *r;

		if (!d)
			continue;
		if (!PyDict_Check(d)) {
			Py_DECREF(d);
			continue;
		}
		GROW(c->rules, c->nrules);
		r = &c->rules[c->nrules++];
		r->appid = dict_str(d, "appid");
		r->title = dict_str(d, "title");
		r->role = dict_str(d, "role");
		r->fullscreen = dict_int(d, "fullscreen", -1);
		r->monitor = dict_int(d, "monitor", -1);
		r->tag = dict_int(d, "tag", 0);
		r->width = dict_int(d, "width", 0);
		r->height = dict_int(d, "height", 0);
		Py_DECREF(d);
	}
	return true;
oom:
	return false;
}

static bool
load_monrules(Config *c, PyObject *list)
{
	Py_ssize_t n, i;

	free_monrules(c);
	if (!list || !(PyList_Check(list) || PyTuple_Check(list)))
		return true;
	n = PySequence_Size(list);
	for (i = 0; i < n; i++) {
		PyObject *row = PySequence_GetItem(list, i);
		CfgMonRule *m;
		char *scale, *x, *y;

		if (!row)
			continue;
		if (!(PyList_Check(row) || PyTuple_Check(row)) || PySequence_Size(row) < 5) {
			Py_DECREF(row);
			continue;
		}
		GROW(c->monrules, c->nmonrules);
		m = &c->monrules[c->nmonrules++];
		m->name = item_str(row, 0);
		scale = item_str(row, 1);
		m->scale = scale ? strtod(scale, NULL) : 1.0;
		if (m->scale <= 0.0)
			m->scale = 1.0;
		free(scale);
		m->transform = item_str(row, 2);
		x = item_str(row, 3);
		y = item_str(row, 4);
		m->x = x ? atoi(x) : -1;
		m->y = y ? atoi(y) : -1;
		free(x);
		free(y);
		Py_DECREF(row);
	}
	return true;
oom:
	return false;
}

static bool
load_autostart(Config *c, PyObject *list)
{
	Py_ssize_t n, i;

	free_autostart(c);
	if (!list || !(PyList_Check(list) || PyTuple_Check(list)))
		return true;
	n = PySequence_Size(list);
	for (i = 0; i < n; i++) {
		PyObject *it = PySequence_GetItem(list, i);
		const char *s;

		if (!it)
			continue;
		if (PyUnicode_Check(it) && (s = PyUnicode_AsUTF8(it)) && *s) {
			GROW(c->autostart, c->nautostart);
			c->autostart[c->nautostart] = strdup(s);
			if (c->autostart[c->nautostart])
				c->nautostart++;
		}
		Py_DECREF(it);
	}
	return true;
oom:
	return false;
}

/* ------------------------------------------------------------- apply */

static void
apply_globals(Config *c, PyObject *globals, void (*warn)(const char *))
{
	static const char *classes[] = { "Appearance", "Blur", "Border_Details",
		"Animations", "Input", "Orbital", "Tags" };
	size_t i;

	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		const Field *f = &fields[i];
		PyObject *cls = PyDict_GetItemString(globals, f->cls), *v = NULL;

		if (cls && PyType_Check(cls)) {
			v = PyObject_GetAttrString(cls, f->key);
			if (!v)
				PyErr_Clear();
		}
		if (!v) {
			v = PyDict_GetItemString(globals, f->key);
			Py_XINCREF(v);
		}
		if (!v)
			continue;
		if (!assign(c, f, v))
			warnf(warn, "config: invalid value for %s", f->key, NULL);
		Py_DECREF(v);
	}

	/* Warn about unknown names inside the known classes (typos) */
	for (i = 0; i < sizeof(classes) / sizeof(classes[0]); i++) {
		PyObject *cls = PyDict_GetItemString(globals, classes[i]), *dict, *keys;
		Py_ssize_t n, j;

		if (!cls || !PyType_Check(cls))
			continue;
		dict = PyObject_GetAttrString(cls, "__dict__");
		if (!dict) {
			PyErr_Clear();
			continue;
		}
		keys = PyMapping_Keys(dict);
		if (keys) {
			n = PySequence_Size(keys);
			for (j = 0; j < n; j++) {
				PyObject *k = PySequence_GetItem(keys, j);
				const char *name = k && PyUnicode_Check(k) ? PyUnicode_AsUTF8(k) : NULL;
				if (name && name[0] != '_' && !find_field(classes[i], name))
					warnf(warn, "config: unknown setting %s", name, NULL);
				Py_XDECREF(k);
			}
			Py_DECREF(keys);
		} else {
			PyErr_Clear();
		}
		Py_DECREF(dict);
	}

	load_keys(c, PyDict_GetItemString(globals, "keys"), warn);
	load_buttons(c, PyDict_GetItemString(globals, "buttons"), warn);
	load_gestures(c, PyDict_GetItemString(globals, "gestures"), warn);
	load_rules(c, PyDict_GetItemString(globals, "rules"));
	load_monrules(c, PyDict_GetItemString(globals, "monrules"));
	load_autostart(c, PyDict_GetItemString(globals, "autostart"));
}

static char *
read_file(const char *path)
{
	FILE *fp = fopen(path, "rb");
	long size;
	char *buf;

	if (!fp)
		return NULL;
	if (fseek(fp, 0, SEEK_END) || (size = ftell(fp)) < 0 || size > (1 << 24) ||
			fseek(fp, 0, SEEK_SET)) {
		fclose(fp);
		return NULL;
	}
	buf = malloc((size_t)size + 1);
	if (!buf || fread(buf, 1, (size_t)size, fp) != (size_t)size) {
		free(buf);
		fclose(fp);
		return NULL;
	}
	buf[size] = 0;
	fclose(fp);
	return buf;
}

static void
py_error_text(char *err, size_t errlen, const char *path)
{
	PyObject *type, *value, *tb, *s;
	const char *u = NULL;

	PyErr_Fetch(&type, &value, &tb);
	PyErr_NormalizeException(&type, &value, &tb);
	if (value && (s = PyObject_Str(value))) {
		u = PyUnicode_AsUTF8(s);
		snprintf(err, errlen, "%s: %s", path, u ? u : "python error");
		Py_DECREF(s);
	} else {
		snprintf(err, errlen, "%s: python error", path);
	}
	PyErr_Clear();
	Py_XDECREF(type);
	Py_XDECREF(value);
	Py_XDECREF(tb);
}

/* Executes a file in `globals` */
static bool
run_file(const char *path, PyObject *globals, char *err, size_t errlen)
{
	char *src = read_file(path);
	PyObject *code, *res;

	if (!src) {
		snprintf(err, errlen, "%s: cannot read file", path);
		return false;
	}
	code = Py_CompileString(src, path, Py_file_input);
	free(src);
	if (!code) {
		py_error_text(err, errlen, path);
		return false;
	}
	res = PyEval_EvalCode(code, globals, globals);
	Py_DECREF(code);
	if (!res) {
		py_error_text(err, errlen, path);
		return false;
	}
	Py_DECREF(res);
	return true;
}

/* ----------------------------------------------------------- validation */

static bool
fix_d(void (*warn)(const char *), const char *name, double *v, double lo, double hi)
{
	double fixed = *v;
	char buf[256];

	if (isnan(fixed))
		fixed = lo;
	else if (fixed < lo)
		fixed = lo;
	else if (fixed > hi)
		fixed = hi;
	if (fixed == *v)
		return false;
	if (warn) {
		snprintf(buf, sizeof(buf), "config: %s = %g is outside %g..%g, using %g",
			name, *v, lo, hi, fixed);
		warn(buf);
	}
	*v = fixed;
	return true;
}

#define FIXD(field, lo, hi) fix_d(warn, #field, &c->field, (lo), (hi))
#define FIXF(field, lo, hi) do { double t_ = c->field; \
	if (fix_d(warn, #field, &t_, (lo), (hi))) c->field = (float)t_; } while (0)
#define FIXI(field, lo, hi) do { double t_ = c->field; \
	if (fix_d(warn, #field, &t_, (lo), (hi))) c->field = (int)t_; } while (0)

static void
fix_enum(void (*warn)(const char *), const char *name, char **s,
		const char *const *allowed, size_t n, const char *def)
{
	size_t i;
	char buf[320];

	for (i = 0; i < n; i++) {
		if (*s && !strcasecmp(*s, allowed[i])) {
			if (strcmp(*s, allowed[i]))
				set_str(s, allowed[i]);
			return;
		}
	}
	if (warn) {
		snprintf(buf, sizeof(buf), "config: unknown value '%s' for %s, using '%s'",
			*s ? *s : "", name, def);
		warn(buf);
	}
	set_str(s, def);
}

#define ENUM(field, def, ...) do { \
	static const char *const a_[] = { __VA_ARGS__ }; \
	fix_enum(warn, #field, &c->field, a_, sizeof(a_) / sizeof(a_[0]), (def)); } while (0)

/* "~" and "~/x" in a path become the home directory */
static void
expand_home(char **s)
{
	const char *home;
	char *n;
	size_t len;

	if (!*s || (*s)[0] != '~' || ((*s)[1] && (*s)[1] != '/'))
		return;
	home = getenv("HOME");
	if (!home || !*home)
		return;
	len = strlen(home) + strlen(*s + 1) + 1;
	if (!(n = malloc(len)))
		return;
	snprintf(n, len, "%s%s", home, *s + 1);
	free(*s);
	*s = n;
}

/* Brings every setting into a range the compositor can work with */
static void
sanitize(Config *c, void (*warn)(const char *))
{
	static const char *const anim_types[] = { "zoom", "fade", "none" };
	static const char *const known_transforms[] = { "WL_OUTPUT_TRANSFORM_NORMAL",
		"WL_OUTPUT_TRANSFORM_90", "WL_OUTPUT_TRANSFORM_180", "WL_OUTPUT_TRANSFORM_270",
		"WL_OUTPUT_TRANSFORM_FLIPPED", "WL_OUTPUT_TRANSFORM_FLIPPED_90",
		"WL_OUTPUT_TRANSFORM_FLIPPED_180", "WL_OUTPUT_TRANSFORM_FLIPPED_270" };
	size_t i, j;

	fix_enum(warn, "animation_type_open", &c->animation_type_open, anim_types, 3, "zoom");
	fix_enum(warn, "animation_type_close", &c->animation_type_close, anim_types, 3, "zoom");
	{
		static const char *const tag_types[] = { "slide", "fade", "zoom", "none" };

		fix_enum(warn, "animation_type_tag", &c->animation_type_tag, tag_types, 4, "slide");
	}
	ENUM(border_color_type, "BrdStartEnd", "BrdOriginal", "BrdStart", "BrdEnd", "BrdStartEnd");
	ENUM(start_mode, "space", "space", "orbital");
	if (c->modkey && (!strcasecmp(c->modkey, "logo") || !strcasecmp(c->modkey, "mod4") ||
			!strcasecmp(c->modkey, "win")))
		set_str(&c->modkey, "super");
	if (c->modkey && !strcasecmp(c->modkey, "mod1"))
		set_str(&c->modkey, "alt");
	ENUM(modkey, "super", "super", "alt");
	ENUM(scroll_method, "LIBINPUT_CONFIG_SCROLL_2FG", "LIBINPUT_CONFIG_SCROLL_NO_SCROLL",
		"LIBINPUT_CONFIG_SCROLL_2FG", "LIBINPUT_CONFIG_SCROLL_EDGE",
		"LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN");
	ENUM(click_method, "LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS",
		"LIBINPUT_CONFIG_CLICK_METHOD_NONE", "LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS",
		"LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER");
	ENUM(send_events_mode, "LIBINPUT_CONFIG_SEND_EVENTS_ENABLED",
		"LIBINPUT_CONFIG_SEND_EVENTS_ENABLED", "LIBINPUT_CONFIG_SEND_EVENTS_DISABLED",
		"LIBINPUT_CONFIG_SEND_EVENTS_DISABLED_ON_EXTERNAL_MOUSE");
	ENUM(accel_profile, "LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE",
		"LIBINPUT_CONFIG_ACCEL_PROFILE_NONE", "LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT",
		"LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE");
	ENUM(button_map, "LIBINPUT_CONFIG_TAP_MAP_LRM", "LIBINPUT_CONFIG_TAP_MAP_LRM",
		"LIBINPUT_CONFIG_TAP_MAP_LMR");
	for (i = 0; i < c->nmonrules; i++) {
		bool ok = false;
		char buf[256];

		for (j = 0; j < sizeof(known_transforms) / sizeof(known_transforms[0]); j++)
			if (c->monrules[i].transform && !strcmp(c->monrules[i].transform, known_transforms[j]))
				ok = true;
		if (!ok && warn) {
			snprintf(buf, sizeof(buf), "config: monrules: unknown transform '%s', using normal",
				c->monrules[i].transform ? c->monrules[i].transform : "");
			warn(buf);
		}
	}

	/* Appearance and effects */
	FIXF(scenefx_opacity_inactive, 0.0, 1.0);
	FIXF(scenefx_opacity_active, 0.0, 1.0);
	FIXI(scenefx_shadow_blur_sigma, 0, 500);
	FIXI(scenefx_shadow_blur_sigma_focus, 0, 500);
	FIXI(scenefx_corner_radius, 0, 500);
	FIXI(blur_radius, 0, 64);
	FIXI(blur_num_passes, 1, 8);
	FIXF(blur_noise, 0.0, 1.0);
	FIXF(blur_brightness, 0.0, 4.0);
	FIXF(blur_contrast, 0.0, 4.0);
	FIXF(blur_saturation, 0.0, 4.0);
	FIXI(borderpx, 0, 100);
	FIXI(borderspx, 0, 100);
	FIXI(borderepx, 0, 100);
	FIXI(borderspx_offset, 0, 100);
	FIXI(borderepx_negative_offset, -100, 100);

	/* Animations */
	FIXF(zoom_initial_ratio, 0.0, 4.0);
	FIXF(fadein_begin_opacity, 0.0, 1.0);
	FIXF(fadeout_begin_opacity, 0.0, 1.0);
	FIXI(animation_duration_open, 0, 60000);
	FIXI(animation_duration_close, 0, 60000);
	FIXI(animation_duration_focus, 0, 60000);
	FIXI(animation_duration_camera, 0, 60000);
	FIXI(animation_duration_mode, 0, 60000);
	FIXI(animation_duration_zoom, 0, 60000);
	FIXI(animation_duration_impact, 0, 60000);
	FIXI(animation_duration_orbit, 0, 60000);
	FIXI(animation_duration_fly, 0, 60000);
	FIXI(animation_duration_color, 0, 60000);
	FIXI(animation_duration_tag, 0, 60000);
	FIXD(tag_slide_distance, 0.0, 4.0);
	FIXF(tag_slide_fadeout, 0.0, 1.0);
	FIXI(tags, 1, CFG_MAX_TAGS);
	FIXD(rootimage_zoom, 1.0, 4.0);
	FIXD(rootimage_pan, 0.0, 2.0);
	expand_home(&c->rootimage);
	for (i = 0; i < c->nrules; i++)
		if (c->rules[i].tag < 0 || c->rules[i].tag > c->tags) {
			if (warn)
				warn("config: a rule has a tag outside 1..tags, ignoring its tag");
			c->rules[i].tag = 0;
		}

	/* Input */
	FIXI(repeat_rate, 0, 1000);
	FIXI(repeat_delay, 0, 10000);
	FIXI(cursor_size, 8, 256);
	FIXD(accel_speed, -1.0, 1.0);
	FIXI(swipe_min_threshold, 0, 10000);

	/* Orbital: layout, rings, physics */
	FIXD(orbit_gap, 0.0, 10000.0);
	FIXD(orbit_speed, -3600.0, 3600.0);
	FIXD(star_kepler, -4.0, 8.0);
	FIXD(inclination, -90.0, 90.0);
	FIXD(orbit_settle_rate, 0.01, 1000.0);
	FIXI(window_width, 50, 30000);
	FIXI(window_height, 50, 30000);
	FIXD(orbit_opacity, 0.0, 1.0);
	FIXD(orbit_thickness, 0.1, 50.0);
	FIXD(orbit_glow_width, 0.0, 100.0);
	FIXD(orbit_glow_opacity, 0.0, 1.0);
	FIXD(mass_scale, 0.001, 1000.0);
	FIXD(collision_scale, 0.1, 10.0);
	FIXD(drag, 0.0, 100.0);
	FIXD(stop_speed, 0.0, 10000.0);
	FIXD(restitution, 0.0, 1.0);
	FIXD(max_speed, 10.0, 100000.0);
	FIXD(collision_min_speed, 0.0, 100000.0);
	FIXD(scatter, 0.0, 100.0);
	FIXD(scatter_min, 0.0, 10000.0);
	FIXD(fling_gain, 0.0, 100.0);
	FIXI(fling_sample_ms, 1, 2000);
	FIXD(pulse_strength, 0.0, 1.0);
	FIXI(star_glow_sigma, 0, 1000);
	FIXI(star_count, 0, 10000);
	FIXD(star_parallax, -100.0, 100.0);

	/* Orbital: camera */
	FIXD(zoom_min, 0.001, 1000.0);
	FIXD(zoom_max, 0.001, 1000.0);
	if (c->zoom_max < c->zoom_min) {
		double t = c->zoom_min;

		if (warn)
			warn("config: zoom_max is smaller than zoom_min, swapping them");
		c->zoom_min = c->zoom_max;
		c->zoom_max = t;
	}
	if (!(c->zoom_step >= 1.001)) {
		if (warn)
			warn("config: zoom_step must be greater than 1, using 1.15");
		c->zoom_step = 1.15;
	}
	FIXD(zoom_step, 1.001, 10.0);
	if (!(c->camera_distance >= 100.0)) {
		if (warn)
			warn("config: camera_distance must be at least 100, using 1400");
		c->camera_distance = 1400.0;
	}
	FIXD(camera_distance, 100.0, 1000000.0);
	FIXD(orbital_pitch, 1.0, 90.0);
	FIXD(orbital_yaw, -360.0, 360.0);
	FIXD(fly_step, 0.0, 100000.0);
	FIXD(rotate_step, 0.0, 360.0);
	FIXD(focus_fit_ratio, 0.05, 1.0);
	FIXD(pan_friction, 0.0, 100.0);
}

bool
config_load(Config *c, const char *default_path, const char *user_path,
		char *err, size_t errlen, void (*warn)(const char *msg))
{
	Config tmp;
	PyObject *globals;
	bool ok = true;

	if (err && errlen)
		err[0] = 0;
	if (!Py_IsInitialized()) {
		PyConfig cfg;
		PyConfig_InitIsolatedConfig(&cfg);
		cfg.install_signal_handlers = 0;
		if (PyStatus_Exception(Py_InitializeFromConfig(&cfg))) {
			PyConfig_Clear(&cfg);
			snprintf(err, errlen, "cannot initialise the embedded python interpreter");
			return false;
		}
		PyConfig_Clear(&cfg);
	}

	memset(&tmp, 0, sizeof(tmp));
	config_defaults(&tmp);

	globals = PyDict_New();
	if (!globals || PyDict_SetItemString(globals, "__builtins__", PyEval_GetBuiltins()) < 0) {
		Py_XDECREF(globals);
		config_free(&tmp);
		snprintf(err, errlen, "out of memory");
		return false;
	}
	PyDict_SetItemString(globals, "__name__", PyUnicode_FromString("progressive_config"));

	if (default_path && access(default_path, R_OK) == 0) {
		if (!run_file(default_path, globals, err, errlen)) {
			ok = false;
			goto out;
		}
		apply_globals(&tmp, globals, warn);
	}
	if (user_path && (!default_path || strcmp(default_path, user_path)) &&
			access(user_path, R_OK) == 0) {
		PyObject *g2 = PyDict_Copy(globals);
		if (!g2) {
			ok = false;
			snprintf(err, errlen, "out of memory");
			goto out;
		}
		if (!run_file(user_path, g2, err, errlen)) {
			Py_DECREF(g2);
			ok = false;
			goto out;
		}
		apply_globals(&tmp, g2, warn);
		Py_DECREF(g2);
	}
out:
	Py_DECREF(globals);
	if (!ok) {
		config_free(&tmp);
		return false;
	}
	sanitize(&tmp, warn);
	config_free(c);
	*c = tmp;
	return true;
}

OrbitParams
config_orbit_params(const Config *c)
{
	OrbitParams p;

	orbit_params_default(&p);
	p.orbit_gap = c->orbit_gap;
	p.orbit_speed = c->orbit_speed;
	p.star_kepler = c->star_kepler;
	p.inclination = c->inclination;
	p.settle_rate = c->orbit_settle_rate;
	p.mass_scale = c->mass_scale;
	p.collision_scale = c->collision_scale;
	p.drag = c->drag;
	p.stop_speed = c->stop_speed;
	p.restitution = clampd(c->restitution, 0.0, 1.0);
	p.max_speed = c->max_speed;
	p.collision_min_speed = c->collision_min_speed;
	p.scatter = c->scatter;
	p.scatter_min = c->scatter_min;
	p.fling_gain = c->fling_gain;
	return p;
}

void
config_defaults(Config *c)
{
	memset(c, 0, sizeof(*c));
	c->sloppyfocus = true;
	color_hex(c->rootcolor, 0x05060aff);
	color_hex(c->fullscreen_bg, 0x000000ff);
	set_str(&c->rootimage, "");
	c->rootimage_zoom = 1.35;
	c->rootimage_pan = 0.3;
	c->rootimage_animations = true;
	c->rootimage_stars_visible = false;
	c->tags = 9;
	set_str(&c->animation_type_tag, "slide");
	c->animation_duration_tag = 400;
	c->animation_curve_tag = curve_make(0.28, 0.67, 0.28, 1.04);
	c->tag_slide_distance = 1.0;
	c->tag_slide_fadeout = 1.0f;
	c->tag_slide_fullview = false;
	c->tag_animation_only_open = true;
	c->scenefx_opacity_inactive = 0.96f;
	c->scenefx_opacity_active = 1.0f;
	c->scenefx_shadow = true;
	color_hex(c->scenefx_shadow_color, 0x00000080);
	color_hex(c->scenefx_shadow_color_focus, 0x000000b0);
	c->scenefx_shadow_blur_sigma = 20;
	c->scenefx_shadow_blur_sigma_focus = 30;
	c->scenefx_corner_radius = 12;

	c->blur = true;
	c->blur_radius = 5;
	c->blur_num_passes = 3;
	c->blur_noise = 0.02f;
	c->blur_brightness = 0.9f;
	c->blur_contrast = 0.9f;
	c->blur_saturation = 1.1f;

	c->borderpx = 0;
	c->borderspx = 3;
	c->borderepx = 2;
	c->borderspx_offset = 2;
	c->borderepx_negative_offset = 0;
	color_hex(c->urgentcolor, 0xffffffff);
	color_hex(c->bordercolor, 0xafa9a5ff);
	color_hex(c->focuscolor, 0xafa9a5ff);
	color_hex(c->borderscolor, 0x65727aff);
	color_hex(c->borders_focuscolor, 0x8e9ea7ff);
	color_hex(c->borders_urgentcolor, 0xe8e9e8ff);
	color_hex(c->borderecolor, 0x20272aff);
	color_hex(c->bordere_focuscolor, 0x20272aff);
	color_hex(c->bordere_urgentcolor, 0x20272aff);
	set_str(&c->border_color_type, "BrdStartEnd");

	set_str(&c->animation_type_open, "zoom");
	set_str(&c->animation_type_close, "zoom");
	c->zoom_initial_ratio = 0.35f;
	c->fadein_begin_opacity = 0.0f;
	c->fadeout_begin_opacity = 1.0f;
	c->animation_duration_open = 450;
	c->animation_duration_close = 320;
	c->animation_duration_focus = 220;
	c->animation_duration_camera = 750;
	c->animation_duration_mode = 950;
	c->animation_duration_zoom = 320;
	c->animation_duration_impact = 700;
	c->animation_duration_orbit = 500;
	c->animation_duration_fly = 140;
	c->animation_duration_color = 700;
	c->animation_curve_open = curve_make(0.46, 1.0, 0.29, 0.99);
	c->animation_curve_close = curve_make(0.46, 1.0, 0.29, 0.99);
	c->animation_curve_focus = curve_make(0.46, 1.0, 0.29, 0.99);
	c->animation_curve_camera = curve_make(0.46, 1.0, 0.29, 0.99);
	c->animation_curve_mode = curve_make(0.65, 0.0, 0.35, 1.0);
	c->animation_curve_impact = curve_make(0.22, 1.0, 0.36, 1.0);
	c->animation_curve_opafadein = curve_make(0.46, 1.0, 0.29, 0.99);
	c->animation_curve_opafadeout = curve_make(0.5, 0.5, 0.5, 0.5);
	c->animation_curve_color = curve_make(0.4, 0.0, 0.2, 1.0);

	set_str(&c->modkey, "super");
	set_str(&c->keyboard_layout, "us");
	set_str(&c->keyboard_options, "");
	c->repeat_rate = 25;
	c->repeat_delay = 600;
	c->cursor_size = 20;
	set_str(&c->cursor_theme, "");
	c->tap_to_click = c->tap_and_drag = c->drag_lock = true;
	c->disable_while_typing = true;
	set_str(&c->scroll_method, "LIBINPUT_CONFIG_SCROLL_2FG");
	set_str(&c->click_method, "LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS");
	set_str(&c->send_events_mode, "LIBINPUT_CONFIG_SEND_EVENTS_ENABLED");
	set_str(&c->accel_profile, "LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE");
	set_str(&c->button_map, "LIBINPUT_CONFIG_TAP_MAP_LRM");
	c->swipe_min_threshold = 20;

	c->orbit_gap = 36.0;
	c->orbit_speed = 14.0;
	c->star_kepler = 1.0;
	c->inclination = 0.0;
	c->orbit_settle_rate = 5.0;
	c->window_width = 900;
	c->window_height = 580;
	c->orbit_visible = true;
	color_hex(c->orbit_color, 0x9db4ffff);
	c->orbit_opacity = 0.5;
	c->orbit_thickness = 1.0;
	c->orbit_glow = true;
	c->orbit_glow_width = 5.0;
	c->orbit_glow_opacity = 0.12;
	c->mass_scale = 1.0;
	c->collision_scale = 1.12;
	c->drag = 1.7;
	c->stop_speed = 40.0;
	c->restitution = 0.82;
	c->max_speed = 7000.0;
	c->collision_min_speed = 25.0;
	c->scatter = 0.9;
	c->scatter_min = 260.0;
	c->fling_gain = 1.0;
	c->fling_sample_ms = 90;
	c->impact_effects = true;
	color_hex(c->impact_color, 0xdbe6ffff);
	c->pulse_strength = 0.045;
	c->star_glow = true;
	color_hex(c->star_glow_color, 0xffc866a0);
	c->star_glow_sigma = 60;
	c->starfield = true;
	c->star_count = 140;
	color_hex(c->star_color, 0xffffffff);
	c->star_parallax = 1.0;
	set_str(&c->start_mode, "space");
	c->zoom_min = 0.08;
	c->zoom_max = 3.0;
	c->zoom_step = 1.15;
	c->camera_distance = 1400.0;
	c->orbital_pitch = 38.0;
	c->orbital_yaw = 22.0;
	c->fly_step = 160.0;
	c->rotate_step = 6.0;
	c->follow_new_windows = true;
	c->focus_fit = true;
	c->focus_fit_ratio = 0.8;
	c->pan_inertia = true;
	c->pan_friction = 3.5;
}
