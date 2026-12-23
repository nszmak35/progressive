/* Progressive configuration */
#ifndef PROGRESSIVE_CONFIG_H
#define PROGRESSIVE_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../core/orbit.h"

/* Same bit values as WLR_MODIFIER_* */
#define CFG_MOD_SHIFT 1u
#define CFG_MOD_CTRL  4u
#define CFG_MOD_ALT   8u
#define CFG_MOD_LOGO  64u
/* "MODKEY": replaced by the configured Input.modkey at match time */
#define CFG_MODKEY    (1u << 31)

#define CFG_MAX_TAGS 32

enum { CFG_CLK_CLIENT = 0, CFG_CLK_ROOT = 1 };

typedef struct {
	uint32_t mods;
	char *key;       /* xkb keysym name, e.g. "Return" or "a" */
	char *action;
	char *sarg;      /* argument as text (may be NULL) */
	double darg;     /* argument as number (0 if not numeric) */
} CfgKey;

typedef struct {
	int click;       /* CFG_CLK_* */
	uint32_t mods;
	uint32_t button;
	int scroll;
	char *action;
	char *sarg;
	double darg;
} CfgButton;

typedef struct {
	char *kind;
	char *dir;       /* left/right/up/down, in/out */
	uint32_t mods;
	int click;       /* TZOOM / TROTATE */
	int fingers;
	char *action;
	char *sarg;
	double darg;
} CfgGesture;

typedef struct {
	char *appid;
	char *title;     /* glob pattern or NULL */
	char *role;
	int fullscreen;  /* -1 keep, 0/1 force */
	int monitor;     /* -1 current */
	int tag;
	int width, height; /* 0 = no override */
} CfgRule;

typedef struct {
	char *name;
	double scale;
	char *transform;
	int x, y;        /* -1, -1: automatic */
} CfgMonRule;

typedef struct Config {
	/* Appearance */
	bool sloppyfocus, bypass_surface_visibility;
	float rootcolor[4], fullscreen_bg[4];
	char *rootimage;
	double rootimage_zoom;
	double rootimage_pan;
	bool rootimage_animations;
	bool rootimage_stars_visible;
	float scenefx_opacity_inactive, scenefx_opacity_active;
	bool scenefx_shadow;
	float scenefx_shadow_color[4], scenefx_shadow_color_focus[4];
	int scenefx_shadow_blur_sigma, scenefx_shadow_blur_sigma_focus;
	int scenefx_corner_radius;

	/* Blur */
	bool blur, blur_xray;
	int blur_radius, blur_num_passes;
	float blur_noise, blur_brightness, blur_contrast, blur_saturation;

	/* Border_Details */
	int borderpx, borderspx, borderepx, borderspx_offset, borderepx_negative_offset;
	float urgentcolor[4], bordercolor[4], focuscolor[4];
	float borderscolor[4], borders_focuscolor[4], borders_urgentcolor[4];
	float borderecolor[4], bordere_focuscolor[4], bordere_urgentcolor[4];
	char *border_color_type;

	/* Tags */
	int tags;

	/* Animations */
	char *animation_type_open, *animation_type_close; /* zoom, fade, none */
	char *animation_type_tag;  /* slide, fade, zoom, none */
	int animation_duration_tag;
	Curve animation_curve_tag;
	double tag_slide_distance; /* slide: distance in monitor widths */
	float tag_slide_fadeout;
	bool tag_slide_fullview;
	bool tag_animation_only_open;
	float zoom_initial_ratio, fadein_begin_opacity, fadeout_begin_opacity;
	int animation_duration_open, animation_duration_close, animation_duration_focus;
	int animation_duration_camera, animation_duration_mode, animation_duration_zoom;
	int animation_duration_impact, animation_duration_orbit, animation_duration_fly, animation_duration_color;
	Curve animation_curve_open, animation_curve_close, animation_curve_focus;
	Curve animation_curve_camera, animation_curve_mode, animation_curve_impact;
	Curve animation_curve_opafadein, animation_curve_opafadeout, animation_curve_color;

	/* Input */
	char *modkey, *keyboard_layout, *keyboard_options;
	int repeat_rate, repeat_delay;
	int cursor_size;
	char *cursor_theme;
	bool tap_to_click, tap_and_drag, drag_lock, natural_scrolling;
	bool disable_while_typing, left_handed, middle_button_emulation;
	char *scroll_method, *click_method, *send_events_mode, *accel_profile, *button_map;
	double accel_speed;
	int swipe_min_threshold;

	/* Orbital: layout */
	double orbit_gap, orbit_speed, star_kepler, inclination, orbit_settle_rate;
	int window_width, window_height;
	/* Orbital: rings */
	bool orbit_visible;
	float orbit_color[4];
	double orbit_opacity, orbit_thickness;
	bool orbit_glow;
	double orbit_glow_width, orbit_glow_opacity;
	/* Orbital: physics */
	double mass_scale, collision_scale, drag, stop_speed, restitution, max_speed;
	double collision_min_speed, scatter, scatter_min, fling_gain;
	int fling_sample_ms;
	/* Orbital: effects */
	bool impact_effects;
	float impact_color[4];
	double pulse_strength;
	bool star_glow;
	float star_glow_color[4];
	int star_glow_sigma;
	bool starfield;
	int star_count;
	float star_color[4];
	double star_parallax;
	/* Orbital: camera */
	char *start_mode;        /* "space" (2D) or "orbital" (3D) */
	double zoom_min, zoom_max, zoom_step, camera_distance;
	double orbital_pitch, orbital_yaw;  /* degrees, used when entering 3D mode */
	double fly_step, rotate_step;
	bool follow_new_windows, focus_fit;
	double focus_fit_ratio;
	bool pan_inertia;
	double pan_friction;

	/* Tables */
	CfgKey *keys; size_t nkeys;
	CfgButton *buttons; size_t nbuttons;
	CfgGesture *gestures; size_t ngestures;
	CfgRule *rules; size_t nrules;
	CfgMonRule *monrules; size_t nmonrules;
	char **autostart; size_t nautostart;
} Config;

/* Fills the struct with the built-in defaults */
void config_defaults(Config *c);
void config_free(Config *c);
/* Loads a configuration */
bool config_load(Config *c, const char *default_path, const char *user_path,
		char *err, size_t errlen, void (*warn)(const char *msg));
OrbitParams config_orbit_params(const Config *c);

#endif
