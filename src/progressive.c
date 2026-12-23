/*
 * Progressive - a Wayland compositor built on wlroots and SceneFX with one layout:
 * ORBITAL, where windows are planets, stars and satellites.
 *
 * Single translation unit; the headers are included in dependency order.
 *
 * Licensed under the GNU GPL v3, see LICENSE. Copyright and license notices of the
 * code it builds on are in licenses/.
 */
#include <limits.h>
#include <stdarg.h>
#include <getopt.h>
#include <ctype.h>
#include <errno.h>
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <math.h>
#if defined(__has_include)
#if __has_include(<libdrm/drm_fourcc.h>)
#include <libdrm/drm_fourcc.h>
#else
#include <drm_fourcc.h>
#endif
#else
#include <drm_fourcc.h>
#endif
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <time.h>
#include <unistd.h>
#include <scenefx/render/fx_renderer/fx_renderer.h>
#include <scenefx/types/fx/blur_data.h>
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/libinput.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_buffer.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_alpha_modifier_v1.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_cursor_shape_v1.h>
#include <wlr/types/wlr_data_control_v1.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_drm.h>
#include <wlr/types/wlr_export_dmabuf_v1.h>
#include <wlr/types/wlr_ext_data_control_v1.h>
#include <wlr/types/wlr_fractional_scale_v1.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
#include <wlr/types/wlr_gamma_control_v1.h>
#include <wlr/types/wlr_idle_inhibit_v1.h>
#include <wlr/types/wlr_idle_notify_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_linux_dmabuf_v1.h>
#include <wlr/types/wlr_linux_drm_syncobj_v1.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_output_management_v1.h>
#include <wlr/types/wlr_output_power_management_v1.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_pointer_gestures_v1.h>
#include <wlr/types/wlr_pointer_constraints_v1.h>
#include <wlr/types/wlr_presentation_time.h>
#include <wlr/types/wlr_primary_selection.h>
#include <wlr/types/wlr_primary_selection_v1.h>
#include <wlr/types/wlr_relative_pointer_v1.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_session_lock_v1.h>
#include <wlr/types/wlr_single_pixel_buffer_v1.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_tablet_pad.h>
#include <wlr/types/wlr_tablet_tool.h>
#include <wlr/types/wlr_tablet_v2.h>
#include <wlr/types/wlr_viewporter.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_output_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/log.h>
#include "ext_workspace/wlr_ext_workspace_v1.h"
#include <wlr/util/region.h>
#include <xkbcommon/xkbcommon.h>
#ifdef XWAYLAND
#include <X11/Xlib.h>
#include <wlr/xwayland.h>
#include <xcb/xcb.h>
#include <xcb/xcb_icccm.h>
#endif

#include "util.h"

void die(const char *fmt, ...);
void *ecalloc(size_t nmemb, size_t size);
int fd_set_nonblock(int fd);
#include "core/orbit.h"
#include "core/camera.h"
#include "config/config.h"
#include "ipc/ipc.h"
#include "types.h"

/* The modifier values used by the config parser must match wlroots */
_Static_assert(CFG_MOD_SHIFT == WLR_MODIFIER_SHIFT, "modifier mismatch");
_Static_assert(CFG_MOD_CTRL == WLR_MODIFIER_CTRL, "modifier mismatch");
_Static_assert(CFG_MOD_ALT == WLR_MODIFIER_ALT, "modifier mismatch");
_Static_assert(CFG_MOD_LOGO == WLR_MODIFIER_LOGO, "modifier mismatch");

/* ----------------------------------------------------------------- state */

typedef struct {
	struct wl_list link;
	struct wlr_pointer *pointer;
	struct wl_listener destroy;
} PointerDevice;

typedef struct {
	struct wlr_pointer_constraint_v1 *constraint;
	struct wl_listener destroy;
} PointerConstraint;

typedef struct {
	struct wl_list link;
	struct wlr_scene_tree *tree;
	struct wlr_scene_buffer *bufs[64];
	double bx[64], by[64], bw[64], bh[64];
	int nbufs;
	Monitor *mon;
	double start_ms;
	int x, y, w, h, base_x, base_y;
} FadeClient;

static const int layermap[] = { LyrBg, LyrBottom, LyrTop, LyrOverlay };

Config cfg;
int border_type = BrdStartEnd;
static int client_serial;
static char *config_user_path;

static pid_t child_pid = -1;
static int locked;
static void *exclusive_focus;
static struct wl_display *dpy;
static struct wl_event_loop *event_loop;
static struct wlr_backend *backend;
static struct wlr_scene *scene;
static struct wlr_scene_tree *layers[NUM_LAYERS];
static struct wlr_scene_tree *drag_icon;
static struct wlr_session *session;
static struct wlr_renderer *drw;
static struct wlr_allocator *alloc;
static struct wlr_compositor *compositor;
static struct wlr_xdg_shell *xdg_shell;
static struct wlr_xdg_activation_v1 *activation;
static struct wlr_xdg_decoration_manager_v1 *xdg_decoration_mgr;
static struct wlr_layer_shell_v1 *layer_shell;
static struct wlr_output_manager_v1 *output_mgr;
static struct wlr_output_power_manager_v1 *power_mgr;
static struct wlr_foreign_toplevel_manager_v1 *foreign_toplevel_mgr;
static struct wlr_idle_notifier_v1 *idle_notifier;
static struct wlr_idle_inhibit_manager_v1 *idle_inhibit_mgr;
static struct wlr_session_lock_manager_v1 *session_lock_mgr;
static struct wlr_pointer_constraints_v1 *pointer_constraints;
static struct wlr_relative_pointer_manager_v1 *relative_pointer_mgr;
static struct wlr_pointer_gestures_v1 *pointer_gestures;
static struct wlr_cursor_shape_manager_v1 *cursor_shape_mgr;
static struct wlr_virtual_keyboard_manager_v1 *virtual_keyboard_mgr;
static struct wlr_virtual_pointer_manager_v1 *virtual_pointer_mgr;
static struct wlr_output_layout *output_layout;
static struct wlr_seat *seat;
static struct wlr_cursor *cursor;
static struct wlr_xcursor_manager *cursor_mgr;
static struct wlr_scene_rect *root_bg, *locked_bg;
static struct wlr_session_lock_v1 *cur_lock;
static struct wlr_pointer_constraint_v1 *active_constraint;
static KeyboardGroup *kb_group;
static struct xkb_rule_names xkb_rules;
static int cursor_mode;
static Client *grabc;
static Monitor *pan_mon, *selmon;
static Client *pointer_hover_client;
static double pan_last_x, pan_last_y;
static double resize_start_w, resize_start_h, resize_cx, resize_cy;
static uint32_t modkey_mask = WLR_MODIFIER_LOGO;
static xkb_keysym_t *key_syms;
static struct wlr_box sgeom;
static struct wl_list clients, fstack, mons, pointer_devices, fades, unmanaged_list;
static IpcServer ipc;
static struct wl_event_source *ipc_listen_src;
static double gesture_dx, gesture_dy, pinch_scale_cur;
static int gesture_fingers, pinch_fingers;
#ifdef XWAYLAND
static struct wlr_xwayland *xwayland;
#endif

/* ----------------------------------------------------------- prototypes */

static void arrange(Monitor *m);
static void arrangelayers(Monitor *m);
static void closemon(Monitor *m);
static void focusclient(Client *c, int lift);
static bool exclusive_holds_focus(void);
static Client *focustop(Monitor *m);
static void motionnotify(uint32_t time, struct wlr_input_device *device, double dx, double dy,
		double dx_unaccel, double dy_unaccel);
static void setfullscreen(Client *c, int fullscreen);
static void mapnotify(struct wl_listener *listener, void *data);
static void unmapnotify(struct wl_listener *listener, void *data);
static void destroynotify(struct wl_listener *listener, void *data);
static void fullscreennotify(struct wl_listener *listener, void *data);
static void updatetitle(struct wl_listener *listener, void *data);
static void maximizenotify(struct wl_listener *listener, void *data);
static void minimizenotify(struct wl_listener *listener, void *data);
static void sethints(struct wl_listener *listener, void *data);
static void dissociatex11(struct wl_listener *listener, void *data);
static void createnotifyx11(struct wl_listener *listener, void *data);
static void xwaylandready(struct wl_listener *listener, void *data);
static void createforeigntoplevel(Client *c);
static void factivatenotify(struct wl_listener *listener, void *data);
static void fclosenotify(struct wl_listener *listener, void *data);
static void ffullscreennotify(struct wl_listener *listener, void *data);
static void fdestroynotify(struct wl_listener *listener, void *data);
static void createlocksurface(struct wl_listener *listener, void *data);
static void destroylock(SessionLock *lock, int unlock);
static void destroylocksurface(struct wl_listener *listener, void *data);
static void destroysessionlock(struct wl_listener *listener, void *data);
static void locksession(struct wl_listener *listener, void *data);
static void unlocksession(struct wl_listener *listener, void *data);
static void createlayersurface(struct wl_listener *listener, void *data);
static void commitlayersurfacenotify(struct wl_listener *listener, void *data);
static void destroylayersurfacenotify(struct wl_listener *listener, void *data);
static void unmaplayersurfacenotify(struct wl_listener *listener, void *data);
static void updatemons(struct wl_listener *listener, void *data);
static void kblayout_notify(KeyboardGroup *kb);
static int run_action(const char *name, const char *sarg, double darg);
static void reload_config(void);
static void ipc_event_mode(Monitor *m);
static void ipc_event_impact(int a, int b, double speed, int freed);
static void ipc_event_focus(Client *c);
static void ipc_event_window(const char *kind, Client *c);
static void ipc_event_kblayout(const char *name);
static void ipc_event_monitor(Monitor *m);
static void ipc_event_tags(Monitor *m);
static void ext_workspace_update(Monitor *m);
static double mono_ms(void);
static void config_warn(const char *msg);
static void ipc_last_error_set(const char *s);
static void action_detach(Client *c);
static void wake_monitor(Monitor *m);
static void world_fly_to(Monitor *m, Body *b, double now, bool refit);

/* Orbit parameters of every monitor follow the configuration */
static void apply_orbit_params(void);

#include "client.h"
#include "effects/decor.h"
#include "orbital/scale.h"
#include "orbital/world.h"
#include "orbital/tags.h"
#include "ext_workspace/ext_workspace.h"
#include "effects/wallpaper.h"

static double
mono_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1.0e6;
}

static void
apply_orbit_params(void)
{
	OrbitParams p = config_orbit_params(&cfg);
	Monitor *m;

	wl_list_for_each(m, &mons, link) {
		int t;

		for (t = 0; t < CFG_MAX_TAGS; t++)
			if (m->tags[t] && m->tags[t]->uni)
				uni_set_params(m->tags[t]->uni, &p);
	}
}

/* ------------------------------------------------------------- clients */

static Client *
focustop(Monitor *m)
{
	Client *c;

	if (!m)
		return NULL;
	wl_list_for_each(c, &fstack, flink) {
		if (c->mon == m && c->tag == m->tag && client_surface(c) && client_surface(c)->mapped)
			return c;
	}
	return NULL;
}

static void
client_apply_scale(Client *c, double k)
{
	PgScaleData d = { .client = c, .zoom = k, .scale_x = k, .scale_y = k };

	if (!c->scene_surface)
		return;
	client_get_clip(c, &d.clip);
	wlr_scene_node_for_each_buffer(&c->scene_surface->node, pg_canvas_buffer_apply, &d);
	pg_canvas_popups(c, k, k, (int)lround(c->bw * k));
	decor_apply(c, k);
	c->k = k;
	c->k_dirty = false;
}

/* wlroots resets the buffer size of a surface on every client commit */
static void
commit_rescale(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, commit_scale);

	(void)data;
	if (c->scene && c->scene_surface && c->k > 0.0)
		client_rescale_now(c);
	if (c->mon)
		wake_monitor(c->mon);
	else if (client_is_unmanaged(c) && c->ref && c->ref->mon)
		wake_monitor(c->ref->mon);
}

static void
client_set_focus_state(Client *c, int state)
{
	if (!c || !c->scene || c->focus_state == state)
		return;
	if (cfg.animation_duration_focus > 0 && !c->isfloat) {
		c->focus_from = c->base_opa;
		c->focus_t0 = mono_ms();
	}
	c->focus_state = state;
	decor_colors(c);
	c->k_dirty = true;
}

static void
update_foreign_toplevel(Client *c)
{
	if (!c || !c->foreign_toplevel)
		return;
	wlr_foreign_toplevel_handle_v1_set_title(c->foreign_toplevel, client_get_title(c));
	wlr_foreign_toplevel_handle_v1_set_app_id(c->foreign_toplevel, client_get_appid(c));
}

static const CfgRule *
find_rule(Client *c)
{
	size_t i;
	const char *appid = client_get_appid(c), *title = client_get_title(c);

	for (i = 0; i < cfg.nrules; i++) {
		const CfgRule *r = &cfg.rules[i];

		if (r->appid && fnmatch(r->appid, appid, 0))
			continue;
		if (r->title && fnmatch(r->title, title, 0))
			continue;
		if (!r->appid && !r->title)
			continue;
		return r;
	}
	return NULL;
}

/* Centers a floating dialog over its parent (or the monitor) at scale 1 */
static void
place_float(Client *c)
{
	Client *p = client_get_parent(c);
	struct wlr_box area = c->mon->w;
	int x, y;

	if (p && p->mon == c->mon && p->scene && p->scene->node.enabled)
		area = (struct wlr_box){ p->geom.x, p->geom.y,
			(int)lround(p->geom.width * p->k), (int)lround(p->geom.height * p->k) };
	x = area.x + (area.width - c->geom.width) / 2;
	y = area.y + (area.height - c->geom.height) / 2;
	c->geom.x = MAX(c->mon->m.x, x);
	c->geom.y = MAX(c->mon->m.y, y);
	wlr_scene_node_set_position(&c->scene->node, c->geom.x, c->geom.y);
}

static void
commitnotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, commit);
	struct wlr_box g;
	int nw, nh;

	(void)data;
	if (c->surface.xdg->initial_commit) {
		const CfgRule *r = find_rule(c);
		int w = cfg.window_width, h = cfg.window_height;

		wlr_xdg_toplevel_set_wm_capabilities(c->surface.xdg->toplevel,
				WLR_XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN);
		client_set_scale(client_surface(c), c->mon ? c->mon->wlr_output->scale : 1.0f);
		if (r && r->width > 0 && r->height > 0) {
			w = r->width;
			h = r->height;
		}
		if (client_get_parent(c) || client_is_float_type(c) || (r && r->role && !strcmp(r->role, "float")))
			w = h = 0;
		if (c->decoration)
			wlr_xdg_toplevel_decoration_v1_set_mode(c->decoration,
				WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
		if (w > 0 && h > 0)
			wlr_xdg_toplevel_set_size(c->surface.xdg->toplevel,
				MAX(MIN_WINDOW_WIDTH, w - 2 * (int)c->bw), MAX(MIN_WINDOW_HEIGHT, h - 2 * (int)c->bw));
		else
			wlr_xdg_toplevel_set_size(c->surface.xdg->toplevel, 0, 0);
		return;
	}
	if (!c->scene || !c->mon || c->isfullscreen)
		goto done;
	client_get_geometry(c, &g);
	nw = g.width + 2 * (int)c->bw;
	nh = g.height + 2 * (int)c->bw;
	if (g.width > 0 && g.height > 0 && (nw != c->geom.width || nh != c->geom.height)) {
		c->geom.width = nw;
		c->geom.height = nh;
		if (c->body)
			uni_set_size(client_uni(c), c->body, nw, nh);
		c->k_dirty = true;
		if (c->isfloat && c->scene)
			place_float(c);
		wake_monitor(c->mon);
	}
done:
	if (c->resize && c->resize <= c->surface.xdg->current.configure_serial)
		c->resize = 0;
	if (c->mon)
		wake_monitor(c->mon);
}

static void
createnotify(struct wl_listener *listener, void *data)
{
	struct wlr_xdg_toplevel *toplevel = data;
	Client *c;

	(void)listener;
	c = toplevel->base->data = ecalloc(1, sizeof(*c));
	c->surface.xdg = toplevel->base;
	c->bw = cfg.borderpx;
	c->type = XDGShell;
	c->id = ++client_serial;
	c->mon = selmon;

	LISTEN(&toplevel->base->surface->events.commit, &c->commit, commitnotify);
	LISTEN(&toplevel->base->surface->events.map, &c->map, mapnotify);
	LISTEN(&toplevel->base->surface->events.unmap, &c->unmap, unmapnotify);
	LISTEN(&toplevel->events.destroy, &c->destroy, destroynotify);
	LISTEN(&toplevel->events.request_fullscreen, &c->fullscreen, fullscreennotify);
	LISTEN(&toplevel->events.request_maximize, &c->maximize, maximizenotify);
	LISTEN(&toplevel->events.set_title, &c->set_title, updatetitle);
}

static void
maximizenotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, maximize);

	(void)data;
	if (c->surface.xdg->initialized) {
#ifdef XDG_TOPLEVEL_WM_CAPABILITIES_SINCE_VERSION
		if (wl_resource_get_version(c->surface.xdg->toplevel->resource) <
				XDG_TOPLEVEL_WM_CAPABILITIES_SINCE_VERSION)
#endif
			wlr_xdg_surface_schedule_configure(c->surface.xdg);
	}
}

static void
destroynotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, destroy);

	(void)data;
	wl_list_remove(&c->destroy.link);
	wl_list_remove(&c->set_title.link);
	wl_list_remove(&c->fullscreen.link);
#ifdef XWAYLAND
	if (c->type == X11) {
		wl_list_remove(&c->activate.link);
		wl_list_remove(&c->associate.link);
		wl_list_remove(&c->configure.link);
		wl_list_remove(&c->dissociate.link);
		wl_list_remove(&c->set_hints.link);
		wl_list_remove(&c->minimize.link);
	} else
#endif
	{
		wl_list_remove(&c->commit.link);
		wl_list_remove(&c->map.link);
		wl_list_remove(&c->unmap.link);
		wl_list_remove(&c->maximize.link);
	}
	free(c->role_rule);
	free(c);
}

static void
updatetitle(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, set_title);

	(void)data;
	update_foreign_toplevel(c);
}

static void
fullscreennotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, fullscreen);

	(void)data;
	setfullscreen(c, client_wants_fullscreen(c));
}

static void
setfullscreen(Client *c, int fullscreen)
{
	Monitor *m = c->mon;
	struct wlr_scene_tree *dst;

	c->isfullscreen = fullscreen;
	if (!m || !c->scene || !client_surface(c)->mapped)
		return;
	c->bw = fullscreen ? 0 : cfg.borderpx;
	client_set_fullscreen(c, fullscreen);
	dst = layers[fullscreen ? LyrFS : (c->isfloat ? LyrFloat : LyrWin)];
	if (fullscreen && c->scene->node.parent != layers[LyrFS]) {
		struct wlr_scene_tree *src = c->scene->node.parent;
		struct wl_list *next = c->scene->node.link.next;

		c->fs_parent = src;
		c->fs_above = NULL;
		if (next != &src->children) {
			struct wlr_scene_node *above;

			above = wl_container_of(next, above, link);
			c->fs_above = above;
		}
	}
	wlr_scene_node_reparent(&c->scene->node, dst);
	if (!fullscreen) {
		if (c->fs_parent == dst && c->fs_above) {
			struct wlr_scene_node *n;

			wl_list_for_each(n, &dst->children, link) {
				if (n == c->fs_above) {
					wlr_scene_node_place_below(&c->scene->node, n);
					break;
				}
			}
		}
		c->fs_parent = NULL;
		c->fs_above = NULL;
	}
	if (fullscreen) {
		c->geom = m->m;
		wlr_scene_node_set_enabled(&c->scene->node, c->tag == m->tag);
		c->enabled = c->tag == m->tag;
		wlr_scene_node_set_position(&c->scene->node, m->m.x, m->m.y);
		client_set_size(c, m->m.width, m->m.height);
		client_apply_scale(c, 1.0);
		client_set_opacity(c, 1.0f);
	} else {
		if (c->body) {
			c->geom.width = (int)lround(c->body->w);
			c->geom.height = (int)lround(c->body->h);
			client_set_size(c, MAX(1, c->geom.width - 2 * (int)c->bw),
				MAX(1, c->geom.height - 2 * (int)c->bw));
		}
		c->k = 0.0;
		c->k_dirty = true;
		c->opacity_applied = -1.0f;
	}
	wlr_scene_node_set_enabled(&m->fullscreen_bg->node,
		fullscreen && c == focustop(m) ? 1 : 0);
	if (fullscreen) {
		wlr_scene_node_set_position(&m->fullscreen_bg->node, m->m.x, m->m.y);
		wlr_scene_rect_set_size(m->fullscreen_bg, m->m.width, m->m.height);
	}
	if (c->foreign_toplevel)
		wlr_foreign_toplevel_handle_v1_set_fullscreen(c->foreign_toplevel, fullscreen);
	wake_monitor(m);
}

/* ------------------------------------------------------------ fade out */

static void
fades_frame(Monitor *m, double now, bool *more)
{
	FadeClient *f, *tmp;

	wl_list_for_each_safe(f, tmp, &fades, link) {
		double p, e, s;
		int i;

		if (f->mon != m)
			continue;
		p = (now - f->start_ms) / MAX(60, cfg.animation_duration_close);
		if (p >= 1.0) {
			wlr_scene_node_destroy(&f->tree->node);
			wl_list_remove(&f->link);
			free(f);
			continue;
		}
		e = curve_eval(&cfg.animation_curve_close, p < 0 ? 0 : p);
		s = !strcmp(cfg.animation_type_close, "zoom") ? lerpd(1.0, cfg.zoom_initial_ratio, e) : 1.0;
		for (i = 0; i < f->nbufs; i++) {
			struct wlr_scene_buffer *b = f->bufs[i];
			double cw = f->w / 2.0, ch = f->h / 2.0;

			wlr_scene_node_set_position(&b->node,
				(int)lround(cw + (f->bx[i] - cw) * s), (int)lround(ch + (f->by[i] - ch) * s));
			wlr_scene_buffer_set_dest_size(b, MAX(1, (int)lround(f->bw[i] * s)),
				MAX(1, (int)lround(f->bh[i] * s)));
			wlr_scene_buffer_set_opacity(b, (float)lerpd(cfg.fadeout_begin_opacity, 0.0,
				curve_eval(&cfg.animation_curve_opafadeout, p < 0 ? 0 : p)));
		}
		*more = true;
	}
}

static void
fade_collect_cb(struct wlr_scene_buffer *src, int sx, int sy, void *data)
{
	FadeClient *f = data;
	struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(src);
	struct wlr_scene_buffer *dst;
	struct wlr_buffer *buf = NULL;

	if (f->nbufs >= 64 || !src->node.enabled)
		return;
	if (ss && ss->surface->buffer)
		buf = &ss->surface->buffer->base;
	else if (src->buffer)
		buf = src->buffer;
	if (!buf)
		return;
	dst = wlr_scene_buffer_create(f->tree, NULL);
	if (!dst)
		return;
	wlr_scene_buffer_set_dest_size(dst, src->dst_width, src->dst_height);
	wlr_scene_buffer_set_source_box(dst, &src->src_box);
	wlr_scene_buffer_set_transform(dst, src->transform);
	wlr_scene_buffer_set_opacity(dst, src->opacity);
	wlr_scene_buffer_set_corner_radius(dst, cfg.scenefx_corner_radius);
	wlr_scene_buffer_set_buffer(dst, buf);
	f->bufs[f->nbufs] = dst;
	f->bx[f->nbufs] = sx + f->base_x;
	f->by[f->nbufs] = sy + f->base_y;
	f->bw[f->nbufs] = src->dst_width > 0 ? src->dst_width : buf->width;
	f->bh[f->nbufs] = src->dst_height > 0 ? src->dst_height : buf->height;
	wlr_scene_node_set_position(&dst->node, (int)f->bx[f->nbufs], (int)f->by[f->nbufs]);
	f->nbufs++;
}

static void
fade_start(Client *c)
{
	FadeClient *f;
	Monitor *m = c->mon;

	if (!m || !c->scene || !c->scene->node.enabled || !c->scene_surface ||
			!strcmp(cfg.animation_type_close, "none") || c->isfullscreen)
		return;
	f = ecalloc(1, sizeof(*f));
	f->mon = m;
	f->start_ms = mono_ms();
	f->x = c->geom.x;
	f->y = c->geom.y;
	f->w = MAX(1, (int)lround(c->geom.width * c->k));
	f->h = MAX(1, (int)lround(c->geom.height * c->k));
	f->base_x = c->scene_surface->node.x;
	f->base_y = c->scene_surface->node.y;
	f->tree = wlr_scene_tree_create(layers[LyrFade]);
	wlr_scene_node_set_position(&f->tree->node, f->x, f->y);
	wlr_scene_node_for_each_buffer(&c->scene_surface->node, fade_collect_cb, f);
	if (!f->nbufs) {
		wlr_scene_node_destroy(&f->tree->node);
		free(f);
		return;
	}
	wl_list_insert(&fades, &f->link);
	wake_monitor(m);
}

/* --------------------------------------------------------- map / unmap */

static void
applyrules(Client *c)
{
	const CfgRule *r = find_rule(c);
	Monitor *m = selmon;

	if (r) {
		free(c->role_rule);
		c->role_rule = r->role ? strdup(r->role) : NULL;
		if (r->monitor >= 0) {
			Monitor *it;
			int i = 0;
			wl_list_for_each(it, &mons, link)
				if (i++ == r->monitor && it->wlr_output->enabled)
					m = it;
		}
	}
	c->mon = m && m->wlr_output->enabled ? m : selmon;
	if (r && r->role && !strcmp(r->role, "float"))
		c->isfloat = 1;
	if (client_get_parent(c) || client_is_float_type(c))
		c->isfloat = 1;
	/* the tag: from the rule, else the one shown */
	c->tag = c->mon ? c->mon->tag : 0;
	if (r && r->tag > 0 && r->tag <= cfg.tags)
		c->tag = r->tag - 1;
	{
		Client *parent = client_get_parent(c);

		if (parent && !client_is_unmanaged(parent) && parent->mon == c->mon)
			c->tag = parent->tag;
	}
}

static void
mapnotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, map);
	const CfgRule *rule;
	Monitor *m;
	Client *o;

	(void)data;
	c->scene = client_surface(c)->data = wlr_scene_tree_create(layers[LyrWin]);
	wlr_scene_node_set_enabled(&c->scene->node, client_is_unmanaged(c));
	if (c->type == XDGShell)
		c->scene_surface = wlr_scene_xdg_surface_create(c->scene, c->surface.xdg);
#ifdef XWAYLAND
	else
		c->scene_surface = wlr_scene_subsurface_tree_create(c->scene, c->surface.xwayland->surface);
#endif
	c->scene->node.data = c->scene_surface->node.data = c;
	LISTEN(&client_surface(c)->events.commit, &c->commit_scale, commit_rescale);
	client_get_geometry(c, &c->geom);

	if (client_is_unmanaged(c)) {
		Client *owner = focustop(selmon);

		c->bw = 0;      /* menus and tooltips have no border */
		wlr_scene_node_reparent(&c->scene->node, layers[LyrFloat]);
		wlr_scene_node_set_position(&c->scene->node, c->geom.x, c->geom.y);
		client_set_size(c, c->geom.width, c->geom.height);
		/* it follows (position and zoom) the X11 window it belongs to */
		c->ref = NULL;
#ifdef XWAYLAND
		if (client_is_x11(c) && c->surface.xwayland->parent &&
				c->surface.xwayland->parent->surface) {
			Client *po = NULL;

			toplevel_from_wlr_surface(c->surface.xwayland->parent->surface, &po, NULL);
			if (po)
				owner = po;
		}
#endif
		if (owner && client_is_x11(owner) && !client_is_unmanaged(owner))
			c->ref = owner;
		wl_list_insert(&unmanaged_list, &c->ulink);
		if (client_wants_focus(c) && !exclusive_holds_focus()) {
			focusclient(c, 1);
			exclusive_focus = c;
		}
		if (c->ref && c->ref->mon)
			wake_monitor(c->ref->mon);
		return;
	}

	applyrules(c);
	m = c->mon ? c->mon : selmon;
	if (!m) {
		client_send_close(c);
		return;
	}
	c->mon = m;
	wl_list_for_each(o, &clients, link)
		if (o != c && o->mon == m && o->tag == c->tag && o->isfullscreen)
			setfullscreen(o, 0);
	c->opacity_applied = -1.0f;
	c->base_opa = cfg.scenefx_opacity_active;
	c->enabled = false;
	c->k = 0.0;
	c->k_dirty = true;
	decor_init(c);
	createforeigntoplevel(c);
	client_set_tiled(c, WLR_EDGE_TOP | WLR_EDGE_BOTTOM | WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
	c->geom.width = MAX(MIN_WINDOW_WIDTH, c->geom.width) + 2 * (int)c->bw;
	c->geom.height = MAX(MIN_WINDOW_HEIGHT, c->geom.height) + 2 * (int)c->bw;

	wl_list_insert(clients.prev, &c->link);
	wl_list_insert(&fstack, &c->flink);
	update_foreign_toplevel(c);
	wlr_foreign_toplevel_handle_v1_output_enter(c->foreign_toplevel, m->wlr_output);

	rule = find_rule(c);
	if (c->isfloat) {
		wlr_scene_node_reparent(&c->scene->node, layers[LyrFloat]);
		wlr_scene_node_set_enabled(&c->scene->node, 1);
		c->enabled = true;
		place_float(c);
		client_apply_scale(c, 1.0);
		client_set_opacity(c, cfg.scenefx_opacity_active);
	} else {
		world_attach_client(c, mono_ms());
	}
	if (rule && rule->fullscreen > 0)
		setfullscreen(c, 1);
	else if (client_wants_fullscreen(c))
		setfullscreen(c, 1);
	if (c->tag == m->tag)
		focusclient(c, 1);
	else
		client_hide_node(c);        /* opened on another tag (window rule) */
	tags_visibility(m);
	ipc_event_window("open", c);
	ipc_event_tags(m);
	ext_workspace_update(m);
	wake_monitor(m);
}

static void
unmapnotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, unmap);
	Monitor *m = c->mon;
	bool was_follow = false;

	(void)data;
	if (c == grabc) {
		if (cursor_mode == CurMove)
			world_drag_end(c, mono_ms());
		cursor_mode = CurNormal;
		grabc = NULL;
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
	}
	if (c == pointer_hover_client)
		pointer_hover_client = NULL;
	wl_list_remove(&c->commit_scale.link);

	{
		Client *it;

		wl_list_for_each(it, &clients, link)
			if (it->ref == c)
				it->ref = NULL;
		wl_list_for_each(it, &unmanaged_list, ulink)
			if (it->ref == c)
				it->ref = NULL;
	}
	if (client_is_unmanaged(c)) {
		wl_list_remove(&c->ulink);
		if (c == exclusive_focus) {
			exclusive_focus = NULL;
			focusclient(focustop(selmon), 1);
		}
	} else {
		fade_start(c);
		if (m && c->body)
			was_follow = m->cam.follow == c->body;
		world_detach_client(c);
		wl_list_remove(&c->link);
		wl_list_remove(&c->flink);
		if (c->foreign_toplevel)
			wlr_foreign_toplevel_handle_v1_destroy(c->foreign_toplevel);
		ipc_event_window("close", c);
	}
	if (c->scene) {
		wlr_scene_node_destroy(&c->scene->node);
		c->scene = NULL;
		c->scene_surface = NULL;
	}
	if (m && !client_is_unmanaged(c)) {
		Client *f = focustop(m);

		c->mon = NULL;
		if (m->wlr_output->enabled && m == selmon && c->tag == m->tag) {
			focusclient(f, 1);
			if (f && f->body && (was_follow || !m->cam.follow))
				world_fly_to(m, f->body, mono_ms(), true);
		}
		tags_visibility(m);
		ipc_event_tags(m);
		ext_workspace_update(m);
		wake_monitor(m);
	}
	motionnotify(0, NULL, 0, 0, 0, 0);
}

typedef struct {
	struct wl_listener commit, destroy;
} PopupHook;

static void
popup_hook_commit(struct wl_listener *listener, void *data)
{
	struct wlr_surface *surface = data;
	Client *c = NULL;
	LayerSurface *l = NULL;

	(void)listener;
	if (toplevel_from_wlr_surface(surface, &c, &l) == XDGShell && c && c->scene && c->k > 0.0)
		pg_canvas_popups(c, c->k, c->k, (int)lround(c->bw * c->k));
}

static void
popup_hook_destroy(struct wl_listener *listener, void *data)
{
	PopupHook *h = wl_container_of(listener, h, destroy);

	(void)data;
	wl_list_remove(&h->commit.link);
	wl_list_remove(&h->destroy.link);
	free(h);
}

static void
commitpopup(struct wl_listener *listener, void *data)
{
	struct wlr_surface *surface = data;
	struct wlr_xdg_popup *popup = wlr_xdg_popup_try_from_wlr_surface(surface);
	LayerSurface *l = NULL;
	Client *c = NULL;
	struct wlr_box box;
	int type;

	if (!popup || !popup->base->initial_commit)
		return;
	type = toplevel_from_wlr_surface(popup->base->surface, &c, &l);
	if (!popup->parent || type < 0)
		return;
	popup->base->surface->data = wlr_scene_xdg_surface_create(popup->parent->data, popup->base);
	if ((l && !l->mon) || (c && !c->mon)) {
		wlr_xdg_popup_destroy(popup);
		return;
	}
	{
		PopupHook *h = ecalloc(1, sizeof(*h));

		LISTEN(&popup->base->surface->events.commit, &h->commit, popup_hook_commit);
		LISTEN(&popup->base->surface->events.destroy, &h->destroy, popup_hook_destroy);
	}
	box = type == LayerShell ? l->mon->m : c->mon->w;
	box.x -= (type == LayerShell ? l->scene->node.x : c->geom.x);
	box.y -= (type == LayerShell ? l->scene->node.y : c->geom.y);
	if (type != LayerShell && c->k > 0.0 && fabs(c->k - 1.0) > 1e-6) {
		/* the popup is placed in unscaled window coordinates but shown scaled */
		double k = c->k, bw = c->bw;

		box.x = (int)lround((box.x + bw - bw * k) / k);
		box.y = (int)lround((box.y + bw - bw * k) / k);
		box.width = MAX(1, (int)lround(box.width / k));
		box.height = MAX(1, (int)lround(box.height / k));
	}
	wlr_xdg_popup_unconstrain_from_box(popup, &box);
	wl_list_remove(&listener->link);
	free(listener);
}

static void
createpopup(struct wl_listener *listener, void *data)
{
	struct wlr_xdg_popup *popup = data;

	(void)listener;
	LISTEN_STATIC(&popup->base->surface->events.commit, commitpopup);
}

static void
destroydecoration(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, destroy_decoration);

	(void)data;
	c->decoration = NULL;
	wl_list_remove(&c->destroy_decoration.link);
	wl_list_remove(&c->set_decoration_mode.link);
}

static void
requestdecorationmode(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, set_decoration_mode);

	(void)data;
	if (c->surface.xdg->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(c->decoration,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

static void
createdecoration(struct wl_listener *listener, void *data)
{
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	Client *c = deco->toplevel->base->data;

	(void)listener;
	c->decoration = deco;
	LISTEN(&deco->events.request_mode, &c->set_decoration_mode, requestdecorationmode);
	LISTEN(&deco->events.destroy, &c->destroy_decoration, destroydecoration);
	requestdecorationmode(&c->set_decoration_mode, deco);
}

static void
urgent(struct wl_listener *listener, void *data)
{
	struct wlr_xdg_activation_v1_request_activate_event *event = data;
	Client *c = NULL;

	(void)listener;
	toplevel_from_wlr_surface(event->surface, &c, NULL);
	if (!c || c->isfullscreen || c == focustop(selmon))
		return;
	c->isurgent = 1;
	client_set_focus_state(c, BorderUrgent);
	if (c->mon) {
		ipc_event_tags(c->mon);
		ext_workspace_update(c->mon);
	}
	wake_monitor(c->mon);
}

static void
checkidleinhibitor(struct wlr_surface *exclude)
{
	int inhibited = 0, lx, ly;
	struct wlr_idle_inhibitor_v1 *inhibitor;

	wl_list_for_each(inhibitor, &idle_inhibit_mgr->inhibitors, link) {
		struct wlr_surface *surface = wlr_surface_get_root_surface(inhibitor->surface);
		struct wlr_scene_tree *tree = surface->data;

		if (exclude != surface && (cfg.bypass_surface_visibility || (!tree ||
				wlr_scene_node_coords(&tree->node, &lx, &ly)))) {
			inhibited = 1;
			break;
		}
	}
	wlr_idle_notifier_v1_set_inhibited(idle_notifier, inhibited);
}

static void
destroyidleinhibitor(struct wl_listener *listener, void *data)
{
	checkidleinhibitor(wlr_surface_get_root_surface(data));
	wl_list_remove(&listener->link);
	free(listener);
}

static void
createidleinhibitor(struct wl_listener *listener, void *data)
{
	struct wlr_idle_inhibitor_v1 *idle_inhibitor = data;

	(void)listener;
	LISTEN_STATIC(&idle_inhibitor->events.destroy, destroyidleinhibitor);
	checkidleinhibitor(NULL);
}

/* --------------------------------------------------------------- focus */

static bool
exclusive_holds_focus(void)
{
	struct wlr_surface *f = seat->keyboard_state.focused_surface;
	Client *fc = NULL;
	LayerSurface *fl = NULL;

	if (locked || !exclusive_focus || !f)
		return false;
	toplevel_from_wlr_surface(f, &fc, &fl);
	if (fl && fl == exclusive_focus && fl->mapped &&
			fl->layer_surface->current.keyboard_interactive ==
			ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE)
		return true;
	if (fc && fc == exclusive_focus && client_is_unmanaged(fc) &&
			client_surface(fc) && client_surface(fc)->mapped)
		return true;
	return false;
}

static void
focusclient(Client *c, int lift)
{
	struct wlr_surface *old = seat->keyboard_state.focused_surface;
	Client *old_c = NULL;
	LayerSurface *old_l = NULL;
	int old_type;

	if (locked)
		return;
	if ((!c || client_surface(c) != old) && exclusive_holds_focus())
		return;
	/* a window of a tag that is not shown never takes the focus */
	if (c && c->mon && !client_is_unmanaged(c) && c->tag != c->mon->tag)
		return;
	if (c && lift && c->scene && !(c->mon && c->mon->mode == ModeOrbital && c->body))
		wlr_scene_node_raise_to_top(&c->scene->node);
	if (c && client_surface(c) == old)
		return;

	old_type = toplevel_from_wlr_surface(old, &old_c, &old_l);
	if (old_type == XDGShell && old_c) {
		struct wlr_xdg_popup *popup, *tmp;

		wl_list_for_each_safe(popup, tmp, &old_c->surface.xdg->popups, link)
			wlr_xdg_popup_destroy(popup);
	}
	if (c && !client_is_unmanaged(c)) {
		wl_list_remove(&c->flink);
		wl_list_insert(&fstack, &c->flink);
		selmon = c->mon;
		c->isurgent = 0;
		if (c->mon)
			c->mon->focus_body = c->body;
	}
	if (old_c && old_c != c && !client_is_unmanaged(old_c)) {
		client_set_focus_state(old_c, old_c->isurgent ? BorderUrgent : BorderNormal);
		wake_monitor(old_c->mon);
	}
	if (c && !client_is_unmanaged(c)) {
		client_set_focus_state(c, BorderFocus);
		wake_monitor(c->mon);
	}
	if (old_c && (!c || client_surface(c) != client_surface(old_c))) {
		client_activate_surface(old, 0);
		if (old_c->foreign_toplevel)
			wlr_foreign_toplevel_handle_v1_set_activated(old_c->foreign_toplevel, 0);
	} else if (old_l && old_l == exclusive_focus && old_l->layer_surface->current.keyboard_interactive
			!= ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE) {
		/* keep the layer surface's exclusive focus */
	}
	if (!c) {
		wlr_seat_keyboard_notify_clear_focus(seat);
		/* no window is focused any more (e.g. the focused one was closed) */
		ipc_event_focus(NULL);
		if (selmon)
			ipc_event_tags(selmon);
		return;
	}
	motionnotify(0, NULL, 0, 0, 0, 0);
	client_notify_enter(client_surface(c), wlr_seat_get_keyboard(seat));
	client_activate_surface(client_surface(c), 1);
	if (c->foreign_toplevel)
		wlr_foreign_toplevel_handle_v1_set_activated(c->foreign_toplevel, 1);
	if (!client_is_unmanaged(c)) {
		ipc_event_focus(c);
		if (c->mon) {
			ipc_event_tags(c->mon);
			ext_workspace_update(c->mon);
		}
	}
}

static void
arrange(Monitor *m)
{
	wake_monitor(m);
}

/* Moves keyboard focus through the windows of the current monitor */
static Client *
next_client(Client *from, int dir)
{
	Client *c = from;
	int guard = 0;

	if (wl_list_empty(&clients))
		return NULL;
	do {
		struct wl_list *n = dir > 0 ? c ? c->link.next : clients.next
			: c ? c->link.prev : clients.prev;

		if (n == &clients)
			n = dir > 0 ? clients.next : clients.prev;
		c = wl_container_of(n, c, link);
		if (c->mon == selmon && selmon && c->tag == selmon->tag && client_surface(c) &&
				client_surface(c)->mapped && !client_is_unmanaged(c))
			return c;
	} while (++guard <= 4096 && c != from);
	return NULL;
}

static void
focus_and_fly(Client *c)
{
	if (!c)
		return;
	selmon = c->mon;
	if (c->mon && c->tag != c->mon->tag)
		tag_view(c->mon, c->tag, mono_ms());
	focusclient(c, 1);
	if (c->body)
		world_fly_to(c->mon, c->body, mono_ms(), true);
}

#include "shell/foreign_toplevel.h"
#include "shell/layer_shell.h"
#include "shell/session_lock.h"
#include "xwayland.h"
#include "input/keyboard.h"
#include "input/pointer.h"
#include "output/monitor.h"
#include "config/config_watch.h"

/* -------------------------------------------------------------- actions */

static void
spawn_cmd(const char *cmd)
{
	if (!cmd || !*cmd)
		return;
	if (fork() == 0) {
		setsid();
		signal(SIGPIPE, SIG_DFL);
		signal(SIGCHLD, SIG_DFL);
		execl("/bin/sh", "/bin/sh", "-c", cmd, (char *)NULL);
		_exit(127);
	}
}

static Client *
client_by_id(int id)
{
	Client *c;

	wl_list_for_each(c, &clients, link)
		if (c->id == id && client_surface(c) && client_surface(c)->mapped)
			return c;
	return NULL;
}

/* The client an action works on: explicit id (IPC) or the focused window */
static Client *
target_client(int id)
{
	return id > 0 ? client_by_id(id) : focustop(selmon);
}

static void
action_detach(Client *c)
{
	if (!c || !c->body || !c->mon)
		return;
	if (c->body->parent) {
		/* satellite -> independent planet */
		uni_detach(client_uni(c), c->body);
		world_burst(c->mon, c->body, mono_ms(), c->body->r * 0.55 + 60.0, 0.3f);
	} else if (!world_disband(c->mon, c->body, mono_ms())) {
		return;                           /* planet or star without satellites */
	}
	wake_monitor(c->mon);
}

static void
action_togglestar(Client *c)
{
	if (!c || !c->body || !c->mon)
		return;
	uni_set_kind(client_uni(c), c->body, c->body->kind == BODY_STAR ? BODY_PLANET : BODY_STAR);
	c->k_dirty = true;
	decor_colors(c);
	if (uni_child_count(client_uni(c), c->body) > 0)
		world_fly_to(c->mon, c->body, mono_ms(), true);
	wake_monitor(c->mon);
}

/* Swaps `target` (a satellite) with its centre */
static bool
planetary_apply(Monitor *m, Body *target)
{
	Body *old_centre;
	Client *a, *b;

	if (!target || !target->parent)
		return false;
	old_centre = target->parent;
	if (!uni_swap_with_parent(m->uni, target))
		return false;
	if (m->cam.follow == old_centre || m->cam.follow == target)
		world_fly_to(m, target, mono_ms(), false);
	if ((a = body_client(target))) {
		a->k_dirty = true;
		decor_colors(a);
	}
	if ((b = body_client(old_centre))) {
		b->k_dirty = true;
		decor_colors(b);
	}
	wake_monitor(m);
	return true;
}

/* SUPER+SHIFT+P: a satellite takes the place of its centre */
static void
action_toggleplanetary(Client *c)
{
	if (!c || !c->body || !c->mon)
		return;
	planetary_apply(c->mon, uni_planetary_target(client_uni(c), c->body));
}

/* SUPER+SHIFT+J / K */
static void
action_planetstack(Client *c, int dir)
{
	Body *target;
	Client *nc;

	if (!c || !c->body || !c->mon)
		return;
	target = uni_stack_target(client_uni(c), c->body, dir);
	if (!planetary_apply(c->mon, target))
		return;
	if ((nc = body_client(target)))
		focusclient(nc, 1);
}

static void
action_sendmon(Client *c, int dir)
{
	Monitor *to;

	if (!c || !c->mon || client_is_unmanaged(c))
		return;
	to = dirtomon(dir > 0 ? WLR_DIRECTION_RIGHT : WLR_DIRECTION_LEFT);
	if (!to || to == c->mon || !to->wlr_output->enabled)
		return;
	if (c->foreign_toplevel) {
		wlr_foreign_toplevel_handle_v1_output_leave(c->foreign_toplevel, c->mon->wlr_output);
		wlr_foreign_toplevel_handle_v1_output_enter(c->foreign_toplevel, to->wlr_output);
	}
	{
		Monitor *from = c->mon;

		world_detach_client(c);
		c->mon = to;
		c->tag = to->tag;
		if (!c->isfloat)
			world_attach_client(c, mono_ms());
		focusclient(focustop(from), 1);
		selmon = to;
		focusclient(c, 1);
		wake_monitor(from);
		wake_monitor(to);
	}
}

/* Runs a named action */
static int
run_action(const char *name_in, const char *sarg_in, double darg)
{
	char name[64], arg[512];
	Monitor *m = selmon;
	Client *sel = focustop(selmon);
	double now = mono_ms();

	snprintf(name, sizeof(name), "%s", name_in ? name_in : "");
	snprintf(arg, sizeof(arg), "%s", sarg_in ? sarg_in : "");

	if (!strcmp(name, "spawn")) { spawn_cmd(arg); return 1; }
	if (!strcmp(name, "quit")) { wl_display_terminate(dpy); return 1; }
	if (!strcmp(name, "killclient")) { if (sel) client_send_close(sel); return 1; }
	if (!strcmp(name, "chvt")) {
		if (session && darg >= 1)
			wlr_session_change_vt(session, (unsigned int)darg);
		return 1;
	}
	if (!strcmp(name, "kblayout")) { kblayout_next(); return 1; }
	if (!m)
		return 1;

	if (!strcmp(name, "view") || !strcmp(name, "tag") || !strcmp(name, "cycletag")) {
		int n = arg[0] ? atoi(arg) : (int)darg;

		if (name[0] == 'c')
			tag_view(m, (m->tag + (n < 0 ? -1 : 1) + cfg.tags) % cfg.tags, now);
		else if (n < 1 || n > cfg.tags)
			fprintf(stderr, "progressive: %s: tag %d does not exist (1..%d)\n", name, n, cfg.tags);
		else if (name[0] == 'v')
			tag_view(m, n - 1, now);
		else if (sel)
			tag_send(sel, n - 1, now);
	} else if (!strcmp(name, "togglemode")) {
		world_set_mode(m, m->mode == ModeSpace ? ModeOrbital : ModeSpace, now);
	} else if (!strcmp(name, "mode")) {
		if (!strcmp(arg, "space") || !strcmp(arg, "2d"))
			world_set_mode(m, ModeSpace, now);
		else if (!strcmp(arg, "orbital") || !strcmp(arg, "3d"))
			world_set_mode(m, ModeOrbital, now);
		else
			world_set_mode(m, m->mode == ModeSpace ? ModeOrbital : ModeSpace, now);
	} else if (!strcmp(name, "detach")) {
		action_detach(sel);
	} else if (!strcmp(name, "togglestar")) {
		action_togglestar(sel);
	} else if (!strcmp(name, "toggleplanetary")) {
		action_toggleplanetary(sel);
	} else if (!strcmp(name, "planetstack")) {
		action_planetstack(sel, darg < 0 ? -1 : 1);
	} else if (!strcmp(name, "focusnext") || !strcmp(name, "focusprev")) {
		focus_and_fly(next_client(sel, name[5] == 'n' ? 1 : -1));
	} else if (!strcmp(name, "focusparent")) {
		if (sel && sel->body && sel->body->parent && body_client(sel->body->parent))
			focus_and_fly(body_client(sel->body->parent));
	} else if (!strcmp(name, "focuschild")) {
		Body *kids[256];

		if (sel && sel->body && uni_children(m->uni, sel->body, kids, 256) > 0 && body_client(kids[0]))
			focus_and_fly(body_client(kids[0]));
	} else if (!strcmp(name, "cameracenter")) {
		if (sel && sel->body)
			world_fly_to(sel->mon, sel->body, now, true);
	} else if (!strcmp(name, "camerareset")) {
		CamState to = cam_goal(m);

		to.zoom = 1.0;
		to.dist = cfg.camera_distance;
		if (m->mode == ModeSpace) {
			to.pitch = M_PI / 2.0;
			to.yaw = 0.0;
		} else {
			to.pitch = DEG2RAD(cfg.orbital_pitch);
			to.yaw = DEG2RAD(cfg.orbital_yaw);
		}
		if (sel && sel->body) {
			world_fly_to(m, sel->body, now, false);
			to = cam_goal(m);
			to.zoom = 1.0;
		}
		world_cam_nudge(m, to, now, cfg.animation_duration_camera);
	} else if (!strcmp(name, "cameraoverview")) {
		if (m->overview) {
			if (sel && sel->body)
				world_fly_to(m, sel->body, now, true);
			else
				m->overview = false;
		} else {
			world_overview(m, now);
		}
	} else if (!strcmp(name, "zoomin")) {
		world_zoom(m, cfg.zoom_step, now);
	} else if (!strcmp(name, "zoomout")) {
		world_zoom(m, 1.0 / cfg.zoom_step, now);
	} else if (!strcmp(name, "flyforward")) {
		world_fly(m, 1, 0, 0, now);
	} else if (!strcmp(name, "flyback")) {
		world_fly(m, -1, 0, 0, now);
	} else if (!strcmp(name, "flyleft")) {
		world_fly(m, 0, -1, 0, now);
	} else if (!strcmp(name, "flyright")) {
		world_fly(m, 0, 1, 0, now);
	} else if (!strcmp(name, "flyup")) {
		world_fly(m, 0, 0, 1, now);
	} else if (!strcmp(name, "flydown")) {
		world_fly(m, 0, 0, -1, now);
	} else if (!strcmp(name, "rotateleft")) {
		world_rotate(m, -1, 0, now);
	} else if (!strcmp(name, "rotateright")) {
		world_rotate(m, 1, 0, now);
	} else if (!strcmp(name, "rotateup")) {
		world_rotate(m, 0, 1, now);
	} else if (!strcmp(name, "rotatedown")) {
		world_rotate(m, 0, -1, now);
	} else if (!strcmp(name, "toggleorbits")) {
		m->orbits_visible = !m->orbits_visible;
		wake_monitor(m);
	} else if (!strcmp(name, "orbits")) {
		m->orbits_visible = !strcmp(arg, "toggle") ? !m->orbits_visible : strcmp(arg, "hide") != 0;
		wake_monitor(m);
	} else if (!strcmp(name, "orbitspeed")) {
		cfg.orbit_speed += darg;
		apply_orbit_params();
		wake_all();
	} else if (!strcmp(name, "setorbitspeed")) {
		cfg.orbit_speed = darg;
		apply_orbit_params();
		wake_all();
	} else if (!strcmp(name, "togglefullscreen")) {
		if (sel)
			setfullscreen(sel, !sel->isfullscreen);
	} else if (!strcmp(name, "focusmon")) {
		Monitor *to = dirtomon(darg > 0 ? WLR_DIRECTION_RIGHT : WLR_DIRECTION_LEFT);

		if (to && to != selmon) {
			selmon = to;
			focusclient(focustop(selmon), 1);
			wlr_cursor_warp(cursor, NULL, to->m.x + to->m.width / 2.0, to->m.y + to->m.height / 2.0);
			motionnotify(0, NULL, 0, 0, 0, 0);
		}
	} else if (!strcmp(name, "sendmon")) {
		action_sendmon(sel, darg > 0 ? 1 : -1);
	} else {
		fprintf(stderr, "progressive: unknown action '%s'\n", name);
		return 0;
	}
	return 1;
}

static bool
cursor_apply_config(void)
{
	static int applied;
	static char applied_theme[256];
	const char *theme = cfg.cursor_theme ? cfg.cursor_theme : "";
	char size[16];

	if (cursor_mgr && applied == cfg.cursor_size &&
			!strncmp(applied_theme, theme, sizeof(applied_theme) - 1))
		return false;
	if (cursor_mgr) {
		wlr_cursor_unset_image(cursor);
		wlr_xcursor_manager_destroy(cursor_mgr);
	}
	applied = cfg.cursor_size;
	if (!*theme && *applied_theme)
		unsetenv("XCURSOR_THEME");
	snprintf(applied_theme, sizeof(applied_theme), "%s", theme);
	if (!(cursor_mgr = wlr_xcursor_manager_create(*theme ? applied_theme : NULL, applied)))
		die("progressive: couldn't create the cursor manager");
	snprintf(size, sizeof(size), "%d", applied);
	setenv("XCURSOR_SIZE", size, 1);
	if (*theme)
		setenv("XCURSOR_THEME", applied_theme, 1);
	return true;
}

static void
cursor_reload(void)
{
	if (!cursor_apply_config())
		return;
#ifdef XWAYLAND
	if (xwayland && xwayland->display_name)
		xwayland_set_cursor();
#endif
	if (cursor_mode == CurMove)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "all-scroll");
	else if (cursor_mode == CurResize)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "se-resize");
	else if (cursor_mode == CurPan)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "grabbing");
	else if (cursor_mode == CurPressed)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
	else
		cursor_after_grab();
}

static void
reload_config(void)
{
	char err[512];
	Monitor *m;
	Client *c;

	if (!config_load(&cfg, DEFAULT_CONFIG_PATH, config_user_path, err, sizeof(err), config_warn)) {
		fprintf(stderr, "progressive: config not reloaded: %s\n", err);
		ipc_last_error_set(err);
		return;
	}
	ipc_last_error_set("");
	border_type = !strcmp(cfg.border_color_type, "BrdOriginal") ? BrdOriginal :
		!strcmp(cfg.border_color_type, "BrdStart") ? BrdStart :
		!strcmp(cfg.border_color_type, "BrdEnd") ? BrdEnd : BrdStartEnd;
	keyboard_apply_config();
	keyboard_resolve_keys();
	keyboard_reload_keymap();
	cursor_reload();
	reapply_pointer_config();
	color_fade_to(&root_fade, cfg.rootcolor, mono_ms());    /* both colours move smoothly */
	color_fade_to(&stars_fade, stars_goal(), mono_ms());
	wlr_scene_set_blur_data(scene, cfg.blur_num_passes, cfg.blur_radius, cfg.blur_noise,
		cfg.blur_brightness, cfg.blur_contrast, cfg.blur_saturation);
	apply_orbit_params();
	reapply_monrules();
	wallpaper_apply_config(mono_ms());
	tags_apply_config();
	wl_list_for_each(m, &mons, link) {
		world_clamp_zoom(m, mono_ms());
		wlr_scene_rect_set_color(m->fullscreen_bg, cfg.fullscreen_bg);
		if (cfg.blur && !m->blur_layer) {
			m->blur_layer = wlr_scene_optimized_blur_create(&scene->tree, 0, 0);
			wlr_scene_node_reparent(&m->blur_layer->node, layers[LyrBlur]);
		}
		if (m->blur_layer) {
			wlr_scene_node_set_enabled(&m->blur_layer->node, cfg.blur);
			wlr_scene_node_set_position(&m->blur_layer->node, m->m.x, m->m.y);
			wlr_scene_optimized_blur_set_size(m->blur_layer, m->m.width, m->m.height);
			wlr_scene_optimized_blur_mark_dirty(m->blur_layer);
		}
		if (stars_wanted() != m->nstars)
			stars_rebuild(m);
		m->star_key[0] = 1e30;
		wallpaper_apply_layers(m);
	}
	wl_list_for_each(c, &clients, link) {
		if (!c->scene || !c->scene_surface || client_is_unmanaged(c))
			continue;
		if (!c->isfullscreen)
			c->bw = cfg.borderpx;
		decor_destroy(c);
		decor_init(c);
		decor_colors(c);
		c->opacity_applied = -1.0f;
		c->focus_t0 = 0.0;
		c->k_dirty = true;
	}
	wake_all();
}

/* ------------------------------------------------------------------ IPC */

static char ipc_last_error[256];

static void
ipc_last_error_set(const char *s)
{
	snprintf(ipc_last_error, sizeof(ipc_last_error), "%s", s ? s : "");
}

static void
config_warn(const char *msg)
{
	fprintf(stderr, "progressive: %s\n", msg);
}

static const char *
client_role_name(Client *c)
{
	if (c->isfloat)
		return "float";
	if (!c->body)
		return "unmanaged";
	if (c->body->parent)
		return "satellite";
	return c->body->kind == BODY_STAR ? "star" : "planet";
}

typedef struct { char *buf; size_t cap, len; } Out;

static void
out_add(Out *o, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (o->len >= o->cap)
		return;
	va_start(ap, fmt);
	n = vsnprintf(o->buf + o->len, o->cap - o->len, fmt, ap);
	va_end(ap);
	if (n > 0)
		o->len = MIN(o->cap - 1, o->len + (size_t)n);
}

static void
out_window(Out *o, Client *c)
{
	char appid[512], title[1024];
	V3 p = c->body ? c->body->pos : v3(0, 0, 0);

	pipc_json_escape(appid, sizeof(appid), client_get_appid(c));
	pipc_json_escape(title, sizeof(title), client_get_title(c));
	out_add(o, "{\"id\":%d,\"appid\":\"%s\",\"title\":\"%s\",\"monitor\":\"%s\",\"tag\":%d,\"role\":\"%s\","
		"\"parent\":%d,\"x\":%.1f,\"y\":%.1f,\"z\":%.1f,\"width\":%d,\"height\":%d,"
		"\"focused\":%s,\"fullscreen\":%s}",
		c->id, appid, title, c->mon ? c->mon->wlr_output->name : "", c->tag + 1,
		client_role_name(c), (c->body && c->body->parent && body_client(c->body->parent)) ?
		body_client(c->body->parent)->id : 0, p.x, p.y, p.z, c->geom.width, c->geom.height,
		c == focustop(selmon) ? "true" : "false", c->isfullscreen ? "true" : "false");
}

static const char *
mode_name(Monitor *m)
{
	return m && m->mode == ModeOrbital ? "orbital" : "space";
}

static void
ipc_drop(IpcClient *c)
{
	if (c->src) {
		wl_event_source_remove(c->src);
		c->src = NULL;
	}
}

static void
fmt_mode(char *buf, size_t cap, Monitor *m)
{
	snprintf(buf, cap, "{\"event\":\"mode\",\"mode\":\"%s\",\"monitor\":\"%s\"}",
		mode_name(m), m->wlr_output->name);
}

static void
fmt_focus(char *buf, size_t cap, Client *c)
{
	Out o = { buf, cap, 0 };

	out_add(&o, "{\"event\":\"focus\",\"window\":");
	if (c)
		out_window(&o, c);
	else
		out_add(&o, "null");
	out_add(&o, "}");
}

static void
fmt_window(char *buf, size_t cap, const char *kind, Client *c)
{
	Out o = { buf, cap, 0 };

	out_add(&o, "{\"event\":\"window\",\"kind\":\"%s\",\"window\":", kind);
	out_window(&o, c);
	out_add(&o, "}");
}

static void
fmt_kblayout(char *buf, size_t cap, const char *name)
{
	char esc[160];

	pipc_json_escape(esc, sizeof(esc), name);
	snprintf(buf, cap, "{\"event\":\"kblayout\",\"name\":\"%s\"}", esc);
}

static void
fmt_monitor(char *buf, size_t cap, Monitor *m)
{
	snprintf(buf, cap, "{\"event\":\"monitor\",\"name\":\"%s\",\"x\":%d,\"y\":%d,"
		"\"width\":%d,\"height\":%d,\"mode\":\"%s\"}", m->wlr_output->name, m->m.x, m->m.y,
		m->m.width, m->m.height, mode_name(m));
}

/* Name of the active keyboard layout (empty if unknown) */
static void
current_kblayout(char *out, size_t cap)
{
	struct wlr_keyboard *k = &kb_group->wlr_group->keyboard;
	const char *n;

	out[0] = 0;
	if (!k->keymap || !k->xkb_state)
		return;
	n = xkb_keymap_layout_get_name(k->keymap,
		xkb_state_serialize_layout(k->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE));
	snprintf(out, cap, "%s", n ? n : "");
}

#include "ipc/wl_ipc.h"

static void
ipc_event_mode(Monitor *m)
{
	char buf[256];

	ipc_wl_mode(m);
	fmt_mode(buf, sizeof(buf), m);
	ipc_broadcast(&ipc, PIPC_T_MODE, buf, ipc_drop);
}

static void
ipc_event_impact(int a, int b, double speed, int freed)
{
	char buf[256];

	ipc_wl_impact(a, b, speed, freed);
	snprintf(buf, sizeof(buf), "{\"event\":\"impact\",\"a\":%d,\"b\":%d,\"speed\":%.1f,\"freed\":%d}",
		a, b, speed, freed);
	ipc_broadcast(&ipc, PIPC_T_IMPACT, buf, ipc_drop);
}

static void
ipc_event_focus(Client *c)
{
	char buf[2048];

	ipc_wl_focus(c);
	fmt_focus(buf, sizeof(buf), c);
	ipc_broadcast(&ipc, PIPC_T_FOCUS, buf, ipc_drop);
}

static void
ipc_event_window(const char *kind, Client *c)
{
	char buf[2048];

	ipc_wl_window(kind, c);
	fmt_window(buf, sizeof(buf), kind, c);
	ipc_broadcast(&ipc, PIPC_T_WINDOW, buf, ipc_drop);
}

static void
ipc_event_kblayout(const char *name)
{
	char buf[256];

	ipc_wl_kblayout();
	fmt_kblayout(buf, sizeof(buf), name);
	ipc_broadcast(&ipc, PIPC_T_KBLAYOUT, buf, ipc_drop);
}

static const char *
tag_mode_name(Monitor *m, int t)
{
	TagState *ts = t >= 0 && t < CFG_MAX_TAGS ? m->tags[t] : NULL;

	if (t == m->tag)
		return mode_name(m);
	if (ts)
		return ts->mode == ModeOrbital ? "orbital" : "space";
	return cfg.start_mode && !strcmp(cfg.start_mode, "orbital") ? "orbital" : "space";
}

/* One tag of a monitor */
static void
fmt_tag(char *buf, size_t cap, Monitor *m, int t)
{
	Out o = { buf, cap, 0 };
	TagState *ts = t < CFG_MAX_TAGS ? m->tags[t] : NULL;
	Client *f = tag_focus_client(m, t);
	double zoom = t == m->tag ? m->cam.cur.zoom : (ts ? ts->cam.cur.zoom : 1.0);

	out_add(&o, "{\"event\":\"tag\",\"monitor\":\"%s\",\"tag\":%d,\"tags\":%d,\"active\":%s,"
		"\"urgent\":%s,\"windows\":%d,\"mode\":\"%s\",\"zoom\":%.3f,\"focus\":",
		m->wlr_output->name, t + 1, cfg.tags, t == m->tag ? "true" : "false",
		tag_urgent(m, t) ? "true" : "false", tag_window_count(m, t), tag_mode_name(m, t), zoom);
	if (f)
		out_window(&o, f);
	else
		out_add(&o, "null");
	out_add(&o, "}");
}

static uint32_t
tag_signature(Monitor *m, int t)
{
	Client *f = tag_focus_client(m, t);

	return (uint32_t)((t == m->tag ? 1u : 0u) | (tag_urgent(m, t) ? 2u : 0u) |
		(m->tags[t] || t == m->tag ? (uint32_t)(strcmp(tag_mode_name(m, t), "orbital") ? 0u : 4u) : 0u) |
		(((uint32_t)tag_window_count(m, t) & 0xfffu) << 3) |
		(((uint32_t)(f ? f->id : 0) & 0x1ffffu) << 15));
}

static void
ipc_event_tags(Monitor *m)
{
	char buf[4096];
	int t;

	if (!m)
		return;
	for (t = 0; t < CFG_MAX_TAGS; t++) {
		uint32_t sig;

		if (t >= cfg.tags) {
			m->tag_sig[t] = 0;
			continue;
		}
		sig = tag_signature(m, t);
		if (sig == m->tag_sig[t])
			continue;
		m->tag_sig[t] = sig;
		fmt_tag(buf, sizeof(buf), m, t);
		ipc_broadcast(&ipc, PIPC_T_TAG, buf, ipc_drop);
	}
}

/* The wallpaper: what is shown and where it came from */
static void
fmt_rootimage(char *buf, size_t cap)
{
	char esc[PATH_MAX * 2];

	pipc_json_escape(esc, sizeof(esc), wp_path ? wp_path : "");
	snprintf(buf, cap, "{\"event\":\"rootimage\",\"path\":\"%s\",\"source\":\"%s\",\"active\":%s}",
		esc, wp_source == WpIpc ? "ipc" : wp_source == WpConfig ? "config" : "none",
		wp_buf ? "true" : "false");
}

static void
ipc_event_rootimage(void)
{
	char buf[PATH_MAX * 2 + 128];

	ipc_wl_rootimage();
	fmt_rootimage(buf, sizeof(buf));
	ipc_broadcast(&ipc, PIPC_T_ROOTIMAGE, buf, ipc_drop);
}

static void
ipc_event_monitor(Monitor *m)
{
	char buf[384];

	fmt_monitor(buf, sizeof(buf), m);
	ipc_broadcast(&ipc, PIPC_T_MONITOR, buf, ipc_drop);
}

static bool
ipc_watch_init(void *ud, IpcClient *cl, unsigned topics)
{
	char buf[2048];
	Monitor *m;
	Client *c;

	(void)ud;
	if (topics & PIPC_T_FOCUS) {
		fmt_focus(buf, sizeof(buf), selmon ? focustop(selmon) : NULL);
		if (!ipc_client_send(cl, buf))
			return false;
	}
	if (topics & (PIPC_T_MODE | PIPC_T_MONITOR)) {
		wl_list_for_each(m, &mons, link) {
			if (topics & PIPC_T_MODE) {
				fmt_mode(buf, sizeof(buf), m);
				if (!ipc_client_send(cl, buf))
					return false;
			}
			if (topics & PIPC_T_MONITOR) {
				fmt_monitor(buf, sizeof(buf), m);
				if (!ipc_client_send(cl, buf))
					return false;
			}
		}
	}
	if (topics & PIPC_T_TAG) {
		wl_list_for_each(m, &mons, link) {
			int t;

			for (t = 0; t < cfg.tags; t++) {
				char tb[4096];

				fmt_tag(tb, sizeof(tb), m, t);
				if (!ipc_client_send(cl, tb))
					return false;
			}
		}
	}
	if (topics & PIPC_T_ROOTIMAGE) {
		char rb[PATH_MAX * 2 + 128];

		fmt_rootimage(rb, sizeof(rb));
		if (!ipc_client_send(cl, rb))
			return false;
	}
	if ((topics & PIPC_T_KBLAYOUT) && kb_group) {
		char name[160];

		current_kblayout(name, sizeof(name));
		fmt_kblayout(buf, sizeof(buf), name);
		if (!ipc_client_send(cl, buf))
			return false;
	}
	if (topics & PIPC_T_WINDOW) {
		wl_list_for_each(c, &clients, link) {
			if (!c->mon || !client_surface(c) || !client_surface(c)->mapped)
				continue;
			fmt_window(buf, sizeof(buf), "existing", c);
			if (!ipc_client_send(cl, buf))
				return false;
		}
	}
	return true;
}

static void
ipc_error(char *out, size_t cap, const char *msg)
{
	char esc[300];

	pipc_json_escape(esc, sizeof(esc), msg);
	snprintf(out, cap, "{\"ok\":false,\"error\":\"%s\"}", esc);
}

static void
ipc_handle(void *ud, char *line, char *out, size_t cap)
{
	char *save = NULL, *cmd, *a1, *a2;
	char rest[PATH_MAX + 8];
	size_t rl;
	Out o = { out, cap, 0 };
	Client *c;
	int id = 0;

	(void)ud;
	cmd = strtok_r(line, " \t", &save);
	if (!cmd) {
		ipc_error(out, cap, "empty command");
		return;
	}
	/* the rest of the line as one argument (a path may contain spaces) */
	snprintf(rest, sizeof(rest), "%s", save ? save + strspn(save, " \t") : "");
	for (rl = strlen(rest); rl > 0 && (rest[rl - 1] == ' ' || rest[rl - 1] == '\t'); rl--)
		rest[rl - 1] = '\0';
	a1 = strtok_r(NULL, " \t", &save);
	a2 = strtok_r(NULL, " \t", &save);

	if (!strcmp(cmd, "ping")) {
		snprintf(out, cap, "{\"ok\":true,\"pong\":true,\"protocol\":%d,\"version\":\"%s\"}",
			PIPC_VERSION, VERSION);
	} else if (!strcmp(cmd, "state")) {
		Monitor *m;
		bool first = true;

		out_add(&o, "{\"ok\":true,\"protocol\":%d,\"mode\":\"%s\",\"locked\":%s,", PIPC_VERSION,
			mode_name(selmon), locked ? "true" : "false");
		out_add(&o, "\"focus\":");
		if ((c = focustop(selmon)))
			out_window(&o, c);
		else
			out_add(&o, "null");
		{
			char name[160] = "";
			struct wlr_keyboard *k = &kb_group->wlr_group->keyboard;

			if (k->keymap && k->xkb_state) {
				const char *n = xkb_keymap_layout_get_name(k->keymap,
					xkb_state_serialize_layout(k->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE));
				pipc_json_escape(name, sizeof(name), n ? n : "");
			}
			out_add(&o, ",\"kblayout\":\"%s\",\"config_error\":\"%s\",\"monitors\":[", name,
				ipc_last_error);
		}
		wl_list_for_each(m, &mons, link) {
			out_add(&o, "%s{\"name\":\"%s\",\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d,"
				"\"mode\":\"%s\",\"zoom\":%.3f,\"bodies\":%d,\"orbits\":%s,\"selected\":%s,"
				"\"tag\":%d,\"tags\":%d}",
				first ? "" : ",", m->wlr_output->name, m->m.x, m->m.y, m->m.width, m->m.height,
				mode_name(m), m->cam.cur.zoom, m->uni->n, m->orbits_visible ? "true" : "false",
				m == selmon ? "true" : "false", m->tag + 1, cfg.tags);
			first = false;
		}
		out_add(&o, "]}");
	} else if (!strcmp(cmd, "list")) {
		bool first = true;

		out_add(&o, "{\"ok\":true,\"windows\":[");
		wl_list_for_each(c, &clients, link) {
			if (!c->mon || !client_surface(c) || !client_surface(c)->mapped)
				continue;
			if (!first)
				out_add(&o, ",");
			out_window(&o, c);
			first = false;
		}
		out_add(&o, "]}");
	} else if (!strcmp(cmd, "mode")) {
		run_action("mode", a1 ? a1 : "toggle", 0);
		snprintf(out, cap, "{\"ok\":true,\"mode\":\"%s\"}", mode_name(selmon));
	} else if (!strcmp(cmd, "focus")) {
		if (!a1) {
			ipc_error(out, cap, "usage: focus <id|next|prev|parent|child>");
			return;
		}
		if (!strcmp(a1, "next") || !strcmp(a1, "prev") || !strcmp(a1, "parent") || !strcmp(a1, "child")) {
			char act[16];

			snprintf(act, sizeof(act), "focus%s", a1);
			run_action(act, NULL, 0);
		} else if ((id = atoi(a1)) > 0 && (c = client_by_id(id))) {
			focus_and_fly(c);
		} else {
			ipc_error(out, cap, "no such window");
			return;
		}
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "detach") || !strcmp(cmd, "star") || !strcmp(cmd, "kill") ||
			!strcmp(cmd, "planetary")) {
		id = a1 ? atoi(a1) : 0;
		if (!(c = target_client(id))) {
			ipc_error(out, cap, "no such window");
			return;
		}
		if (!strcmp(cmd, "detach"))
			action_detach(c);
		else if (!strcmp(cmd, "star"))
			action_togglestar(c);
		else if (!strcmp(cmd, "planetary"))
			action_toggleplanetary(c);
		else
			client_send_close(c);
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "planetstack")) {
		if (!a1 || (strcmp(a1, "1") && strcmp(a1, "+1") && strcmp(a1, "-1"))) {
			ipc_error(out, cap, "usage: planetstack <1|-1>");
			return;
		}
		action_planetstack(focustop(selmon), a1[0] == '-' ? -1 : 1);
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "camera")) {
		const char *act = NULL;

		if (!a1) {
			ipc_error(out, cap, "usage: camera <center|reset|zoom-in|zoom-out|fly <dir>|rotate <dir>>");
			return;
		}
		if (!strcmp(a1, "center")) act = "cameracenter";
		else if (!strcmp(a1, "reset")) act = "camerareset";
		else if (!strcmp(a1, "zoom-in")) act = "zoomin";
		else if (!strcmp(a1, "zoom-out")) act = "zoomout";
		else if ((!strcmp(a1, "fly") || !strcmp(a1, "rotate")) && a2) {
			static char buf[24];

			snprintf(buf, sizeof(buf), "%s%s", a1, a2);
			act = buf;
		}
		if (!act || !run_action(act, NULL, 0)) {
			ipc_error(out, cap, "unknown camera command");
			return;
		}
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "orbits")) {
		if (!a1 || (strcmp(a1, "show") && strcmp(a1, "hide") && strcmp(a1, "toggle"))) {
			ipc_error(out, cap, "usage: orbits <show|hide|toggle>");
			return;
		}
		run_action("orbits", a1, 0);
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "speed")) {
		char *end = NULL;
		double v = a1 ? strtod(a1, &end) : 0.0;

		if (!a1 || end == a1 || *end || fabs(v) > 3600.0) {
			ipc_error(out, cap, "usage: speed <degrees-per-second>");
			return;
		}
		run_action("setorbitspeed", NULL, v);
		snprintf(out, cap, "{\"ok\":true,\"speed\":%.3f}", cfg.orbit_speed);
	} else if (!strcmp(cmd, "view")) {
		Monitor *m = selmon;
		int n;

		if (!m || !a1) {
			ipc_error(out, cap, "usage: view <1..tags|next|prev>");
			return;
		}
		if (!strcmp(a1, "next") || !strcmp(a1, "prev")) {
			run_action("cycletag", NULL, a1[0] == 'n' ? 1 : -1);
		} else if ((n = atoi(a1)) >= 1 && n <= cfg.tags) {
			tag_view(m, n - 1, mono_ms());
		} else {
			ipc_error(out, cap, "no such tag");
			return;
		}
		snprintf(out, cap, "{\"ok\":true,\"tag\":%d,\"tags\":%d}", m->tag + 1, cfg.tags);
	} else if (!strcmp(cmd, "sendtag")) {
		int n = a1 ? atoi(a1) : 0;

		id = a2 ? atoi(a2) : 0;
		if (n < 1 || n > cfg.tags) {
			ipc_error(out, cap, "usage: sendtag <1..tags> [window-id]");
			return;
		}
		if (!(c = target_client(id))) {
			ipc_error(out, cap, "no such window");
			return;
		}
		tag_send(c, n - 1, mono_ms());
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "rootimage")) {
		char err[512];

		if (!rest[0]) {
			char rb[PATH_MAX * 2 + 128];

			fmt_rootimage(rb, sizeof(rb));
			snprintf(out, cap, "{\"ok\":true,%s", rb + 1);
		} else if (!wallpaper_ipc_set(rest, err, sizeof(err), mono_ms())) {
			ipc_error(out, cap, err);
		} else {
			snprintf(out, cap, "{\"ok\":true}");
		}
	} else if (!strcmp(cmd, "kblayout")) {
		kblayout_next();
		snprintf(out, cap, "{\"ok\":true}");
	} else if (!strcmp(cmd, "quit")) {
		snprintf(out, cap, "{\"ok\":true}");
		wl_display_terminate(dpy);
	} else {
		ipc_error(out, cap, "unknown command");
	}
}

static int
ipc_client_cb(int fd, uint32_t mask, void *data)
{
	IpcClient *c = data;

	(void)fd;
	if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) || !ipc_client_read(&ipc, c)) {
		ipc_drop(c);
		ipc_client_close(&ipc, c);
	}
	return 0;
}

static int
ipc_listen_cb(int fd, uint32_t mask, void *data)
{
	IpcClient *c;

	(void)fd; (void)mask; (void)data;
	while ((c = ipc_accept(&ipc))) {
		c->src = wl_event_loop_add_fd(event_loop, c->fd, WL_EVENT_READABLE, ipc_client_cb, c);
		if (!c->src)
			ipc_client_close(&ipc, c);
	}
	return 0;
}

/* ---------------------------------------------------------------- setup */

static void
setcursorsel(struct wl_listener *l, void *d)
{
	struct wlr_seat_request_set_selection_event *event = d;

	(void)l;
	wlr_seat_set_selection(seat, event->source, event->serial);
}

static void
setpsel(struct wl_listener *l, void *d)
{
	struct wlr_seat_request_set_primary_selection_event *event = d;

	(void)l;
	wlr_seat_set_primary_selection(seat, event->source, event->serial);
}

static void gpureset(struct wl_listener *listener, void *data);

static struct wl_listener cursor_axis = {.notify = axisnotify};
static struct wl_listener cursor_button = {.notify = buttonpress};
static struct wl_listener cursor_frame = {.notify = cursorframe};
static struct wl_listener cursor_motion = {.notify = motionrelative};
static struct wl_listener cursor_motion_absolute = {.notify = motionabsolute};
static struct wl_listener cursor_swipe_begin = {.notify = swipe_begin};
static struct wl_listener cursor_swipe_update = {.notify = swipe_update};
static struct wl_listener cursor_swipe_end = {.notify = swipe_end};
static struct wl_listener cursor_pinch_begin = {.notify = pinch_begin};
static struct wl_listener cursor_pinch_update = {.notify = pinch_update};
static struct wl_listener cursor_pinch_end = {.notify = pinch_end};
static struct wl_listener gpu_reset = {.notify = gpureset};
static struct wl_listener layout_change = {.notify = updatemons};
static struct wl_listener new_idle_inhibitor = {.notify = createidleinhibitor};
static struct wl_listener new_input_device = {.notify = inputdevice};
static struct wl_listener new_virtual_keyboard = {.notify = virtualkeyboard};
static struct wl_listener new_virtual_pointer = {.notify = virtualpointer};
static struct wl_listener new_pointer_constraint = {.notify = createpointerconstraint};
static struct wl_listener new_output = {.notify = createmon};
static struct wl_listener new_xdg_toplevel = {.notify = createnotify};
static struct wl_listener new_xdg_popup = {.notify = createpopup};
static struct wl_listener new_xdg_decoration = {.notify = createdecoration};
static struct wl_listener new_layer_surface = {.notify = createlayersurface};
static struct wl_listener output_mgr_apply = {.notify = outputmgrapply};
static struct wl_listener output_mgr_test = {.notify = outputmgrtest};
static struct wl_listener output_power_mgr_set_mode = {.notify = powermgrsetmode};
static struct wl_listener request_activate = {.notify = urgent};
static struct wl_listener request_cursor = {.notify = setcursor};
static struct wl_listener request_set_psel = {.notify = setpsel};
static struct wl_listener request_set_sel = {.notify = setcursorsel};
static struct wl_listener request_set_cursor_shape = {.notify = setcursorshape};
static struct wl_listener request_start_drag = {.notify = requeststartdrag};
static struct wl_listener start_drag = {.notify = startdrag};
static struct wl_listener new_session_lock = {.notify = locksession};
#ifdef XWAYLAND
static struct wl_listener new_xwayland_surface = {.notify = createnotifyx11};
static struct wl_listener xwayland_ready = {.notify = xwaylandready};
#endif

static void
gpureset(struct wl_listener *listener, void *data)
{
	struct wlr_renderer *old_drw = drw;
	struct wlr_allocator *old_alloc = alloc;
	Monitor *m;

	(void)listener; (void)data;
	if (!(drw = fx_renderer_create(backend)))
		die("progressive: couldn't recreate the SceneFX renderer");
	if (!(alloc = wlr_allocator_autocreate(backend, drw)))
		die("progressive: couldn't recreate the allocator");
	wl_list_remove(&gpu_reset.link);
	wl_signal_add(&drw->events.lost, &gpu_reset);
	wlr_compositor_set_renderer(compositor, drw);
	wl_list_for_each(m, &mons, link)
		wlr_output_init_render(m->wlr_output, alloc, drw);
	wlr_allocator_destroy(old_alloc);
	wlr_renderer_destroy(old_drw);
}

static void
handlesig(int signo)
{
	if (signo == SIGCHLD) {
		pid_t pid;

		while ((pid = waitpid(-1, NULL, WNOHANG)) > 0)
			if (pid == child_pid)
				child_pid = -1;
	} else if (signo == SIGINT || signo == SIGTERM) {
		wl_display_terminate(dpy);
	}
}

static void
cleanuplisteners(void)
{
	wl_list_remove(&cursor_axis.link);
	wl_list_remove(&cursor_button.link);
	wl_list_remove(&cursor_frame.link);
	wl_list_remove(&cursor_motion.link);
	wl_list_remove(&cursor_motion_absolute.link);
	wl_list_remove(&cursor_swipe_begin.link);
	wl_list_remove(&cursor_swipe_update.link);
	wl_list_remove(&cursor_swipe_end.link);
	wl_list_remove(&cursor_pinch_begin.link);
	wl_list_remove(&cursor_pinch_update.link);
	wl_list_remove(&cursor_pinch_end.link);
	wl_list_remove(&cursor_tablet_proximity.link);
	wl_list_remove(&cursor_tablet_axis.link);
	wl_list_remove(&cursor_tablet_button.link);
	wl_list_remove(&cursor_tablet_tip.link);
	wl_list_remove(&gpu_reset.link);
	wl_list_remove(&layout_change.link);
	wl_list_remove(&new_idle_inhibitor.link);
	wl_list_remove(&new_input_device.link);
	wl_list_remove(&new_virtual_keyboard.link);
	wl_list_remove(&new_virtual_pointer.link);
	wl_list_remove(&new_pointer_constraint.link);
	wl_list_remove(&new_output.link);
	wl_list_remove(&new_xdg_toplevel.link);
	wl_list_remove(&new_xdg_popup.link);
	wl_list_remove(&new_xdg_decoration.link);
	wl_list_remove(&new_layer_surface.link);
	wl_list_remove(&output_mgr_apply.link);
	wl_list_remove(&output_mgr_test.link);
	wl_list_remove(&output_power_mgr_set_mode.link);
	wl_list_remove(&request_activate.link);
	wl_list_remove(&request_cursor.link);
	wl_list_remove(&request_set_psel.link);
	wl_list_remove(&request_set_sel.link);
	wl_list_remove(&request_set_cursor_shape.link);
	wl_list_remove(&request_start_drag.link);
	wl_list_remove(&start_drag.link);
	wl_list_remove(&new_session_lock.link);
#ifdef XWAYLAND
	wl_list_remove(&new_xwayland_surface.link);
	wl_list_remove(&xwayland_ready.link);
#endif
}

static void
setup(void)
{
	int drm_fd, i, sig[] = {SIGCHLD, SIGINT, SIGTERM, SIGPIPE};
	struct sigaction sa = {.sa_flags = SA_RESTART, .sa_handler = handlesig};

	sigemptyset(&sa.sa_mask);
	for (i = 0; i < (int)LENGTH(sig); i++)
		sigaction(sig[i], &sa, NULL);

	dpy = wl_display_create();
	event_loop = wl_display_get_event_loop(dpy);
	wl_list_init(&clients);
	wl_list_init(&unmanaged_list);
	wl_list_init(&fstack);
	wl_list_init(&mons);
	wl_list_init(&pointer_devices);
	wl_list_init(&fades);
	wl_list_init(&kb_devs);

	if (!(backend = wlr_backend_autocreate(event_loop, &session)))
		die("progressive: couldn't create the backend");

	/* SceneFX effects cannot be combined with direct scanout */
	setenv("WLR_SCENE_DISABLE_DIRECT_SCANOUT", "1", 1);

	scene = wlr_scene_create();
	root_bg = wlr_scene_rect_create(&scene->tree, 0, 0, cfg.rootcolor);
	color_fade_value(&root_fade, cfg.rootcolor);
	memcpy(root_shown, cfg.rootcolor, sizeof(root_shown));
	color_fade_value(&stars_fade, stars_goal());
	for (i = 0; i < NUM_LAYERS; i++)
		layers[i] = wlr_scene_tree_create(&scene->tree);
	if (cfg.blur)
		wlr_scene_set_blur_data(scene, cfg.blur_num_passes, cfg.blur_radius, cfg.blur_noise,
			cfg.blur_brightness, cfg.blur_contrast, cfg.blur_saturation);
	wallpaper_apply_config(mono_ms());
	drag_icon = wlr_scene_tree_create(&scene->tree);
	wlr_scene_node_place_below(&drag_icon->node, &layers[LyrBlock]->node);

	if (!(drw = fx_renderer_create(backend)))
		die("progressive: couldn't create the SceneFX renderer");
	wl_signal_add(&drw->events.lost, &gpu_reset);
	wlr_renderer_init_wl_shm(drw, dpy);
	if (wlr_renderer_get_texture_formats(drw, WLR_BUFFER_CAP_DMABUF)) {
		wlr_drm_create(dpy, drw);
		wlr_scene_set_linux_dmabuf_v1(scene, wlr_linux_dmabuf_v1_create_with_renderer(dpy, 5, drw));
	}
	if ((drm_fd = wlr_renderer_get_drm_fd(drw)) >= 0 && drw->features.timeline &&
			backend->features.timeline)
		wlr_linux_drm_syncobj_manager_v1_create(dpy, 1, drm_fd);
	if (!(alloc = wlr_allocator_autocreate(backend, drw)))
		die("progressive: couldn't create the allocator");

	compositor = wlr_compositor_create(dpy, 6, drw);
	wlr_subcompositor_create(dpy);
	wlr_data_device_manager_create(dpy);
	wlr_export_dmabuf_manager_v1_create(dpy);
	wlr_screencopy_manager_v1_create(dpy);
	wlr_data_control_manager_v1_create(dpy);
	wlr_ext_data_control_manager_v1_create(dpy, 1);
	wlr_primary_selection_v1_device_manager_create(dpy);
	wlr_viewporter_create(dpy);
	wlr_single_pixel_buffer_manager_v1_create(dpy);
	wlr_fractional_scale_manager_v1_create(dpy, 1);
	wlr_presentation_create(dpy, backend, 2);
	wlr_alpha_modifier_v1_create(dpy);

	activation = wlr_xdg_activation_v1_create(dpy);
	wl_signal_add(&activation->events.request_activate, &request_activate);
	wlr_scene_set_gamma_control_manager_v1(scene, wlr_gamma_control_manager_v1_create(dpy));

	power_mgr = wlr_output_power_manager_v1_create(dpy);
	wl_signal_add(&power_mgr->events.set_mode, &output_power_mgr_set_mode);
	foreign_toplevel_mgr = wlr_foreign_toplevel_manager_v1_create(dpy);
	workspaces_init();

	output_layout = wlr_output_layout_create(dpy);
	wl_signal_add(&output_layout->events.change, &layout_change);
	wlr_xdg_output_manager_v1_create(dpy, output_layout);
	wl_signal_add(&backend->events.new_output, &new_output);

	xdg_shell = wlr_xdg_shell_create(dpy, 6);
	wl_signal_add(&xdg_shell->events.new_toplevel, &new_xdg_toplevel);
	wl_signal_add(&xdg_shell->events.new_popup, &new_xdg_popup);
	layer_shell = wlr_layer_shell_v1_create(dpy, 3);
	wl_signal_add(&layer_shell->events.new_surface, &new_layer_surface);
	idle_notifier = wlr_idle_notifier_v1_create(dpy);
	idle_inhibit_mgr = wlr_idle_inhibit_v1_create(dpy);
	wl_signal_add(&idle_inhibit_mgr->events.new_inhibitor, &new_idle_inhibitor);

	session_lock_mgr = wlr_session_lock_manager_v1_create(dpy);
	wl_signal_add(&session_lock_mgr->events.new_lock, &new_session_lock);
	locked_bg = wlr_scene_rect_create(layers[LyrBlock], sgeom.width, sgeom.height,
		(float [4]){0.1f, 0.1f, 0.1f, 1.0f});
	wlr_scene_node_set_enabled(&locked_bg->node, 0);

	wlr_server_decoration_manager_set_default_mode(wlr_server_decoration_manager_create(dpy),
		WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
	xdg_decoration_mgr = wlr_xdg_decoration_manager_v1_create(dpy);
	wl_signal_add(&xdg_decoration_mgr->events.new_toplevel_decoration, &new_xdg_decoration);

	pointer_constraints = wlr_pointer_constraints_v1_create(dpy);
	wl_signal_add(&pointer_constraints->events.new_constraint, &new_pointer_constraint);
	relative_pointer_mgr = wlr_relative_pointer_manager_v1_create(dpy);

	cursor = wlr_cursor_create();
	wlr_cursor_attach_output_layout(cursor, output_layout);
	cursor_apply_config();
	setenv("XDG_CURRENT_DESKTOP", "progressive:wlroots", 1);
	setenv("XDG_SESSION_TYPE", "wayland", 1);

	wl_signal_add(&cursor->events.motion, &cursor_motion);
	wl_signal_add(&cursor->events.motion_absolute, &cursor_motion_absolute);
	wl_signal_add(&cursor->events.button, &cursor_button);
	wl_signal_add(&cursor->events.axis, &cursor_axis);
	wl_signal_add(&cursor->events.frame, &cursor_frame);
	wl_signal_add(&cursor->events.swipe_begin, &cursor_swipe_begin);
	wl_signal_add(&cursor->events.swipe_update, &cursor_swipe_update);
	wl_signal_add(&cursor->events.swipe_end, &cursor_swipe_end);
	wl_signal_add(&cursor->events.pinch_begin, &cursor_pinch_begin);
	wl_signal_add(&cursor->events.pinch_update, &cursor_pinch_update);
	wl_signal_add(&cursor->events.pinch_end, &cursor_pinch_end);

	tablet_mgr = wlr_tablet_v2_create(dpy);
	wl_signal_add(&cursor->events.tablet_tool_proximity, &cursor_tablet_proximity);
	wl_signal_add(&cursor->events.tablet_tool_axis, &cursor_tablet_axis);
	wl_signal_add(&cursor->events.tablet_tool_button, &cursor_tablet_button);
	wl_signal_add(&cursor->events.tablet_tool_tip, &cursor_tablet_tip);

	cursor_shape_mgr = wlr_cursor_shape_manager_v1_create(dpy, 1);
	wl_signal_add(&cursor_shape_mgr->events.request_set_shape, &request_set_cursor_shape);

	wl_signal_add(&backend->events.new_input, &new_input_device);
	virtual_keyboard_mgr = wlr_virtual_keyboard_manager_v1_create(dpy);
	wl_signal_add(&virtual_keyboard_mgr->events.new_virtual_keyboard, &new_virtual_keyboard);
	virtual_pointer_mgr = wlr_virtual_pointer_manager_v1_create(dpy);
	wl_signal_add(&virtual_pointer_mgr->events.new_virtual_pointer, &new_virtual_pointer);

	ipc_wl_init();
	seat = wlr_seat_create(dpy, "seat0");
	if (!seat)
		die("progressive: could not create the seat");
	pointer_gestures = wlr_pointer_gestures_v1_create(dpy);
	wl_signal_add(&seat->events.request_set_cursor, &request_cursor);
	wl_signal_add(&seat->events.request_set_selection, &request_set_sel);
	wl_signal_add(&seat->events.request_set_primary_selection, &request_set_psel);
	wl_signal_add(&seat->events.request_start_drag, &request_start_drag);
	wl_signal_add(&seat->events.start_drag, &start_drag);

	keyboard_apply_config();
	keyboard_resolve_keys();
	kb_group = createkeyboardgroup();
	wl_list_init(&kb_group->destroy.link);

	output_mgr = wlr_output_manager_v1_create(dpy);
	wl_signal_add(&output_mgr->events.apply, &output_mgr_apply);
	wl_signal_add(&output_mgr->events.test, &output_mgr_test);

	unsetenv("DISPLAY");
#ifdef XWAYLAND
	if ((xwayland = wlr_xwayland_create(dpy, compositor, 1))) {
		setenv("DISPLAY", xwayland->display_name, 1);
		wl_signal_add(&xwayland->events.ready, &xwayland_ready);
		wl_signal_add(&xwayland->events.new_surface, &new_xwayland_surface);
	} else {
		fprintf(stderr, "progressive: failed to start XWayland, continuing without it\n");
	}
#endif
}

/* Screen sharing (OBS with PipeWire, browsers) */
static void
set_activation_env(void)
{
	if (!getenv("DBUS_SESSION_BUS_ADDRESS")) {
		fprintf(stderr, "progressive: not updating the dbus environment: "
			"DBUS_SESSION_BUS_ADDRESS is not set (start with dbus-run-session)\n");
		return;
	}
	spawn_cmd("dbus-update-activation-environment DISPLAY WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE");
	spawn_cmd("systemctl --user import-environment DISPLAY WAYLAND_DISPLAY XDG_CURRENT_DESKTOP XDG_SESSION_TYPE");
}

static void
run(const char *startup)
{
	const char *socket = wl_display_add_socket_auto(dpy);
	char path[128];
	size_t i;

	if (!socket)
		die("progressive: unable to create a Wayland socket");
	setenv("WAYLAND_DISPLAY", socket, 1);
	if (!wlr_backend_start(backend))
		die("progressive: failed to start the backend");

	if (pipc_socket_path(path, sizeof(path), socket) == 0 &&
			ipc_open(&ipc, path, ipc_handle, NULL) >= 0) {
		ipc.on_watch = ipc_watch_init;
		setenv("PROGRESSIVE_SOCKET", path, 1);
		ipc_listen_src = wl_event_loop_add_fd(event_loop, ipc.listen_fd, WL_EVENT_READABLE,
			ipc_listen_cb, NULL);
	} else {
		fprintf(stderr, "progressive: IPC socket unavailable, progressivectl will not work\n");
		ipc.listen_fd = -1;
	}

	selmon = xytomon(cursor->x, cursor->y);
	wlr_cursor_warp_closest(cursor, NULL, cursor->x, cursor->y);
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");

	set_activation_env();
	for (i = 0; i < cfg.nautostart; i++)
		spawn_cmd(cfg.autostart[i]);
	if (startup) {
		if ((child_pid = fork()) == 0) {
			setsid();
			execl("/bin/sh", "/bin/sh", "-c", startup, (char *)NULL);
			_exit(127);
		}
	}
	unsetenv("XDG_CURRENT_DESKTOP");
	config_watch_init();
	wl_display_run(dpy);
}

static void
cleanup(void)
{
	cleanuplisteners();
#ifdef XWAYLAND
	wlr_xwayland_destroy(xwayland);
	xwayland = NULL;
#endif
	wl_display_destroy_clients(dpy);
	ipc_wl_finish();
	if (child_pid > 0) {
		kill(-child_pid, SIGTERM);
		waitpid(child_pid, NULL, 0);
	}
	config_watch_stop();
	if (ipc.listen_fd >= 0) {
		if (ipc_listen_src)
			wl_event_source_remove(ipc_listen_src);
		ipc_close(&ipc);
	}
	wlr_xcursor_manager_destroy(cursor_mgr);
	destroykeyboardgroup(&kb_group->destroy, NULL);
	wlr_backend_destroy(backend);
	wl_display_destroy(dpy);
	wallpaper_cleanup();
	wlr_scene_node_destroy(&scene->tree.node);
	wlr_renderer_destroy(drw);
	wlr_allocator_destroy(alloc);
	config_free(&cfg);
	free(key_syms);
	free(config_user_path);
}

static char *
default_user_config(void)
{
	const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
	char buf[PATH_MAX];

	if (xdg && *xdg)
		snprintf(buf, sizeof(buf), "%s/progressive/config.py", xdg);
	else if (home && *home)
		snprintf(buf, sizeof(buf), "%s/.config/progressive/config.py", home);
	else
		return NULL;
	return strdup(buf);
}

int
main(int argc, char *argv[])
{
	char *startup = NULL, err[512];
	int c, debug = 0;

	while ((c = getopt(argc, argv, "s:c:dvh")) != -1) {
		if (c == 's')
			startup = optarg;
		else if (c == 'c')
			config_user_path = strdup(optarg);
		else if (c == 'd')
			debug = 1;
		else if (c == 'v')
			die("progressive " VERSION);
		else
			goto usage;
	}
	if (optind < argc)
		goto usage;
	if (!getenv("XDG_RUNTIME_DIR"))
		die("progressive: XDG_RUNTIME_DIR must be set");
	if (!config_user_path)
		config_user_path = default_user_config();

	wlr_log_init(debug ? WLR_DEBUG : WLR_ERROR, NULL);
	config_defaults(&cfg);
	if (!config_load(&cfg, DEFAULT_CONFIG_PATH, config_user_path, err, sizeof(err), config_warn)) {
		fprintf(stderr, "progressive: configuration error: %s\nprogressive: using built-in defaults\n", err);
		ipc_last_error_set(err);
		config_load(&cfg, NULL, NULL, err, sizeof(err), NULL);
	}
	border_type = !strcmp(cfg.border_color_type, "BrdOriginal") ? BrdOriginal :
		!strcmp(cfg.border_color_type, "BrdStart") ? BrdStart :
		!strcmp(cfg.border_color_type, "BrdEnd") ? BrdEnd : BrdStartEnd;
	ipc.listen_fd = -1;

	setup();
	run(startup);
	cleanup();
	return 0;

usage:
	die("Usage: progressive [-s startup command] [-c config.py] [-d] [-v]");
}
