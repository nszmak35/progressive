/* Shared types, enums and macros of the Progressive compositor */
#ifndef PROGRESSIVE_TYPES_H
#define PROGRESSIVE_TYPES_H

#define MAX(A, B)               ((A) > (B) ? (A) : (B))
#define MIN(A, B)               ((A) < (B) ? (A) : (B))
#define CLEANMASK(mask)         (mask & ~WLR_MODIFIER_CAPS)
#define LENGTH(X)               (sizeof X / sizeof X[0])
#define LISTEN(E, L, H)         wl_signal_add((E), ((L)->notify = (H), (L)))
#define LISTEN_STATIC(E, H)     do { struct wl_listener *_l = ecalloc(1, sizeof(*_l)); _l->notify = (H); wl_signal_add((E), _l); } while (0)

#define MIN_WINDOW_WIDTH        160
#define MIN_WINDOW_HEIGHT       100
#define MAX_WINDOW_WIDTH        3840
#define MAX_WINDOW_HEIGHT       2160

enum { BrdOriginal, BrdStart, BrdEnd, BrdStartEnd };
enum { BorderNormal, BorderFocus, BorderUrgent };
enum { CurNormal, CurPressed, CurMove, CurResize, CurPan };
enum { XDGShell, LayerShell, X11 };
enum { LyrBg, LyrSpace, LyrBlur, LyrBottom, LyrWin, LyrFloat, LyrTop, LyrFS, LyrFade, LyrOverlay, LyrBlock, NUM_LAYERS };
enum { ModeSpace = 0, ModeOrbital = 1 };

typedef struct Monitor Monitor;
typedef struct Client Client;

typedef struct {
	Client *client;
	struct wlr_box clip;
	double zoom;
	double scale_x;
	double scale_y;
} PgScaleData;

struct Client {
	unsigned int type;
	int id;
	Monitor *mon;
	struct wlr_scene_tree *scene;
	struct wlr_scene_tree *scene_surface;
	struct wlr_scene_rect *border, *borders, *bordere;
	struct wlr_scene_shadow *shadow;
	struct wlr_scene_blur *blur;
	union {
		struct wlr_xdg_surface *xdg;
		struct wlr_xwayland_surface *xwayland;
	} surface;
	struct wlr_xdg_toplevel_decoration_v1 *decoration;
	struct wl_listener commit, commit_scale, map, maximize, unmap, destroy, set_title, fullscreen;
	struct wl_listener set_decoration_mode, destroy_decoration;
	struct wl_listener activate, associate, dissociate, configure, set_hints, minimize;
	struct wl_listener factivate, fclose, ffullscreen, fdestroy;
	struct wlr_foreign_toplevel_handle_v1 *foreign_toplevel;

	struct wlr_box geom;      /* size including borders; x/y */
	struct wlr_box bounds;
	unsigned int bw;
	uint32_t resize;          /* configure serial of a pending resize */
	int isfullscreen, isurgent, isfloat, mapped_once;
	struct wlr_scene_tree *fs_parent;
	struct wlr_scene_node *fs_above;
	int tag;                  /* tag (0-based) the window lives on */

	struct Body *body;
	char *role_rule;          /* role from a window rule */

	/* visual state */
	double k;                 /* applied surface scale */
	bool k_dirty;
	double born_ms;
	bool born_tag;
	int cut_l, cut_r;
	unsigned long long dsig;
	float decor_dim;
	double pulse_ms;          /* start of the impact pulse (0: none) */
	float pulse_amp;
	float opacity_applied;
	float base_opa;
	float focus_from;
	double focus_t0;          /* start of the focus fade (0: none) */
	int radius_applied;
	int focus_state;
	bool enabled;
	double z_depth;

	struct Client *ref;       /* dialog / X11 popup */
	int xw_x, xw_y;
	double xw_ms;             /* X11: when that position last changed */
	bool xw_pending;

	struct wl_list link;      /* clients */
	struct wl_list flink;     /* focus stack */
	struct wl_list ulink;
};

typedef struct {
	unsigned int type;
	struct wlr_box geom;
	Monitor *mon;
	struct wlr_scene_tree *scene;
	struct wlr_scene_tree *popups;
	struct wlr_scene_layer_surface_v1 *scene_layer;
	struct wl_list link;
	int mapped;
	struct wlr_layer_surface_v1 *layer_surface;
	struct wl_listener destroy, unmap, surface_commit;
} LayerSurface;

typedef struct {
	struct wlr_session_lock_v1 *lock;
	struct wlr_scene_tree *scene;
	struct wl_listener new_surface, unlock, destroy;
} SessionLock;

typedef struct {
	struct wlr_keyboard_group *wlr_group;
	int nsyms;
	const xkb_keysym_t *keysyms;
	uint32_t mods;
	xkb_keysym_t base;
	struct wl_event_source *key_repeat_source;
	struct wl_listener modifiers, key, destroy;
} KeyboardGroup;

/* Orbit ring (one scene object group per drawn orbit) */
typedef struct Ring {
	struct wl_list link;
	int parent_id, child_id;       /* child_id 0: shared ring of a planet */
	bool seen;
	float alpha;                   /* 0..1 fade state */
	struct wlr_scene_rect *line, *glow;   /* GPU path (top-down view) */
	struct wlr_scene_buffer *cpu;         /* CPU path (perspective ellipse) */
	struct wlr_buffer *cpu_pool[2];       /* reused textures (ping-pong) */
	int cpu_cur;                          /* slot currently shown by `cpu` */
	int cpu_serial;
} Ring;

/* Shockwave effect at a collision */
typedef struct Shock {
	struct wl_list link;
	struct wlr_scene_rect *ring;   /* the wavefront */
	struct wlr_scene_rect *echo;   /* a fainter ring following it */
	V3 pos;                        /* where it started, in the world */
	double world_r;                /* reach of the wave in world units */
	double min_px, max_px;         /* limits of the reach on screen */
	double start_ms;
	float strength;
} Shock;

typedef struct { double x, y; float depth; float size; float bright; struct wlr_scene_rect *rect; int ix, iy; } StarDot;

/* What a tag keeps while another tag is shown */
typedef struct TagState {
	Universe *uni;            /* created when the tag is first used */
	Camera cam;
	CamState saved3d, saved2d;
	int mode;
	bool overview;
	Body *focus_body;
	bool seen;                /* the tag has been shown */
} TagState;

struct Monitor {
	struct wl_list link;
	struct wlr_output *wlr_output;
	struct wlr_scene_output *scene_output;
	struct wlr_scene_rect *fullscreen_bg;
	struct wlr_scene_optimized_blur *blur_layer;
	struct wlr_scene_tree *space_tree;      /* orbit rings (above the wallpaper) */
	struct wlr_scene_tree *star_tree;
	struct wlr_ext_workspace_group_handle_v1 *ext_group;   /* ext-workspace group of this monitor */
	bool rings_pending;
	struct wlr_scene_tree *wp_tree;         /* wallpaper */
	struct wlr_scene_buffer *wp_new, *wp_old;
	double wp_key[12];
	uint32_t tag_sig[CFG_MAX_TAGS];         /* last tag state sent to IPC clients */
	struct wl_listener frame, destroy, request_state;
	struct wl_listener destroy_lock_surface;
	struct wlr_session_lock_surface_v1 *lock_surface;
	struct wlr_box m;     /* full area in layout coordinates */
	struct wlr_box w;
	struct wl_list layers[4];
	int asleep, gamma_lut_changed, monrule_auto_position;

	/* orbital universe of the tag shown now */
	Universe *uni;
	Camera cam;
	int mode;
	int mode_dir;           /* last 2D<->3D switch: +1 to orbital, -1 to space */
	double mode_t0, mode_dur; /* its start and length (ms) */
	CamState saved3d, saved2d;
	int tag;                  /* the tag shown (0-based) */
	TagState *tags[CFG_MAX_TAGS];
	bool tag_anim;            /* a tag switch animation is running */
	int tag_prev;             /* the tag that is leaving */
	int tag_dir;
	double tag_t0;
	Camera tag_prev_cam;      /* the view of the leaving tag, frozen */
	double tag_span;
	struct wlr_scene_tree *out_tree;   /* the orbit rings of the leaving tag */
	struct wl_list rings_out;
	bool rings_born_full;
	bool orbits_visible;
	struct wl_list rings;
	float star_shown[4];
	struct wl_list shocks;
	StarDot *stars;
	int nstars;
	double last_ms;
	bool animating;
	Body *focus_body;
	double star_key[5];
	int star_w;
	bool refollow;
	bool overview;
	Body *attach_probe;
	double pan_vx, pan_vz, pan_vyaw, pan_vpitch, pan_last_ms;
	bool pan_coast;
};

/* The universe a client lives in (its own tag's, shown or not) */
static inline Universe *
client_uni(const Client *c)
{
	TagState *t = c->mon ? c->mon->tags[c->tag] : NULL;

	return t && t->uni ? t->uni : (c->mon ? c->mon->uni : NULL);
}

#endif
