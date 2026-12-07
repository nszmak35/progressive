#ifndef PROGRESSIVE_INPUT_POINTER_H
#define PROGRESSIVE_INPUT_POINTER_H

static Monitor *
xytomon(double x, double y)
{
	struct wlr_output *o = wlr_output_layout_output_at(output_layout, x, y);

	return o ? o->data : NULL;
}

static void
node_to_surface_coords(struct wlr_scene_node *node, struct wlr_surface *surface, double *x, double *y)
{
	struct wlr_scene_buffer *b;
	struct wlr_fbox full, cur;
	double tx, ty;

	if (!node || node->type != WLR_SCENE_NODE_BUFFER || !surface)
		return;
	b = wlr_scene_buffer_from_node(node);
	if (b->dst_width <= 0 || b->dst_height <= 0 ||
			surface->current.width <= 0 || surface->current.height <= 0)
		return;
	tx = *x / (double)b->dst_width;
	ty = *y / (double)b->dst_height;
	cur = b->src_box;
	if (b->transform == WL_OUTPUT_TRANSFORM_NORMAL && !wlr_fbox_empty(&cur)) {
		wlr_surface_get_buffer_source_box(surface, &full);
		if (wlr_fbox_empty(&full) && b->buffer)
			full = (struct wlr_fbox){ 0, 0, b->buffer->width, b->buffer->height };
		if (!wlr_fbox_empty(&full)) {
			tx = (cur.x + tx * cur.width - full.x) / full.width;
			ty = (cur.y + ty * cur.height - full.y) / full.height;
		}
	}
	*x = tx * surface->current.width;
	*y = ty * surface->current.height;
}

static void
xytonode(double x, double y, struct wlr_surface **psurface, Client **pc, LayerSurface **pl,
		double *nx, double *ny)
{
	struct wlr_scene_node *node, *pnode;
	struct wlr_surface *surface = NULL;
	struct wlr_scene_surface *scene_surface;
	Client *c = NULL;
	LayerSurface *l = NULL;
	double lx, ly;
	int layer;

	for (layer = NUM_LAYERS - 1; !surface && layer >= 0; layer--) {
		if (layer == LyrFade || !layers[layer]->node.enabled)
			continue;
		if (!(node = wlr_scene_node_at(&layers[layer]->node, x, y, &lx, &ly)))
			continue;
		if (node->type == WLR_SCENE_NODE_BUFFER) {
			scene_surface = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
			if (!scene_surface)
				continue;
			surface = scene_surface->surface;
			node_to_surface_coords(node, surface, &lx, &ly);
		}
		for (pnode = node; pnode && !c; pnode = &pnode->parent->node)
			c = pnode->data;
		if (c && c->type == LayerShell) {
			c = NULL;
			l = pnode ? pnode->data : NULL;
		}
		/* a window of the leaving tag (tag switch animation) cannot be picked */
		if (c && c->mon && !client_is_unmanaged(c) && c->tag != c->mon->tag) {
			c = NULL;
			surface = NULL;
			continue;
		}
		if (nx)
			*nx = lx;
		if (ny)
			*ny = ly;
	}
	if (psurface)
		*psurface = surface;
	if (pc)
		*pc = c;
	if (pl)
		*pl = l;
}

static void
pointerfocus(Client *c, struct wlr_surface *surface, double sx, double sy, uint32_t time)
{
	struct timespec now;
	bool real_motion = time != 0;

	if (cfg.sloppyfocus && real_motion && c && !client_is_unmanaged(c) &&
			(surface != seat->pointer_state.focused_surface || c != pointer_hover_client))
		focusclient(c, 0);
	if (real_motion)
		pointer_hover_client = c;
	if (!surface) {
		wlr_seat_pointer_notify_clear_focus(seat);
		return;
	}
	if (!time) {
		clock_gettime(CLOCK_MONOTONIC, &now);
		time = (uint32_t)(now.tv_sec * 1000 + now.tv_nsec / 1000000);
	}
	wlr_seat_pointer_notify_enter(seat, surface, sx, sy);
	wlr_seat_pointer_notify_motion(seat, time, sx, sy);
}

static void
cursorconstrain(struct wlr_pointer_constraint_v1 *constraint)
{
	if (active_constraint == constraint)
		return;
	if (active_constraint)
		wlr_pointer_constraint_v1_send_deactivated(active_constraint);
	active_constraint = constraint;
	wlr_pointer_constraint_v1_send_activated(constraint);
}

static void
cursorwarptohint(void)
{
	Client *c = NULL;
	double sx = active_constraint->current.cursor_hint.x;
	double sy = active_constraint->current.cursor_hint.y;

	toplevel_from_wlr_surface(active_constraint->surface, &c, NULL);
	if (c && active_constraint->current.cursor_hint.enabled) {
		wlr_cursor_warp(cursor, NULL, sx + c->geom.x + c->bw, sy + c->geom.y + c->bw);
		wlr_seat_pointer_warp(active_constraint->seat, sx, sy);
	}
}

static void
destroypointerconstraint(struct wl_listener *listener, void *data)
{
	PointerConstraint *pc = wl_container_of(listener, pc, destroy);

	(void)data;
	if (active_constraint == pc->constraint) {
		cursorwarptohint();
		active_constraint = NULL;
	}
	wl_list_remove(&pc->destroy.link);
	free(pc);
}

static void
createpointerconstraint(struct wl_listener *listener, void *data)
{
	PointerConstraint *pc = ecalloc(1, sizeof(*pc));

	(void)listener;
	pc->constraint = data;
	LISTEN(&pc->constraint->events.destroy, &pc->destroy, destroypointerconstraint);
}

static void
motionnotify(uint32_t time, struct wlr_input_device *device, double dx, double dy,
		double dx_unaccel, double dy_unaccel)
{
	double sx = 0, sy = 0, sx_confined, sy_confined;
	Client *c = NULL, *w = NULL;
	LayerSurface *l = NULL;
	struct wlr_surface *surface = NULL;
	struct wlr_pointer_constraint_v1 *constraint;

	if (time) {
		Monitor *nm;

		wlr_relative_pointer_manager_v1_send_relative_motion(relative_pointer_mgr, seat,
			(uint64_t)time * 1000, dx, dy, dx_unaccel, dy_unaccel);
		wl_list_for_each(constraint, &pointer_constraints->constraints, link)
			cursorconstrain(constraint);
		if (active_constraint && cursor_mode == CurNormal) {
			toplevel_from_wlr_surface(active_constraint->surface, &c, NULL);
			if (c && active_constraint->surface == seat->pointer_state.focused_surface) {
				double ck = c->k > 0.01 ? c->k : 1.0;

				sx = (cursor->x - c->geom.x) / ck - c->bw;
				sy = (cursor->y - c->geom.y) / ck - c->bw;
				if (wlr_region_confine(&active_constraint->region, sx, sy,
						sx + dx, sy + dy, &sx_confined, &sy_confined)) {
					dx = sx_confined - sx;
					dy = sy_confined - sy;
				}
				if (active_constraint->type == WLR_POINTER_CONSTRAINT_V1_LOCKED)
					return;
			}
		}
		wlr_cursor_move(cursor, device, dx, dy);
		wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
		if (cfg.sloppyfocus && (nm = xytomon(cursor->x, cursor->y)))
			selmon = nm;
	}
	wlr_scene_node_set_position(&drag_icon->node, (int)round(cursor->x), (int)round(cursor->y));

	if (cursor_mode == CurPan && pan_mon) {
		CamState s = pan_mon->cam.cur;
		double ddx = cursor->x - pan_last_x, ddy = cursor->y - pan_last_y;

		{
			/* smoothed velocity for the glide after release */
			double now = mono_ms(), dts = (now - pan_mon->pan_last_ms) / 1000.0;
			double vx, vz, vy, vp, a;

			if (pan_mon->pan_last_ms <= 0.0 || dts > 0.12 || dts < 0.0005) {
				if (pan_mon->pan_last_ms <= 0.0 || dts > 0.12)
					pan_mon->pan_vx = pan_mon->pan_vz = pan_mon->pan_vyaw = pan_mon->pan_vpitch = 0.0;
			} else {
				a = 1.0 - exp(-dts / 0.04);
				vx = -ddx / MAX(0.01, s.zoom) / dts;
				vz = -ddy / MAX(0.01, s.zoom) / dts;
				vy = -ddx * 0.005 / dts;
				vp = ddy * 0.004 / dts;
				pan_mon->pan_vx += (clampd(vx, -9000, 9000) - pan_mon->pan_vx) * a;
				pan_mon->pan_vz += (clampd(vz, -9000, 9000) - pan_mon->pan_vz) * a;
				pan_mon->pan_vyaw += (clampd(vy, -12, 12) - pan_mon->pan_vyaw) * a;
				pan_mon->pan_vpitch += (clampd(vp, -12, 12) - pan_mon->pan_vpitch) * a;
			}
			pan_mon->pan_last_ms = now;
		}
		pan_last_x = cursor->x;
		pan_last_y = cursor->y;
		if (pan_mon->mode == ModeSpace) {
			s.target.x -= ddx / MAX(0.01, s.zoom);
			s.target.z -= ddy / MAX(0.01, s.zoom);
		} else {
			s.yaw -= ddx * 0.005;
			s.pitch = clampd(s.pitch + ddy * 0.004, DEG2RAD(6.0), DEG2RAD(89.0));
		}
		pan_mon->cam.cur = pan_mon->cam.to = s;
		wake_monitor(pan_mon);
		return;
	}
	if (cursor_mode == CurMove && grabc) {
		world_drag_move(grabc, cursor->x, cursor->y, mono_ms());
		return;
	}
	if (cursor_mode == CurResize && grabc && grabc->mon) {
		double k = grabc->k > 0.01 ? grabc->k : 1.0;
		int nw = (int)lround(resize_start_w + (cursor->x - resize_cx) / k);
		int nh = (int)lround(resize_start_h + (cursor->y - resize_cy) / k);

		nw = MIN(MAX_WINDOW_WIDTH, MAX(MIN_WINDOW_WIDTH, nw));
		nh = MIN(MAX_WINDOW_HEIGHT, MAX(MIN_WINDOW_HEIGHT, nh));
		grabc->resize = client_set_size(grabc, nw - 2 * (int)grabc->bw, nh - 2 * (int)grabc->bw);
		return;
	}

	xytonode(cursor->x, cursor->y, &surface, &c, NULL, &sx, &sy);
	if (cursor_mode == CurPressed && !seat->drag &&
			surface != seat->pointer_state.focused_surface &&
			toplevel_from_wlr_surface(seat->pointer_state.focused_surface, &w, &l) >= 0) {
		c = w;
		surface = seat->pointer_state.focused_surface;
		if (l) {
			sx = cursor->x - l->scene->node.x;
			sy = cursor->y - l->scene->node.y;
		} else {
			double wk = w->k > 0.01 ? w->k : 1.0;

			sx = (cursor->x - w->geom.x) / wk - w->bw;
			sy = (cursor->y - w->geom.y) / wk - w->bw;
		}
	}
	if (!surface && !seat->drag)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
	pointerfocus(c, surface, sx, sy, time);
}

static void
motionrelative(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_motion_event *event = data;

	(void)listener;
	motionnotify(event->time_msec, &event->pointer->base, event->delta_x, event->delta_y,
		event->unaccel_dx, event->unaccel_dy);
}

static void
motionabsolute(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_motion_absolute_event *event = data;
	double lx, ly, dx, dy;

	(void)listener;
	if (!event->time_msec)
		wlr_cursor_warp_absolute(cursor, &event->pointer->base, event->x, event->y);
	wlr_cursor_absolute_to_layout_coords(cursor, &event->pointer->base, event->x, event->y, &lx, &ly);
	dx = lx - cursor->x;
	dy = ly - cursor->y;
	motionnotify(event->time_msec, &event->pointer->base, dx, dy, dx, dy);
}

/* Ends a move/resize/pan grab: the grab cursor must go away */
static void
cursor_after_grab(void)
{
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "default");
	wlr_seat_pointer_notify_clear_focus(seat);
	motionnotify(0, NULL, 0, 0, 0, 0);
}

static void
begin_moveresize(Client *c, const char *mode)
{
	if (!c || !c->mon || client_is_unmanaged(c) || c->isfullscreen)
		return;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	grabc = c;
	if (c->body && mode && !strcmp(mode, "resize")) {
		cursor_mode = CurResize;
		resize_start_w = c->geom.width;
		resize_start_h = c->geom.height;
		resize_cx = cursor->x;
		resize_cy = cursor->y;
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "se-resize");
	} else if (c->body) {
		cursor_mode = CurMove;
		world_drag_begin(c, cursor->x, cursor->y, mono_ms(), mode && !strcmp(mode, "move2"));
		wlr_cursor_set_xcursor(cursor, cursor_mgr, "all-scroll");
	} else {
		grabc = NULL;
	}
}

static void
begin_pan(Monitor *m)
{
	if (!m || (cursor_mode != CurNormal && cursor_mode != CurPressed))
		return;
	world_cam_manual(m);
	m->pan_vx = m->pan_vz = m->pan_vyaw = m->pan_vpitch = 0.0;
	m->pan_last_ms = 0.0;
	pan_mon = m;
	pan_last_x = cursor->x;
	pan_last_y = cursor->y;
	cursor_mode = CurPan;
	wlr_cursor_set_xcursor(cursor, cursor_mgr, "grabbing");
}

static bool
button_region_matches(const CfgButton *b, Client *c, struct wlr_surface *s)
{
	if (b->click == CFG_CLK_CLIENT)
		return c != NULL;
	return c == NULL && s == NULL;
}

/* One place for what a mouse button and a TRAVEL gesture can start */
static void
run_pointer_action(const char *action, const char *sarg, double darg, Client *c)
{
	if (!strcmp(action, "moveresize"))
		begin_moveresize(c, sarg);
	else if (!strcmp(action, "move2"))
		begin_moveresize(c, "move2");
	else if (!strcmp(action, "camerapan") || !strcmp(action, "canvasdrag"))
		begin_pan(c && c->mon ? c->mon : selmon);
	else if (!strcmp(action, "focusfly")) {
		/* clicking a window of another system flies the camera there */
		if (c && c->body && c->mon && follow_target(c->mon, c->body) != c->mon->cam.follow)
			world_fly_to(c->mon, c->body, mono_ms(), true);
	}
	else
		run_action(action, sarg, darg);
}

static void
run_button_action(const CfgButton *b, Client *c)
{
	run_pointer_action(b->action, b->sarg, b->darg, c);
}

static void
grab_release(void)
{
	if (cursor_mode == CurMove && grabc)
		world_drag_end(grabc, mono_ms());
	if (cursor_mode == CurPan && pan_mon) {
		if (cfg.pan_inertia && mono_ms() - pan_mon->pan_last_ms < 90.0 &&
				pan_mon->pan_last_ms > 0.0) {
			pan_mon->pan_coast = true;
			wake_monitor(pan_mon);
		}
	}
	cursor_mode = CurNormal;
	grabc = NULL;
	pan_mon = NULL;
	cursor_after_grab();
}

static void
buttonpress(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_button_event *event = data;
	struct wlr_keyboard *keyboard;
	struct wlr_surface *s = NULL;
	LayerSurface *l = NULL;
	uint32_t mods;
	Client *c = NULL;
	size_t i;

	(void)listener;
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
	switch (event->state) {
	case WL_POINTER_BUTTON_STATE_PRESSED:
		cursor_mode = CurPressed;
		if (xytomon(cursor->x, cursor->y))
			selmon = xytomon(cursor->x, cursor->y);
		if (locked)
			break;
		xytonode(cursor->x, cursor->y, &s, &c, &l, NULL, NULL);
		if (c && (!client_is_unmanaged(c) || client_wants_focus(c)))
			focusclient(c, 1);
		keyboard = wlr_seat_get_keyboard(seat);
		mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;
		for (i = 0; i < cfg.nbuttons; i++) {
			const CfgButton *b = &cfg.buttons[i];

			if (b->scroll == 0 && CLEANMASK(mods) == CLEANMASK(resolve_mods(b->mods)) &&
					event->button == b->button && button_region_matches(b, c, s || l ? s : NULL)) {
				run_button_action(b, c);
				if (cursor_mode == CurMove || cursor_mode == CurResize || cursor_mode == CurPan)
					return;
				break;
			}
		}
		break;
	case WL_POINTER_BUTTON_STATE_RELEASED:
		if (!locked && cursor_mode != CurNormal && cursor_mode != CurPressed) {
			grab_release();
			return;
		}
		cursor_mode = CurNormal;
		break;
	}
	wlr_seat_pointer_notify_button(seat, event->time_msec, event->button, event->state);
}

static void
axisnotify(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_axis_event *event = data;

	(void)listener;
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
	if (event->orientation == WL_POINTER_AXIS_VERTICAL_SCROLL && !locked && event->delta != 0.0) {
		int dir = event->delta > 0 ? 1 : -1;
		struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
		uint32_t mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;
		struct wlr_surface *s = NULL;
		LayerSurface *l = NULL;
		Client *c = NULL;
		size_t i;

		xytonode(cursor->x, cursor->y, &s, &c, &l, NULL, NULL);
		for (i = 0; i < cfg.nbuttons; i++) {
			const CfgButton *b = &cfg.buttons[i];

			if (b->scroll == dir && CLEANMASK(mods) == CLEANMASK(resolve_mods(b->mods)) &&
					button_region_matches(b, c, s || l ? s : NULL)) {
				run_button_action(b, c);
				return;
			}
		}
	}
	wlr_seat_pointer_notify_axis(seat, event->time_msec, event->orientation, event->delta,
		event->delta_discrete, event->source, event->relative_direction);
}

static void
cursorframe(struct wl_listener *listener, void *data)
{
	(void)listener; (void)data;
	wlr_seat_pointer_notify_frame(seat);
}

/* -------------------------------------------------------------- gestures */

/* State of the gesture that is going on */
static bool travel_active;
static bool pinch_consumed;
static int pinch_click;         /* CFG_CLK_CLIENT */
static double pinch_rot_cur, pinch_acc_zoom, pinch_acc_rot;

/* TRAVEL: the row for `fingers` fingers while exactly `mods` are held */
static const CfgGesture *
find_travel(int fingers, uint32_t mods)
{
	size_t i;

	for (i = 0; i < cfg.ngestures; i++) {
		const CfgGesture *g = &cfg.gestures[i];

		if (!strcasecmp(g->kind, "TRAVEL") && g->fingers == fingers &&
				CLEANMASK(mods) == CLEANMASK(resolve_mods(g->mods)))
			return g;
	}
	return NULL;
}

/* TZOOM / TROTATE */
static const CfgGesture *
find_touch(const char *kind, int fingers, int click, const char *dir)
{
	size_t i;

	for (i = 0; i < cfg.ngestures; i++) {
		const CfgGesture *g = &cfg.gestures[i];

		if (!strcasecmp(g->kind, kind) && g->fingers == fingers && g->click == click &&
				!strcasecmp(g->dir, dir))
			return g;
	}
	return NULL;
}

/* Starts what a TRAVEL row says, the way a button press would */
static bool
travel_begin(const CfgGesture *g)
{
	struct wlr_surface *s = NULL;
	LayerSurface *l = NULL;
	Client *c = NULL;
	Monitor *nm;

	if ((nm = xytomon(cursor->x, cursor->y)))
		selmon = nm;
	cursor_mode = CurPressed;
	xytonode(cursor->x, cursor->y, &s, &c, &l, NULL, NULL);
	if (c && (!client_is_unmanaged(c) || client_wants_focus(c)))
		focusclient(c, 1);
	run_pointer_action(g->action, g->sarg, g->darg, c);
	if (cursor_mode == CurMove || cursor_mode == CurResize || cursor_mode == CurPan)
		return true;
	cursor_mode = CurNormal;        /* an ordinary action */
	return true;
}

static void
swipe_begin(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_swipe_begin_event *event = data;
	const CfgGesture *g = NULL;

	(void)listener;
	gesture_dx = gesture_dy = 0.0;
	gesture_fingers = (int)event->fingers;
	travel_active = false;
	if (!locked && selmon && (cursor_mode == CurNormal || cursor_mode == CurPressed)) {
		struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
		uint32_t mods = keyboard ? wlr_keyboard_get_modifiers(keyboard) : 0;

		g = find_travel(gesture_fingers, mods);
	}
	if (g)
		travel_active = travel_begin(g);
	if (!travel_active && pointer_gestures)
		wlr_pointer_gestures_v1_send_swipe_begin(pointer_gestures, seat, event->time_msec,
			event->fingers);
}

static void
swipe_update(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_swipe_update_event *event = data;

	(void)listener;
	gesture_dx += event->dx;
	gesture_dy += event->dy;
	if (travel_active) {
		/* the fingers move the pointer: a drag, with the data of the touchpad */
		if (cursor_mode == CurMove || cursor_mode == CurResize || cursor_mode == CurPan)
			motionnotify(event->time_msec, &event->pointer->base, event->dx, event->dy,
				event->dx, event->dy);
		return;
	}
	if (pointer_gestures)
		wlr_pointer_gestures_v1_send_swipe_update(pointer_gestures, seat, event->time_msec,
			event->dx, event->dy);
}

static void
run_gesture(const char *kind, const char *dir, int fingers)
{
	size_t i;

	for (i = 0; i < cfg.ngestures; i++) {
		const CfgGesture *g = &cfg.gestures[i];

		if (!strcasecmp(g->kind, kind) && !strcasecmp(g->dir, dir) && g->fingers == fingers) {
			run_action(g->action, g->sarg, g->darg);
			return;
		}
	}
}

static void
swipe_end(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_swipe_end_event *event = data;
	double ax = fabs(gesture_dx), ay = fabs(gesture_dy);

	(void)listener;
	if (travel_active) {
		/* the fingers went up: like letting go of the button */
		travel_active = false;
		if (cursor_mode == CurMove || cursor_mode == CurResize || cursor_mode == CurPan)
			grab_release();
		else if (cursor_mode == CurPressed)
			cursor_mode = CurNormal;
		return;
	}
	if (!event->cancelled && MAX(ax, ay) >= cfg.swipe_min_threshold && !locked) {
		const char *dir = ax > ay ? (gesture_dx < 0 ? "left" : "right")
			: (gesture_dy < 0 ? "up" : "down");

		run_gesture("SWIPE", dir, gesture_fingers);
	}
	if (pointer_gestures)
		wlr_pointer_gestures_v1_send_swipe_end(pointer_gestures, seat, event->time_msec,
			event->cancelled);
}

static bool
is_zoom_action(const char *a)
{
	return !strcmp(a, "zoomin") || !strcmp(a, "zoomout");
}

static bool
is_rotate_action(const char *a)
{
	return !strcmp(a, "rotateleft") || !strcmp(a, "rotateright");
}

static void
pinch_begin(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_pinch_begin_event *event = data;
	struct wlr_surface *s = NULL;
	LayerSurface *l = NULL;
	Client *c = NULL;
	size_t i;

	(void)listener;
	pinch_fingers = (int)event->fingers;
	pinch_scale_cur = 1.0;
	pinch_rot_cur = pinch_acc_zoom = pinch_acc_rot = 0.0;
	xytonode(cursor->x, cursor->y, &s, &c, &l, NULL, NULL);
	pinch_click = c ? CFG_CLK_CLIENT : CFG_CLK_ROOT;
	pinch_consumed = false;
	if (!locked && selmon) {
		for (i = 0; i < cfg.ngestures && !pinch_consumed; i++) {
			const CfgGesture *g = &cfg.gestures[i];

			if ((!strcasecmp(g->kind, "TZOOM") || !strcasecmp(g->kind, "TROTATE")) &&
					g->fingers == pinch_fingers && g->click == pinch_click)
				pinch_consumed = true;
		}
	}
	if (!pinch_consumed && pointer_gestures)
		wlr_pointer_gestures_v1_send_pinch_begin(pointer_gestures, seat, event->time_msec,
			event->fingers);
}

/* Camera zoom that follows the fingers */
static void
camera_zoom_by(double factor)
{
	CamState s = selmon->cam.cur;

	s.zoom = clampd(s.zoom * factor, cfg.zoom_min, cfg.zoom_max);
	selmon->cam.cur = s;
	selmon->cam.to = s;
	selmon->cam.tweening = false;
	wake_monitor(selmon);
}

static void
camera_yaw_by(double degrees)
{
	CamState s;

	if (selmon->mode != ModeOrbital)
		return;
	s = selmon->cam.cur;
	s.yaw += DEG2RAD(degrees);
	selmon->cam.cur = s;
	selmon->cam.to = s;
	selmon->cam.tweening = false;
	wake_monitor(selmon);
}

static void
pinch_update(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_pinch_update_event *event = data;

	(void)listener;
	if (pinch_consumed && !locked && selmon) {
		const CfgGesture *g;
		double ratio = (event->scale > 0.0 && pinch_scale_cur > 0.0) ? event->scale / pinch_scale_cur : 1.0;
		double drot = event->rotation - pinch_rot_cur;
		double zstep = log(cfg.zoom_step > 1.0 ? cfg.zoom_step : 1.15);

		if (ratio != 1.0) {
			/* "in": the fingers come together, "out": they spread */
			g = find_touch("TZOOM", pinch_fingers, pinch_click, ratio < 1.0 ? "in" : "out");
			if (g && is_zoom_action(g->action)) {
				double mag = ratio >= 1.0 ? ratio : 1.0 / ratio;

				camera_zoom_by(!strcmp(g->action, "zoomin") ? mag : 1.0 / mag);
			}
			/* any other action runs once per zoom_step of pinching */
			pinch_acc_zoom += log(ratio);
			while (pinch_acc_zoom >= zstep || pinch_acc_zoom <= -zstep) {
				bool out = pinch_acc_zoom > 0.0;

				pinch_acc_zoom += out ? -zstep : zstep;
				g = find_touch("TZOOM", pinch_fingers, pinch_click, out ? "out" : "in");
				if (g && !is_zoom_action(g->action))
					run_action(g->action, g->sarg, g->darg);
			}
		}
		if (drot != 0.0) {
			/* "right": clockwise, "left": counterclockwise */
			g = find_touch("TROTATE", pinch_fingers, pinch_click, drot < 0.0 ? "left" : "right");
			if (g && is_rotate_action(g->action))
				camera_yaw_by(!strcmp(g->action, "rotateright") ? fabs(drot) : -fabs(drot));
			/* any other action runs once per 20 degrees of twisting */
			pinch_acc_rot += drot;
			while (pinch_acc_rot >= 20.0 || pinch_acc_rot <= -20.0) {
				bool right = pinch_acc_rot > 0.0;

				pinch_acc_rot += right ? -20.0 : 20.0;
				g = find_touch("TROTATE", pinch_fingers, pinch_click, right ? "right" : "left");
				if (g && !is_rotate_action(g->action))
					run_action(g->action, g->sarg, g->darg);
			}
		}
	}
	pinch_scale_cur = event->scale;
	pinch_rot_cur = event->rotation;
	if (!pinch_consumed && pointer_gestures)
		wlr_pointer_gestures_v1_send_pinch_update(pointer_gestures, seat, event->time_msec,
			event->dx, event->dy, event->scale, event->rotation);
}

static void
pinch_end(struct wl_listener *listener, void *data)
{
	struct wlr_pointer_pinch_end_event *event = data;

	(void)listener;
	if (!event->cancelled && !locked) {
		if (pinch_scale_cur > 1.05)
			run_gesture("PINCH", "out", pinch_fingers);
		else if (pinch_scale_cur < 0.95)
			run_gesture("PINCH", "in", pinch_fingers);
	}
	if (!pinch_consumed && pointer_gestures)
		wlr_pointer_gestures_v1_send_pinch_end(pointer_gestures, seat, event->time_msec,
			event->cancelled);
	pinch_consumed = false;
}

/* ---------------------------------------------------------------- devices */

static int
libinput_enum(const char *name, int fallback)
{
#define E(n) if (name && !strcmp(name, #n)) return n
	E(LIBINPUT_CONFIG_SCROLL_NO_SCROLL); E(LIBINPUT_CONFIG_SCROLL_2FG);
	E(LIBINPUT_CONFIG_SCROLL_EDGE); E(LIBINPUT_CONFIG_SCROLL_ON_BUTTON_DOWN);
	E(LIBINPUT_CONFIG_CLICK_METHOD_NONE); E(LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS);
	E(LIBINPUT_CONFIG_CLICK_METHOD_CLICKFINGER);
	E(LIBINPUT_CONFIG_SEND_EVENTS_ENABLED); E(LIBINPUT_CONFIG_SEND_EVENTS_DISABLED);
	E(LIBINPUT_CONFIG_SEND_EVENTS_DISABLED_ON_EXTERNAL_MOUSE);
	E(LIBINPUT_CONFIG_ACCEL_PROFILE_NONE); E(LIBINPUT_CONFIG_ACCEL_PROFILE_FLAT);
	E(LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE);
	E(LIBINPUT_CONFIG_TAP_MAP_LRM); E(LIBINPUT_CONFIG_TAP_MAP_LMR);
#undef E
	return fallback;
}

static void
apply_pointer_config(struct wlr_pointer *pointer)
{
	struct libinput_device *device;

	if (!pointer || !wlr_input_device_is_libinput(&pointer->base) ||
			!(device = wlr_libinput_get_device_handle(&pointer->base)))
		return;
	if (libinput_device_config_tap_get_finger_count(device)) {
		libinput_device_config_tap_set_enabled(device, cfg.tap_to_click);
		libinput_device_config_tap_set_drag_enabled(device, cfg.tap_and_drag);
		libinput_device_config_tap_set_drag_lock_enabled(device, cfg.drag_lock);
		libinput_device_config_tap_set_button_map(device,
			libinput_enum(cfg.button_map, LIBINPUT_CONFIG_TAP_MAP_LRM));
	}
	if (libinput_device_config_scroll_has_natural_scroll(device))
		libinput_device_config_scroll_set_natural_scroll_enabled(device, cfg.natural_scrolling);
	if (libinput_device_config_dwt_is_available(device))
		libinput_device_config_dwt_set_enabled(device, cfg.disable_while_typing);
	if (libinput_device_config_left_handed_is_available(device))
		libinput_device_config_left_handed_set(device, cfg.left_handed);
	if (libinput_device_config_middle_emulation_is_available(device))
		libinput_device_config_middle_emulation_set_enabled(device, cfg.middle_button_emulation);
	if (libinput_device_config_scroll_get_methods(device) != LIBINPUT_CONFIG_SCROLL_NO_SCROLL)
		libinput_device_config_scroll_set_method(device,
			libinput_enum(cfg.scroll_method, LIBINPUT_CONFIG_SCROLL_2FG));
	if (libinput_device_config_click_get_methods(device) != LIBINPUT_CONFIG_CLICK_METHOD_NONE)
		libinput_device_config_click_set_method(device,
			libinput_enum(cfg.click_method, LIBINPUT_CONFIG_CLICK_METHOD_BUTTON_AREAS));
	if (libinput_device_config_send_events_get_modes(device))
		libinput_device_config_send_events_set_mode(device,
			libinput_enum(cfg.send_events_mode, LIBINPUT_CONFIG_SEND_EVENTS_ENABLED));
	if (libinput_device_config_accel_is_available(device)) {
		libinput_device_config_accel_set_profile(device,
			libinput_enum(cfg.accel_profile, LIBINPUT_CONFIG_ACCEL_PROFILE_ADAPTIVE));
		libinput_device_config_accel_set_speed(device, clampd(cfg.accel_speed, -1.0, 1.0));
	}
}

static void
reapply_pointer_config(void)
{
	PointerDevice *pd;

	wl_list_for_each(pd, &pointer_devices, link)
		apply_pointer_config(pd->pointer);
}

static void
destroy_pointer_device(struct wl_listener *listener, void *data)
{
	PointerDevice *pd = wl_container_of(listener, pd, destroy);

	(void)data;
	wl_list_remove(&pd->link);
	wl_list_remove(&pd->destroy.link);
	free(pd);
}

static void
createpointer(struct wlr_pointer *pointer)
{
	PointerDevice *pd = ecalloc(1, sizeof(*pd));

	apply_pointer_config(pointer);
	pd->pointer = pointer;
	LISTEN(&pointer->base.events.destroy, &pd->destroy, destroy_pointer_device);
	wl_list_insert(&pointer_devices, &pd->link);
	wlr_cursor_attach_input_device(cursor, &pointer->base);
}

typedef struct {
	struct wlr_tablet_v2_tablet_tool *tool;
	struct wl_listener destroy;
	struct wl_listener set_cursor;
	double tilt_x, tilt_y;
} TabletTool;

static struct wlr_tablet_manager_v2 *tablet_mgr;
static struct wlr_tablet_v2_tablet *tablet_dev;
static struct wlr_tablet_v2_tablet_pad *tablet_pad;
static struct wlr_surface *tablet_surface;
static bool tablet_fake_click;

static void tablet_surface_gone(struct wl_listener *listener, void *data);
static struct wl_listener tablet_surface_destroy_l = {.notify = tablet_surface_gone};

static void
tablet_surface_gone(struct wl_listener *listener, void *data)
{
	(void)listener; (void)data;
	wl_list_remove(&tablet_surface_destroy_l.link);
	tablet_surface = NULL;
}

static void
tablet_set_surface(struct wlr_surface *surface)
{
	if (tablet_surface == surface)
		return;
	if (tablet_surface)
		wl_list_remove(&tablet_surface_destroy_l.link);
	tablet_surface = surface;
	if (surface)
		wl_signal_add(&surface->events.destroy, &tablet_surface_destroy_l);
}

static void
tablet_tool_gone(struct wl_listener *listener, void *data)
{
	TabletTool *t = wl_container_of(listener, t, destroy);

	(void)data;
	wl_list_remove(&t->destroy.link);
	wl_list_remove(&t->set_cursor.link);
	tablet_set_surface(NULL);
	free(t);
}

static void
tablet_tool_set_cursor(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_v2_event_cursor *event = data;

	(void)listener;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	wlr_cursor_set_surface(cursor, event->surface, event->hotspot_x, event->hotspot_y);
}

static TabletTool *
tablet_tool_get(struct wlr_tablet_tool *wt)
{
	TabletTool *t = wt->data;

	if (t)
		return t;
	t = ecalloc(1, sizeof(*t));

	LISTEN(&wt->events.destroy, &t->destroy, tablet_tool_gone);
	t->tool = wlr_tablet_tool_create(tablet_mgr, seat, wt);
	if (!t->tool) {
		wl_list_remove(&t->destroy.link);
		free(t);
		return NULL;
	}
	LISTEN(&t->tool->events.set_cursor, &t->set_cursor, tablet_tool_set_cursor);
	wt->data = t;
	return t;
}

static void
tablet_tool_motion(TabletTool *t, struct wlr_tablet_tool *wt, bool change_x, bool change_y,
		double x, double y, double dx, double dy)
{
	struct wlr_surface *surface = NULL;
	double sx = 0, sy = 0;

	if (!tablet_dev || (!change_x && !change_y))
		return;

	switch (wt->type) {
	case WLR_TABLET_TOOL_TYPE_LENS:
	case WLR_TABLET_TOOL_TYPE_MOUSE:
		wlr_cursor_move(cursor, tablet_dev->wlr_device, dx, dy);
		break;
	default:
		wlr_cursor_warp_absolute(cursor, tablet_dev->wlr_device,
			change_x ? x : NAN, change_y ? y : NAN);
		break;
	}
	motionnotify(0, NULL, 0, 0, 0, 0);

	xytonode(cursor->x, cursor->y, &surface, NULL, NULL, &sx, &sy);
	if (surface && !wlr_surface_accepts_tablet_v2(surface, tablet_dev))
		surface = NULL;

	if (surface != tablet_surface) {
		if (tablet_surface) {
			wlr_tablet_v2_tablet_tool_notify_proximity_out(t->tool);
			if (tablet_pad)
				wlr_tablet_v2_tablet_pad_notify_leave(tablet_pad, tablet_surface);
		}
		if (surface) {
			if (tablet_pad)
				wlr_tablet_v2_tablet_pad_notify_enter(tablet_pad, tablet_dev, surface);
			wlr_tablet_v2_tablet_tool_notify_proximity_in(t->tool, tablet_dev, surface);
		}
		tablet_set_surface(surface);
	}
	if (surface)
		wlr_tablet_v2_tablet_tool_notify_motion(t->tool, sx, sy);
}

static void
tablettoolproximity(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_proximity_event *event = data;
	TabletTool *t = tablet_tool_get(event->tool);

	(void)listener;
	if (!t || !tablet_dev)
		return;
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
	switch (event->state) {
	case WLR_TABLET_TOOL_PROXIMITY_OUT:
		if (tablet_surface) {
			wlr_tablet_v2_tablet_tool_notify_proximity_out(t->tool);
			if (tablet_pad)
				wlr_tablet_v2_tablet_pad_notify_leave(tablet_pad, tablet_surface);
		}
		tablet_set_surface(NULL);
		break;
	case WLR_TABLET_TOOL_PROXIMITY_IN:

		if (selmon)
			wlr_cursor_map_input_to_output(cursor, tablet_dev->wlr_device, selmon->wlr_output);
		tablet_tool_motion(t, event->tool, true, true, event->x, event->y, 0, 0);
		break;
	}
}

static void
tablettoolaxis(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_axis_event *event = data;
	TabletTool *t = tablet_tool_get(event->tool);

	(void)listener;
	if (!t || !tablet_dev)
		return;
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
	tablet_tool_motion(t, event->tool,
		event->updated_axes & WLR_TABLET_TOOL_AXIS_X,
		event->updated_axes & WLR_TABLET_TOOL_AXIS_Y,
		event->x, event->y, event->dx, event->dy);

	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_PRESSURE)
		wlr_tablet_v2_tablet_tool_notify_pressure(t->tool, event->pressure);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_DISTANCE)
		wlr_tablet_v2_tablet_tool_notify_distance(t->tool, event->distance);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_TILT_X)
		t->tilt_x = event->tilt_x;
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_TILT_Y)
		t->tilt_y = event->tilt_y;
	if (event->updated_axes & (WLR_TABLET_TOOL_AXIS_TILT_X | WLR_TABLET_TOOL_AXIS_TILT_Y))
		wlr_tablet_v2_tablet_tool_notify_tilt(t->tool, t->tilt_x, t->tilt_y);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_ROTATION)
		wlr_tablet_v2_tablet_tool_notify_rotation(t->tool, event->rotation);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_SLIDER)
		wlr_tablet_v2_tablet_tool_notify_slider(t->tool, event->slider);
	if (event->updated_axes & WLR_TABLET_TOOL_AXIS_WHEEL)
		wlr_tablet_v2_tablet_tool_notify_wheel(t->tool, event->wheel_delta, 0);
}

static void
tablettoolbutton(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_button_event *event = data;
	TabletTool *t = tablet_tool_get(event->tool);

	(void)listener;
	if (!t)
		return;
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
	wlr_tablet_v2_tablet_tool_notify_button(t->tool, event->button,
		(enum zwp_tablet_pad_v2_button_state)event->state);
}

static void
tablettooltip(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_tool_tip_event *event = data;
	TabletTool *t = tablet_tool_get(event->tool);
	bool down = event->state == WLR_TABLET_TOOL_TIP_DOWN;

	(void)listener;
	if (!t)
		return;
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);

	if (down)
		tablet_fake_click = !tablet_surface;
	if (tablet_fake_click) {

		struct wlr_pointer_button_event fake = {
			.button = BTN_LEFT,
			.state = down ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED,
			.time_msec = event->time_msec,
		};

		if (!down)
			tablet_fake_click = false;
		buttonpress(NULL, &fake);
		return;
	}

	if (!down) {
		wlr_tablet_v2_tablet_tool_notify_up(t->tool);
		return;
	}
	if (!locked) {
		Client *c = NULL;

		xytonode(cursor->x, cursor->y, NULL, &c, NULL, NULL, NULL);
		if (c && (!client_is_unmanaged(c) || client_wants_focus(c)))
			focusclient(c, 1);
	}
	wlr_tablet_v2_tablet_tool_notify_down(t->tool);
	wlr_tablet_tool_v2_start_implicit_grab(t->tool);
}

static struct wl_listener cursor_tablet_proximity = {.notify = tablettoolproximity};
static struct wl_listener cursor_tablet_axis = {.notify = tablettoolaxis};
static struct wl_listener cursor_tablet_button = {.notify = tablettoolbutton};
static struct wl_listener cursor_tablet_tip = {.notify = tablettooltip};

static void
tabletpadbutton(struct wl_listener *listener, void *data)
{
	struct wlr_tablet_pad_button_event *event = data;

	(void)listener;
	if (tablet_pad)
		wlr_tablet_v2_tablet_pad_notify_button(tablet_pad, event->button, event->time_msec,
			(enum zwp_tablet_pad_v2_button_state)event->state);
}

static struct wl_listener tablet_pad_button_l = {.notify = tabletpadbutton};
static struct wl_listener tablet_device_destroy_l;
static struct wl_listener tablet_pad_destroy_l;

static void
destroytablet(struct wl_listener *listener, void *data)
{
	(void)listener; (void)data;
	wl_list_remove(&tablet_device_destroy_l.link);
	tablet_set_surface(NULL);
	tablet_fake_click = false;
	tablet_dev = NULL;
}

static void
destroytabletpad(struct wl_listener *listener, void *data)
{
	(void)listener; (void)data;
	wl_list_remove(&tablet_pad_button_l.link);
	wl_list_remove(&tablet_pad_destroy_l.link);
	tablet_pad = NULL;
}

static void
createtablet(struct wlr_input_device *device)
{
	if (!tablet_mgr || tablet_dev) {
		wlr_log(WLR_INFO, "progressive: only one graphics tablet is supported, ignoring %s",
			device->name);
		return;
	}
	tablet_dev = wlr_tablet_create(tablet_mgr, seat, device);
	if (!tablet_dev)
		return;
	LISTEN(&device->events.destroy, &tablet_device_destroy_l, destroytablet);
	wlr_cursor_attach_input_device(cursor, device);
}

static void
createtabletpad(struct wlr_input_device *device)
{
	struct wlr_tablet_pad *pad = wlr_tablet_pad_from_input_device(device);

	if (!tablet_mgr || tablet_pad)
		return;
	tablet_pad = wlr_tablet_pad_create(tablet_mgr, seat, device);
	if (!tablet_pad)
		return;
	wl_signal_add(&pad->events.button, &tablet_pad_button_l);
	LISTEN(&device->events.destroy, &tablet_pad_destroy_l, destroytabletpad);
}

static void
inputdevice(struct wl_listener *listener, void *data)
{
	struct wlr_input_device *device = data;
	uint32_t caps;

	(void)listener;
	switch (device->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		createkeyboard(wlr_keyboard_from_input_device(device));
		break;
	case WLR_INPUT_DEVICE_POINTER:
		createpointer(wlr_pointer_from_input_device(device));
		break;
	case WLR_INPUT_DEVICE_TABLET:
		createtablet(device);
		break;
	case WLR_INPUT_DEVICE_TABLET_PAD:
		createtabletpad(device);
		break;
	default:
		break;
	}
	caps = WL_SEAT_CAPABILITY_POINTER;
	if (!wl_list_empty(&kb_group->wlr_group->devices))
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
	wlr_seat_set_capabilities(seat, caps);
}

static void
virtualpointer(struct wl_listener *listener, void *data)
{
	struct wlr_virtual_pointer_v1_new_pointer_event *event = data;
	struct wlr_input_device *device = &event->new_pointer->pointer.base;

	(void)listener;
	wlr_cursor_attach_input_device(cursor, device);
	if (event->suggested_output)
		wlr_cursor_map_input_to_output(cursor, device, event->suggested_output);
}

static void
destroydragicon(struct wl_listener *listener, void *data)
{
	(void)data;
	focusclient(focustop(selmon), 1);
	motionnotify(0, NULL, 0, 0, 0, 0);
	wl_list_remove(&listener->link);
	free(listener);
}

static void
startdrag(struct wl_listener *listener, void *data)
{
	struct wlr_drag *drag = data;

	(void)listener;
	if (!drag->icon)
		return;
	drag->icon->data = &wlr_scene_drag_icon_create(drag_icon, drag->icon)->node;
	LISTEN_STATIC(&drag->icon->events.destroy, destroydragicon);
}

static void
requeststartdrag(struct wl_listener *listener, void *data)
{
	struct wlr_seat_request_start_drag_event *event = data;

	(void)listener;
	if (wlr_seat_validate_pointer_grab_serial(seat, event->origin, event->serial))
		wlr_seat_start_pointer_drag(seat, event->drag, event->serial);
	else
		wlr_data_source_destroy(event->drag->source);
}

static void
setcursor(struct wl_listener *listener, void *data)
{
	struct wlr_seat_pointer_request_set_cursor_event *event = data;

	(void)listener;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	if (event->seat_client == seat->pointer_state.focused_client)
		wlr_cursor_set_surface(cursor, event->surface, event->hotspot_x, event->hotspot_y);
}

static void
setcursorshape(struct wl_listener *listener, void *data)
{
	struct wlr_cursor_shape_manager_v1_request_set_shape_event *event = data;

	(void)listener;
	if (cursor_mode != CurNormal && cursor_mode != CurPressed)
		return;
	if (event->seat_client == seat->pointer_state.focused_client)
		wlr_cursor_set_xcursor(cursor, cursor_mgr, wlr_cursor_shape_v1_name(event->shape));
}

#endif
