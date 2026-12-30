/* Monitors: creation, output rules, output management, frame loop */
#ifndef PROGRESSIVE_OUTPUT_MONITOR_H
#define PROGRESSIVE_OUTPUT_MONITOR_H

static enum wl_output_transform
transform_from_name(const char *s)
{
#define T(n) if (s && !strcmp(s, "WL_OUTPUT_TRANSFORM_" #n)) return WL_OUTPUT_TRANSFORM_##n
	T(NORMAL); T(90); T(180); T(270); T(FLIPPED); T(FLIPPED_90); T(FLIPPED_180); T(FLIPPED_270);
#undef T
	return WL_OUTPUT_TRANSFORM_NORMAL;
}

static const CfgMonRule *
find_monrule(const char *name)
{
	size_t i;

	for (i = 0; i < cfg.nmonrules; i++)
		if (!cfg.monrules[i].name || strstr(name, cfg.monrules[i].name))
			return &cfg.monrules[i];
	return NULL;
}

static void
closemon(Monitor *m)
{
	Client *c;
	int i = 0, nmons = wl_list_length(&mons);

	if (!nmons) {
		selmon = NULL;
	} else if (m == selmon) {
		do
			selmon = wl_container_of(mons.next, selmon, link);
		while (!selmon->wlr_output->enabled && i++ < nmons);
		if (!selmon->wlr_output->enabled)
			selmon = NULL;
	}
	wl_list_for_each(c, &clients, link) {
		if (c->mon != m)
			continue;
		world_detach_client(c);
		c->mon = (selmon && selmon != m && selmon->wlr_output->enabled) ? selmon : NULL;
		if (c->mon)
			c->tag = c->mon->tag;
		if (c->mon && !c->isfloat && c->scene && !c->isfullscreen)
			world_attach_client(c, mono_ms());
	}
	focusclient(focustop(selmon), 1);
}

static void
cleanupmon(struct wl_listener *listener, void *data)
{
	Monitor *m = wl_container_of(listener, m, destroy);
	LayerSurface *l, *tmp;
	Ring *r, *rtmp;
	Shock *s, *stmp;
	FadeClient *f, *ftmp;
	size_t i;

	(void)data;
	for (i = 0; i < LENGTH(m->layers); i++)
		wl_list_for_each_safe(l, tmp, &m->layers[i], link)
			wlr_layer_surface_v1_destroy(l->layer_surface);
	wl_list_remove(&m->destroy.link);
	wl_list_remove(&m->frame.link);
	wl_list_remove(&m->link);
	wl_list_remove(&m->request_state.link);
	if (m->lock_surface)
		destroylocksurface(&m->destroy_lock_surface, NULL);
	m->wlr_output->data = NULL;
	wlr_output_layout_remove(output_layout, m->wlr_output);
	wlr_scene_output_destroy(m->scene_output);

	if (pan_mon == m)
		pan_mon = NULL;
	closemon(m);
	wl_list_for_each_safe(f, ftmp, &fades, link) {
		if (f->mon != m)
			continue;
		wlr_scene_node_destroy(&f->tree->node);
		wl_list_remove(&f->link);
		free(f);
	}
	wl_list_for_each_safe(r, rtmp, &m->rings, link)
		ring_destroy(r);
	wl_list_for_each_safe(r, rtmp, &m->rings_out, link)
		ring_destroy(r);
	wl_list_for_each_safe(s, stmp, &m->shocks, link) {
		wlr_scene_node_destroy(&s->ring->node);
		wlr_scene_node_destroy(&s->echo->node);
		wl_list_remove(&s->link);
		free(s);
	}
	for (i = 0; i < (size_t)m->nstars; i++)
		if (m->stars[i].rect)
			wlr_scene_node_destroy(&m->stars[i].rect->node);
	free(m->stars);
	if (m->space_tree)
		wlr_scene_node_destroy(&m->space_tree->node);
	if (m->out_tree)
		wlr_scene_node_destroy(&m->out_tree->node);
	wallpaper_mon_destroy(m);
	if (m->star_tree)
		wlr_scene_node_destroy(&m->star_tree->node);
	ext_workspace_cleanupmon(m);
	monitor_tags_free(m);
	wlr_scene_node_destroy(&m->fullscreen_bg->node);
	free(m);
}

static void
requestmonstate(struct wl_listener *listener, void *data)
{
	struct wlr_output_event_request_state *event = data;

	(void)listener;
	wlr_output_commit_state(event->output, event->state);
	updatemons(NULL, NULL);
}

static void
rendermon(struct wl_listener *listener, void *data)
{
	Monitor *m = wl_container_of(listener, m, frame);
	struct timespec ts;
	double now = mono_ms(), dt;
	bool more;

	(void)data;
	dt = m->last_ms > 0.0 ? (now - m->last_ms) / 1000.0 : 1.0 / 60.0;
	dt = clampd(dt, 0.0, 0.1);
	m->last_ms = now;

	/* a fullscreen window hides the orbital world: do not simulate or repaint it */
	more = world_covered(m) ? false : world_frame(m, now, dt);
	fades_frame(m, now, &more);

	wlr_scene_output_commit(m->scene_output, NULL);
	clock_gettime(CLOCK_MONOTONIC, &ts);
	wlr_scene_output_send_frame_done(m->scene_output, &ts);
	m->animating = more;
	if (more)
		wlr_output_schedule_frame(m->wlr_output);
	else
		m->last_ms = 0.0;
}

static void
createmon(struct wl_listener *listener, void *data)
{
	struct wlr_output *wlr_output = data;
	const CfgMonRule *r;
	struct wlr_output_state state;
	struct wlr_output_mode *mode;
	Monitor *m;
	int px = -1, py = -1;

	(void)listener;
	if (!wlr_output_init_render(wlr_output, alloc, drw))
		return;
	m = wlr_output->data = ecalloc(1, sizeof(*m));
	m->wlr_output = wlr_output;
	wl_list_init(&m->rings);
	wl_list_init(&m->rings_out);
	wl_list_init(&m->shocks);
	for (size_t i = 0; i < LENGTH(m->layers); i++)
		wl_list_init(&m->layers[i]);

	wlr_output_state_init(&state);
	if ((r = find_monrule(wlr_output->name))) {
		px = r->x;
		py = r->y;
		wlr_output_state_set_scale(&state, (float)r->scale);
		wlr_output_state_set_transform(&state, transform_from_name(r->transform));
	}
	if ((mode = wlr_output_preferred_mode(wlr_output)))
		wlr_output_state_set_mode(&state, mode);

	LISTEN(&wlr_output->events.frame, &m->frame, rendermon);
	LISTEN(&wlr_output->events.destroy, &m->destroy, cleanupmon);
	LISTEN(&wlr_output->events.request_state, &m->request_state, requestmonstate);
	wlr_output_state_set_enabled(&state, 1);
	wlr_output_commit_state(wlr_output, &state);
	wlr_output_state_finish(&state);
	wl_list_insert(&mons, &m->link);

	m->fullscreen_bg = wlr_scene_rect_create(layers[LyrFS], 0, 0, cfg.fullscreen_bg);
	wlr_scene_node_set_enabled(&m->fullscreen_bg->node, 0);
	if (cfg.blur) {
		m->blur_layer = wlr_scene_optimized_blur_create(&scene->tree, 0, 0);
		wlr_scene_node_reparent(&m->blur_layer->node, layers[LyrBlur]);
		wlr_scene_node_set_enabled(&m->blur_layer->node, 1);
	}
	m->star_tree = wlr_scene_tree_create(layers[LyrBg]);      /* below the wallpaper */
	wallpaper_mon_init(m);
	m->space_tree = wlr_scene_tree_create(layers[LyrSpace]);  /* orbits: above the wallpaper */
	m->out_tree = wlr_scene_tree_create(layers[LyrSpace]);    /* orbits of a tag that is leaving */

	monitor_tags_init(m);
	m->orbits_visible = true;
	ext_workspace_createmon(m);

	m->scene_output = wlr_scene_output_create(scene, wlr_output);
	if (px == -1 && py == -1)
		wlr_output_layout_add_auto(output_layout, wlr_output);
	else
		wlr_output_layout_add(output_layout, wlr_output, px, py);
	m->monrule_auto_position = (px == -1 && py == -1);
	stars_rebuild(m);
}

static void
outputmgrapplyortest(struct wlr_output_configuration_v1 *config, int test)
{
	struct wlr_output_configuration_head_v1 *config_head;
	int ok = 1;

	wl_list_for_each(config_head, &config->heads, link) {
		struct wlr_output *wlr_output = config_head->state.output;
		Monitor *m = wlr_output->data;
		struct wlr_output_state state;

		if (!m)
			continue;
		m->asleep = 0;
		wlr_output_state_init(&state);
		wlr_output_state_set_enabled(&state, config_head->state.enabled);
		if (config_head->state.enabled) {
			if (config_head->state.mode)
				wlr_output_state_set_mode(&state, config_head->state.mode);
			else
				wlr_output_state_set_custom_mode(&state, config_head->state.custom_mode.width,
					config_head->state.custom_mode.height, config_head->state.custom_mode.refresh);
			wlr_output_state_set_transform(&state, config_head->state.transform);
			wlr_output_state_set_scale(&state, config_head->state.scale);
			wlr_output_state_set_adaptive_sync_enabled(&state, config_head->state.adaptive_sync_enabled);
		}
		ok &= test ? wlr_output_test_state(wlr_output, &state)
			: wlr_output_commit_state(wlr_output, &state);
		if (!test && wlr_output->enabled && (m->m.x != config_head->state.x ||
				m->m.y != config_head->state.y))
			wlr_output_layout_add(output_layout, wlr_output, config_head->state.x,
				config_head->state.y);
		wlr_output_state_finish(&state);
	}
	if (ok)
		wlr_output_configuration_v1_send_succeeded(config);
	else
		wlr_output_configuration_v1_send_failed(config);
	wlr_output_configuration_v1_destroy(config);
	updatemons(NULL, NULL);
}

static void
outputmgrapply(struct wl_listener *listener, void *data)
{
	(void)listener;
	outputmgrapplyortest(data, 0);
}

static void
outputmgrtest(struct wl_listener *listener, void *data)
{
	(void)listener;
	outputmgrapplyortest(data, 1);
}

static void
powermgrsetmode(struct wl_listener *listener, void *data)
{
	struct wlr_output_power_v1_set_mode_event *event = data;
	struct wlr_output_state state = {0};
	Monitor *m = event->output->data;

	(void)listener;
	if (!m)
		return;
	m->gamma_lut_changed = 1;
	wlr_output_state_set_enabled(&state, event->mode);
	wlr_output_commit_state(m->wlr_output, &state);
	m->asleep = !event->mode;
	updatemons(NULL, NULL);
}

static void
updatemons(struct wl_listener *listener, void *data)
{
	struct wlr_output_configuration_v1 *config = wlr_output_configuration_v1_create();
	struct wlr_output_configuration_head_v1 *config_head;
	Client *c;
	Monitor *m;

	(void)listener; (void)data;
	wl_list_for_each(m, &mons, link) {
		if (m->wlr_output->enabled || m->asleep)
			continue;
		config_head = wlr_output_configuration_head_v1_create(config, m->wlr_output);
		config_head->state.enabled = 0;
		wlr_output_layout_remove(output_layout, m->wlr_output);
		closemon(m);
		m->m = m->w = (struct wlr_box){0};
	}
	wl_list_for_each(m, &mons, link)
		if (m->wlr_output->enabled && !wlr_output_layout_get(output_layout, m->wlr_output))
			wlr_output_layout_add_auto(output_layout, m->wlr_output);

	wlr_output_layout_get_box(output_layout, NULL, &sgeom);
	wlr_scene_node_set_position(&root_bg->node, sgeom.x, sgeom.y);
	wlr_scene_rect_set_size(root_bg, sgeom.width, sgeom.height);
	wlr_scene_node_set_position(&locked_bg->node, sgeom.x, sgeom.y);
	wlr_scene_rect_set_size(locked_bg, sgeom.width, sgeom.height);

	wl_list_for_each(m, &mons, link) {
		if (!m->wlr_output->enabled)
			continue;
		config_head = wlr_output_configuration_head_v1_create(config, m->wlr_output);
		wlr_output_layout_get_box(output_layout, m->wlr_output, &m->m);
		m->w = m->m;
		wlr_scene_output_set_position(m->scene_output, m->m.x, m->m.y);
		wlr_scene_node_set_position(&m->fullscreen_bg->node, m->m.x, m->m.y);
		wlr_scene_rect_set_size(m->fullscreen_bg, m->m.width, m->m.height);
		wlr_scene_node_set_position(&m->space_tree->node, m->m.x, m->m.y);
		wlr_scene_node_set_position(&m->star_tree->node, m->m.x, m->m.y);
		if (m->wp_tree)
			wlr_scene_node_set_position(&m->wp_tree->node, m->m.x, m->m.y);
		if (m->out_tree)
			wlr_scene_node_set_position(&m->out_tree->node, m->m.x, m->m.y);
		m->wp_key[0] = 1e30;
		if (m->blur_layer) {
			wlr_scene_node_set_position(&m->blur_layer->node, m->m.x, m->m.y);
			wlr_scene_optimized_blur_set_size(m->blur_layer, m->m.width, m->m.height);
			wlr_scene_optimized_blur_mark_dirty(m->blur_layer);
		}
		if (m->lock_surface) {
			struct wlr_scene_tree *scene_tree = m->lock_surface->surface->data;

			wlr_scene_node_set_position(&scene_tree->node, m->m.x, m->m.y);
			wlr_session_lock_surface_v1_configure(m->lock_surface, m->m.width, m->m.height);
		}
		arrangelayers(m);
		arrange(m);
		if ((c = focustop(m)) && c->isfullscreen) {
			c->geom = m->m;
			client_set_size(c, m->m.width, m->m.height);
			wlr_scene_node_set_position(&c->scene->node, m->m.x, m->m.y);
		}
		m->gamma_lut_changed = 1;
		config_head->state.x = m->m.x;
		config_head->state.y = m->m.y;
		if (!selmon)
			selmon = m;
		ipc_event_monitor(m);
	}
	if (selmon && selmon->wlr_output->enabled) {
		wl_list_for_each(c, &clients, link) {
			if (!c->mon && client_surface(c)->mapped) {
				c->mon = selmon;
				c->tag = selmon->tag;
				if (!c->isfloat)
					world_attach_client(c, mono_ms());
			}
		}
		focusclient(focustop(selmon), 1);
		if (selmon->lock_surface) {
			client_notify_enter(selmon->lock_surface->surface, wlr_seat_get_keyboard(seat));
			client_activate_surface(selmon->lock_surface->surface, 1);
		}
	}
	wlr_cursor_move(cursor, NULL, 0, 0);
	wlr_output_manager_v1_set_configuration(output_mgr, config);
	wake_all();
}

static void
reapply_monrules(void)
{
	Monitor *m;
	Client *c;
	bool changed = false;

	wl_list_for_each(m, &mons, link) {
		const CfgMonRule *r = find_monrule(m->wlr_output->name);
		enum wl_output_transform tr;
		struct wlr_output_state state;

		if (!r || !m->wlr_output->enabled)
			continue;
		tr = transform_from_name(r->transform);
		if (fabs(m->wlr_output->scale - r->scale) > 1e-4 || m->wlr_output->transform != tr) {
			wlr_output_state_init(&state);
			wlr_output_state_set_scale(&state, (float)r->scale);
			wlr_output_state_set_transform(&state, tr);
			if (wlr_output_commit_state(m->wlr_output, &state))
				changed = true;
			wlr_output_state_finish(&state);
		}
		if (r->x != -1 || r->y != -1) {
			if (m->m.x != r->x || m->m.y != r->y) {
				wlr_output_layout_add(output_layout, m->wlr_output, r->x, r->y);
				changed = true;
			}
		}
	}
	if (!changed)
		return;
	wl_list_for_each(c, &clients, link)
		if (c->mon && client_surface(c) && client_surface(c)->mapped)
			client_set_scale(client_surface(c), c->mon->wlr_output->scale);
	updatemons(NULL, NULL);
}

static Monitor *
dirtomon(enum wlr_direction dir)
{
	struct wlr_output *next;

	if (!selmon || !wlr_output_layout_get(output_layout, selmon->wlr_output))
		return selmon;
	if ((next = wlr_output_layout_adjacent_output(output_layout, dir, selmon->wlr_output,
			selmon->m.x, selmon->m.y)))
		return next->data;
	if ((next = wlr_output_layout_farthest_output(output_layout,
			dir ^ (WLR_DIRECTION_LEFT | WLR_DIRECTION_RIGHT), selmon->wlr_output,
			selmon->m.x, selmon->m.y)))
		return next->data;
	return selmon;
}

#endif
