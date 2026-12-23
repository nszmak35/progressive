/* XWayland client handling */
#ifndef PROGRESSIVE_XWAYLAND_H
#define PROGRESSIVE_XWAYLAND_H

#ifdef XWAYLAND
static void
activatex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, activate);

	(void)data;
	if (!client_is_unmanaged(c))
		wlr_xwayland_surface_activate(c->surface.xwayland, 1);
}

static void
associatex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, associate);

	(void)data;
	LISTEN(&client_surface(c)->events.map, &c->map, mapnotify);
	LISTEN(&client_surface(c)->events.unmap, &c->unmap, unmapnotify);
}

static void
configurex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, configure);
	struct wlr_xwayland_surface_configure_event *event = data;
	struct wlr_xwayland_surface *xs = c->surface.xwayland;

	if (!client_surface(c) || !client_surface(c)->mapped || !c->mon) {
		wlr_xwayland_surface_configure(xs, event->x, event->y, event->width, event->height);
		return;
	}
	if (client_is_unmanaged(c)) {
		if (!c->ref)
			wlr_scene_node_set_position(&c->scene->node, event->x, event->y);
		wlr_xwayland_surface_configure(xs, event->x, event->y, event->width, event->height);
		if (c->ref && c->ref->mon)
			wake_monitor(c->ref->mon);
		return;
	}
	if (!c->isfullscreen && event->width > 0 && event->height > 0) {
		c->geom.width = event->width + 2 * (int)c->bw;
		c->geom.height = event->height + 2 * (int)c->bw;
		if (c->body)
			uni_set_size(client_uni(c), c->body, c->geom.width, c->geom.height);
		c->k_dirty = true;
		wake_monitor(c->mon);
	}
	wlr_xwayland_surface_configure(xs, c->geom.x + c->bw, c->geom.y + c->bw,
		MAX(1, c->geom.width - 2 * (int)c->bw), MAX(1, c->geom.height - 2 * (int)c->bw));
}

static void
createnotifyx11(struct wl_listener *listener, void *data)
{
	struct wlr_xwayland_surface *xsurface = data;
	Client *c;

	(void)listener;
	c = xsurface->data = ecalloc(1, sizeof(*c));
	c->surface.xwayland = xsurface;
	c->type = X11;
	c->bw = cfg.borderpx;
	c->id = ++client_serial;
	LISTEN(&xsurface->events.associate, &c->associate, associatex11);
	LISTEN(&xsurface->events.destroy, &c->destroy, destroynotify);
	LISTEN(&xsurface->events.dissociate, &c->dissociate, dissociatex11);
	LISTEN(&xsurface->events.request_activate, &c->activate, activatex11);
	LISTEN(&xsurface->events.request_minimize, &c->minimize, minimizenotify);
	LISTEN(&xsurface->events.request_configure, &c->configure, configurex11);
	LISTEN(&xsurface->events.request_fullscreen, &c->fullscreen, fullscreennotify);
	LISTEN(&xsurface->events.set_hints, &c->set_hints, sethints);
	LISTEN(&xsurface->events.set_title, &c->set_title, updatetitle);
}

static void
dissociatex11(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, dissociate);

	(void)data;
	wl_list_remove(&c->map.link);
	wl_list_remove(&c->unmap.link);
}

static void
minimizenotify(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, minimize);
	struct wlr_xwayland_surface *xsurface = c->surface.xwayland;
	struct wlr_xwayland_minimize_event *e = data;
	int focused;

	if (xsurface->surface == NULL || !xsurface->surface->mapped)
		return;
	focused = seat->keyboard_state.focused_surface == xsurface->surface;
	wlr_xwayland_surface_set_minimized(xsurface, !focused && e->minimize);
}

static void
sethints(struct wl_listener *listener, void *data)
{
	Client *c = wl_container_of(listener, c, set_hints);
	struct wlr_surface *surface = client_surface(c);

	(void)data;
	if (c == focustop(selmon) || !c->surface.xwayland->hints)
		return;
	c->isurgent = xcb_icccm_wm_hints_get_urgency(c->surface.xwayland->hints);
	if (c->isurgent && surface && surface->mapped) {
		c->focus_state = BorderUrgent;
		decor_colors(c);
	}
}

static void
xwayland_set_cursor(void)
{
	struct wlr_xcursor *xcursor;

	wlr_xcursor_manager_load(cursor_mgr, 1);
	if ((xcursor = wlr_xcursor_manager_get_xcursor(cursor_mgr, "default", 1)))
		wlr_xwayland_set_cursor(xwayland,
			wlr_xcursor_image_get_buffer(xcursor->images[0]),
			xcursor->images[0]->hotspot_x, xcursor->images[0]->hotspot_y);
}

static void
xwaylandready(struct wl_listener *listener, void *data)
{
	(void)listener; (void)data;
	wlr_xwayland_set_seat(xwayland, seat);
	xwayland_set_cursor();
	setenv("DISPLAY", xwayland->display_name, 1);
}
#endif

#endif
