#ifndef PROGRESSIVE_ORBITAL_SCALE_H
#define PROGRESSIVE_ORBITAL_SCALE_H

static bool
pg_surface_root_offset(struct wlr_surface *surface,
	struct wlr_surface *root, int *ox, int *oy)
{
	struct wlr_subsurface *sub;
	int x = 0, y = 0, depth = 0;

	if (!surface || !root || !ox || !oy)
		return false;
	while (surface != root) {
		sub = wlr_subsurface_try_from_wlr_surface(surface);
		if (!sub || !sub->parent || ++depth > 64)
			return false;
		x += sub->current.x;
		y += sub->current.y;
		surface = sub->parent;
	}
	*ox = x;
	*oy = y;
	return true;
}

static bool
pg_node_offset_below(struct wlr_scene_node *node,
	struct wlr_scene_node *top, int *x, int *y)
{
	struct wlr_scene_tree *p;
	int sx = 0, sy = 0, depth = 0;

	if (!node || !top || !x || !y)
		return false;
	p = node->parent;
	while (p && &p->node != top) {
		sx += p->node.x;
		sy += p->node.y;
		if (++depth > 256)
			return false;
		p = p->node.parent;
	}
	if (!p)
		return false;
	*x = sx;
	*y = sy;
	return true;
}

static bool
pg_buffer_point_accepts_input(struct wlr_scene_buffer *buffer,
	double *sx, double *sy)
{
	struct wlr_scene_surface *ss;
	struct wlr_surface *surface;
	struct wlr_fbox full, cur;
	double lx, ly, tx, ty;

	if (!buffer || !sx || !sy ||
		!(ss = wlr_scene_surface_try_from_buffer(buffer)) ||
		!(surface = ss->surface))
		return false;

	lx = *sx;
	ly = *sy;
	if (buffer->dst_width > 0 && buffer->dst_height > 0 &&
		surface->current.width > 0 && surface->current.height > 0) {
		tx = lx / (double)buffer->dst_width;
		ty = ly / (double)buffer->dst_height;
		cur = buffer->src_box;
		if (buffer->transform == WL_OUTPUT_TRANSFORM_NORMAL &&
			!wlr_fbox_empty(&cur)) {
			wlr_surface_get_buffer_source_box(surface, &full);
			if (wlr_fbox_empty(&full) && buffer->buffer)
				full = (struct wlr_fbox){ 0, 0,
					buffer->buffer->width, buffer->buffer->height };
			if (!wlr_fbox_empty(&full)) {
				tx = (cur.x + tx * cur.width - full.x) / full.width;
				ty = (cur.y + ty * cur.height - full.y) / full.height;
			}
		}
		lx = tx * surface->current.width;
		ly = ty * surface->current.height;
	}
	return wlr_surface_point_accepts_input(surface, lx, ly);
}

static void
pg_canvas_buffer_apply(struct wlr_scene_buffer *buffer, int sx, int sy, void *data)
{
	PgScaleData *d = data;
	Client *c;
	struct wlr_scene_surface *ss;
	struct wlr_surface *surface;
	struct wlr_box R, I;
	struct wlr_fbox src, nsrc;
	int ox = 0, oy = 0, px = 0, py = 0;
	int x0, y0, x1, y1, dw, dh;
	double kx, ky, fl = 0.0, fr = 0.0;
	bool gone = false, cutting;

	(void)sx;
	(void)sy;
	if (!buffer || !d || !(c = d->client) || !c->scene_surface ||
		!(ss = wlr_scene_surface_try_from_buffer(buffer)))
		return;

	surface = ss->surface;
	if (!surface || surface->current.width <= 0 || surface->current.height <= 0)
		return;

	if (wlr_xdg_popup_try_from_wlr_surface(surface) != NULL)
		return;

	if (wlr_surface_get_root_surface(surface) != client_surface(c))
		return;

	if (!pg_surface_root_offset(surface, client_surface(c), &ox, &oy) ||
		!pg_node_offset_below(&buffer->node, &c->scene_surface->node, &px, &py))
		return;

	cutting = (c->cut_l > 0 || c->cut_r > 0) && buffer->transform == WL_OUTPUT_TRANSFORM_NORMAL;
	R = (struct wlr_box){ ox, oy, surface->current.width, surface->current.height };
	if (wlr_box_intersection(&I, &R, &d->clip)) {
		x0 = (int)lround((double)(I.x - d->clip.x) * d->scale_x);
		y0 = (int)lround((double)(I.y - d->clip.y) * d->scale_y);
		x1 = (int)lround((double)(I.x + I.width - d->clip.x) * d->scale_x);
		y1 = (int)lround((double)(I.y + I.height - d->clip.y) * d->scale_y);
		dw = MAX(1, x1 - x0);
		dh = MAX(1, y1 - y0);

		if (cutting) {
			/* a tag slide cuts what sticks out of the screen */
			int bz = (int)lround((double)c->bw * d->zoom);
			int vwin = MAX(1, (int)lround((double)c->geom.width * d->zoom));
			int cx0 = MAX(x0, c->cut_l - bz), cx1 = MIN(x0 + dw, vwin - c->cut_r - bz);

			if (cx1 <= cx0) {
				gone = true;
			} else {
				fl = (double)(cx0 - x0) / (double)dw;
				fr = (double)(x0 + dw - cx1) / (double)dw;
				x0 = cx0;
				dw = cx1 - cx0;
			}
		}
		if (!gone && buffer->transform == WL_OUTPUT_TRANSFORM_NORMAL) {
			wlr_surface_get_buffer_source_box(surface, &src);
			if ((src.width <= 0 || src.height <= 0) && buffer->buffer)
				src = (struct wlr_fbox){ 0, 0,
					buffer->buffer->width, buffer->buffer->height };
			if (src.width > 0 && src.height > 0) {
				kx = src.width / (double)R.width;
				ky = src.height / (double)R.height;
				nsrc = (struct wlr_fbox){
					src.x + (I.x - R.x) * kx, src.y + (I.y - R.y) * ky,
					I.width * kx, I.height * ky };
				if (fl > 0.0 || fr > 0.0) {
					nsrc.x += fl * nsrc.width;
					nsrc.width *= 1.0 - fl - fr;
				}
				if (nsrc.x != buffer->src_box.x || nsrc.y != buffer->src_box.y ||
						nsrc.width != buffer->src_box.width ||
						nsrc.height != buffer->src_box.height)
					wlr_scene_buffer_set_source_box(buffer, &nsrc);
			}
		}
	} else {
		gone = true;
	}
	if (gone) {
		x0 = y0 = -1;
		dw = dh = 1;
	}

	{
		int nx = x0 - px, ny = y0 - py;

		if (buffer->node.x != nx || buffer->node.y != ny)
			wlr_scene_node_set_position(&buffer->node, nx, ny);
	}
	if (buffer->dst_width != dw || buffer->dst_height != dh)
		wlr_scene_buffer_set_dest_size(buffer, dw, dh);
	buffer->point_accepts_input = pg_buffer_point_accepts_input;

	{
		int rad = (c->isfullscreen || client_is_unmanaged(c) || cfg.scenefx_corner_radius <= 0 ||
			c->cut_l > 0 || c->cut_r > 0) ? 0 :
			MAX(0, (int)lround((double)cfg.scenefx_corner_radius * d->zoom));
		struct fx_corner_radii corners = corner_radii_all(rad);

		if (memcmp(&corners, &buffer->corners, sizeof(corners)) != 0)
			wlr_scene_buffer_set_corner_radius(buffer, rad);
	}
}

/* ---- popups (menus, tooltips, completion lists) follow the scale of their window ---- */
#define PG_POPUP_SLOTS 64
#define PG_POPUP_DEPTH 8
typedef struct {
	struct wlr_scene_tree *tree;
	int ux, uy;
	int wx, wy;
	bool applied;
	bool scaled;
} PgPopupSlot;

typedef struct {
	struct wlr_xdg_popup *popup;
	struct wlr_scene_tree *tree;
	double scale_x;
	double scale_y;
} PgPopupBufferData;

static PgPopupSlot pg_popup_slots[PG_POPUP_SLOTS];
static unsigned int pg_popup_next;

static PgPopupSlot *
pg_popup_slot(struct wlr_scene_tree *tree)
{
	PgPopupSlot *slot;
	unsigned int i;

	for (i = 0; i < PG_POPUP_SLOTS; i++)
		if (pg_popup_slots[i].tree == tree)
			return &pg_popup_slots[i];

	slot = &pg_popup_slots[pg_popup_next++ % PG_POPUP_SLOTS];
	memset(slot, 0, sizeof(*slot));
	slot->tree = tree;
	return slot;
}

static void
pg_popup_buffer_apply(struct wlr_scene_buffer *buffer, int sx, int sy, void *data)
{
	PgPopupBufferData *d = data;
	struct wlr_scene_surface *ss;
	struct wlr_surface *surface, *root;
	struct wlr_box geo;
	int ox = 0, oy = 0, px = 0, py = 0;
	int x0, y0, x1, y1;

	(void)sx;
	(void)sy;
	if (!buffer || !d || !d->popup || !d->popup->base || !d->tree ||
		!(ss = wlr_scene_surface_try_from_buffer(buffer)))
		return;

	surface = ss->surface;
	root = d->popup->base->surface;
	if (!surface || !root || surface->current.width <= 0 ||
		surface->current.height <= 0)
		return;
	if (wlr_surface_get_root_surface(surface) != root)
		return;
	if (!pg_surface_root_offset(surface, root, &ox, &oy) ||
		!pg_node_offset_below(&buffer->node, &d->tree->node, &px, &py))
		return;

	geo = d->popup->base->geometry;
	ox -= geo.x;
	oy -= geo.y;
	x0 = (int)lround((double)ox * d->scale_x);
	y0 = (int)lround((double)oy * d->scale_y);
	x1 = (int)lround((double)(ox + surface->current.width) * d->scale_x);
	y1 = (int)lround((double)(oy + surface->current.height) * d->scale_y);

	wlr_scene_node_set_position(&buffer->node, x0 - px, y0 - py);
	wlr_scene_buffer_set_dest_size(buffer, MAX(1, x1 - x0), MAX(1, y1 - y0));
	buffer->point_accepts_input = pg_buffer_point_accepts_input;
}

static void
pg_popup_apply(struct wlr_xdg_popup *popup, struct wlr_scene_tree *parent,
	double scale_x, double scale_y, int shift_x, int shift_y, int depth)
{
	struct wlr_xdg_popup *child;
	struct wlr_scene_tree *tree;
	PgPopupSlot *slot;
	PgPopupBufferData bd;
	bool unit;
	int nx, ny;

	if (!popup || !popup->base || !popup->base->surface || depth > PG_POPUP_DEPTH)
		return;
	tree = popup->base->surface->data;
	if (!tree || tree->node.parent != parent)
		return;

	slot = pg_popup_slot(tree);
	if (!slot->applied || tree->node.x != slot->wx || tree->node.y != slot->wy) {
		slot->ux = tree->node.x;
		slot->uy = tree->node.y;
	}
	nx = (int)lround(slot->ux * scale_x) + shift_x;
	ny = (int)lround(slot->uy * scale_y) + shift_y;
	wlr_scene_node_set_position(&tree->node, nx, ny);
	slot->wx = nx;
	slot->wy = ny;
	slot->applied = true;

	unit = fabs(scale_x - 1.0) < 1e-6 && fabs(scale_y - 1.0) < 1e-6;
	if (!unit || slot->scaled) {
		bd.popup = popup;
		bd.tree = tree;
		bd.scale_x = scale_x;
		bd.scale_y = scale_y;
		wlr_scene_node_for_each_buffer(&tree->node, pg_popup_buffer_apply, &bd);
		slot->scaled = !unit;
	}

	wl_list_for_each(child, &popup->base->popups, link)
		pg_popup_apply(child, tree, scale_x, scale_y, 0, 0, depth + 1);
}

static void
pg_canvas_popups(Client *c, double scale_x, double scale_y, int bwz)
{
	struct wlr_xdg_popup *popup;

	if (!c || !c->scene || c->type != XDGShell || !c->surface.xdg)
		return;

	wl_list_for_each(popup, &c->surface.xdg->popups, link)
		pg_popup_apply(popup, c->scene, scale_x, scale_y,
			bwz - (int)c->bw, bwz - (int)c->bw, 0);
}

static void
client_rescale_now(Client *c)
{
	PgScaleData d;

	if (!c || !c->scene_surface || c->k <= 0.0 || !client_surface(c))
		return;
	d = (PgScaleData){ .client = c, .zoom = c->k, .scale_x = c->k, .scale_y = c->k };
	client_get_clip(c, &d.clip);
	wlr_scene_node_for_each_buffer(&c->scene_surface->node, pg_canvas_buffer_apply, &d);
	pg_canvas_popups(c, c->k, c->k, (int)lround(c->bw * c->k));
}

#endif
