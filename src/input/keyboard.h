#ifndef PROGRESSIVE_INPUT_KEYBOARD_H
#define PROGRESSIVE_INPUT_KEYBOARD_H

static char xkb_layout_buf[160], xkb_options_buf[256];
static int last_kblayout = -1;

typedef struct {
	struct wl_list link;
	struct wlr_keyboard *kb;
	struct wl_listener destroy;
} KbDev;
static struct wl_list kb_devs;

static void
keyboard_apply_config(void)
{
	modkey_mask = (cfg.modkey && !strcasecmp(cfg.modkey, "alt")) ? WLR_MODIFIER_ALT : WLR_MODIFIER_LOGO;
	snprintf(xkb_layout_buf, sizeof(xkb_layout_buf), "%s", cfg.keyboard_layout ? cfg.keyboard_layout : "us");
	snprintf(xkb_options_buf, sizeof(xkb_options_buf), "%s", cfg.keyboard_options ? cfg.keyboard_options : "");
	memset(&xkb_rules, 0, sizeof(xkb_rules));
	xkb_rules.layout = xkb_layout_buf;
	xkb_rules.options = xkb_options_buf;
}

/* Resolves the key names of the configuration to keysyms once per (re)load */
static void
keyboard_resolve_keys(void)
{
	size_t i;

	free(key_syms);
	key_syms = ecalloc(cfg.nkeys ? cfg.nkeys : 1, sizeof(*key_syms));
	for (i = 0; i < cfg.nkeys; i++) {
		key_syms[i] = xkb_keysym_from_name(cfg.keys[i].key, XKB_KEYSYM_CASE_INSENSITIVE);
		if (key_syms[i] == XKB_KEY_NoSymbol)
			fprintf(stderr, "progressive: unknown key name '%s' in config\n", cfg.keys[i].key);
	}
}

static uint32_t
resolve_mods(uint32_t m)
{
	if (m & CFG_MODKEY)
		m = (m & ~CFG_MODKEY) | modkey_mask;
	return m;
}

static void
assignkeymap(struct wlr_keyboard *keyboard)
{
	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *keymap;

	if (!context)
		die("failed to create xkb context");
	keymap = xkb_keymap_new_from_names(context, &xkb_rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (!keymap) {
		struct xkb_rule_names fallback = { .layout = "us" };

		fprintf(stderr, "progressive: invalid keyboard layout/options, falling back to us\n");
		keymap = xkb_keymap_new_from_names(context, &fallback, XKB_KEYMAP_COMPILE_NO_FLAGS);
	}
	if (!keymap)
		die("failed to compile fallback keymap");
	wlr_keyboard_set_keymap(keyboard, keymap);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
}

static void
kblayout_notify(KeyboardGroup *kb)
{
	struct wlr_keyboard *k = &kb->wlr_group->keyboard;
	xkb_layout_index_t idx;
	const char *name;

	if (!k->xkb_state || !k->keymap)
		return;
	idx = xkb_state_serialize_layout(k->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE);
	if ((int)idx == last_kblayout)
		return;
	last_kblayout = (int)idx;
	name = xkb_keymap_layout_get_name(k->keymap, idx);
	ipc_event_kblayout(name ? name : "");
}

static void
kblayout_apply(xkb_layout_index_t idx)
{
	struct wlr_keyboard *k = &kb_group->wlr_group->keyboard;
	uint32_t depressed = k->modifiers.depressed, latched = k->modifiers.latched;
	uint32_t locked = k->modifiers.locked;
	KbDev *d;

	wl_list_for_each(d, &kb_devs, link) {
		if (!d->kb->xkb_state)
			continue;
		wlr_keyboard_notify_modifiers(d->kb, d->kb->modifiers.depressed,
			d->kb->modifiers.latched, d->kb->modifiers.locked, idx);
	}
	wlr_keyboard_notify_modifiers(k, depressed, latched, locked, idx);
}

static void
kblayout_next(void)
{
	struct wlr_keyboard *k = &kb_group->wlr_group->keyboard;
	xkb_layout_index_t n, cur;

	if (!k->keymap || !k->xkb_state)
		return;
	n = xkb_keymap_num_layouts(k->keymap);
	if (n < 2)
		return;
	cur = xkb_state_serialize_layout(k->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE);
	kblayout_apply((cur + 1) % n);
}

static void
kblayout_set(uint32_t index)
{
	struct wlr_keyboard *k = &kb_group->wlr_group->keyboard;

	if (!k->keymap || !k->xkb_state || index >= xkb_keymap_num_layouts(k->keymap))
		return;
	kblayout_apply(index);
}

static void
kbdev_destroy(struct wl_listener *listener, void *data)
{
	KbDev *d = wl_container_of(listener, d, destroy);

	(void)data;
	wl_list_remove(&d->link);
	wl_list_remove(&d->destroy.link);
	free(d);
}

static void
createkeyboard(struct wlr_keyboard *keyboard)
{
	KbDev *d = ecalloc(1, sizeof(*d));

	wlr_keyboard_set_keymap(keyboard, kb_group->wlr_group->keyboard.keymap);
	wlr_keyboard_group_add_keyboard(kb_group->wlr_group, keyboard);
	d->kb = keyboard;
	LISTEN(&keyboard->base.events.destroy, &d->destroy, kbdev_destroy);
	wl_list_insert(&kb_devs, &d->link);
	if (keyboard->xkb_state && kb_group->wlr_group->keyboard.xkb_state)
		wlr_keyboard_notify_modifiers(keyboard, keyboard->modifiers.depressed,
			keyboard->modifiers.latched, keyboard->modifiers.locked,
			xkb_state_serialize_layout(kb_group->wlr_group->keyboard.xkb_state,
				XKB_STATE_LAYOUT_EFFECTIVE));
}

/* Applies a changed layout/options on a running system */
static void
keyboard_reload_keymap(void)
{
	struct wlr_keyboard *k = &kb_group->wlr_group->keyboard;
	uint32_t depressed = k->modifiers.depressed, latched = k->modifiers.latched;
	uint32_t locked = k->modifiers.locked;
	KbDev *d;

	assignkeymap(k);
	wlr_keyboard_notify_modifiers(k, depressed, latched, locked, 0);
	wl_list_for_each(d, &kb_devs, link) {
		wlr_keyboard_set_keymap(d->kb, k->keymap);
		wlr_keyboard_notify_modifiers(d->kb, depressed, latched, locked, 0);
	}
	wlr_keyboard_set_repeat_info(k, cfg.repeat_rate, cfg.repeat_delay);
	wlr_seat_set_keyboard(seat, k);
	wlr_seat_keyboard_notify_modifiers(seat, &k->modifiers);
	last_kblayout = -1;
	kblayout_notify(kb_group);
}

static int keyrepeat(void *data);
static void keypress(struct wl_listener *listener, void *data);
static void keypressmod(struct wl_listener *listener, void *data);

static KeyboardGroup *
createkeyboardgroup(void)
{
	KeyboardGroup *group = ecalloc(1, sizeof(*group));

	group->wlr_group = wlr_keyboard_group_create();
	group->wlr_group->data = group;
	assignkeymap(&group->wlr_group->keyboard);
	wlr_keyboard_set_repeat_info(&group->wlr_group->keyboard, cfg.repeat_rate, cfg.repeat_delay);
	LISTEN(&group->wlr_group->keyboard.events.key, &group->key, keypress);
	LISTEN(&group->wlr_group->keyboard.events.modifiers, &group->modifiers, keypressmod);
	group->key_repeat_source = wl_event_loop_add_timer(event_loop, keyrepeat, group);
	wlr_seat_set_keyboard(seat, &group->wlr_group->keyboard);
	return group;
}

static void
destroykeyboardgroup(struct wl_listener *listener, void *data)
{
	KeyboardGroup *group = wl_container_of(listener, group, destroy);

	(void)data;
	wl_event_source_remove(group->key_repeat_source);
	wl_list_remove(&group->key.link);
	wl_list_remove(&group->modifiers.link);
	wl_list_remove(&group->destroy.link);
	wlr_keyboard_group_destroy(group->wlr_group);
	free(group);
}

static int
keybinding(uint32_t mods, xkb_keysym_t sym, xkb_keysym_t base)
{
	size_t i;
	int handled = 0;

	for (i = 0; i < cfg.nkeys; i++) {
		if (key_syms[i] == XKB_KEY_NoSymbol)
			continue;
		if (CLEANMASK(mods) == CLEANMASK(resolve_mods(cfg.keys[i].mods)) &&
				(xkb_keysym_to_lower(sym) == xkb_keysym_to_lower(key_syms[i]) ||
				(base != XKB_KEY_NoSymbol &&
				xkb_keysym_to_lower(base) == xkb_keysym_to_lower(key_syms[i])))) {
			run_action(cfg.keys[i].action, cfg.keys[i].sarg, cfg.keys[i].darg);
			handled = 1;
			break;
		}
	}
	return handled;
}

static void
keypress(struct wl_listener *listener, void *data)
{
	int i;
	KeyboardGroup *group = wl_container_of(listener, group, key);
	struct wlr_keyboard_key_event *event = data;
	uint32_t keycode = event->keycode + 8;
	const xkb_keysym_t *syms;
	int nsyms = xkb_state_key_get_syms(group->wlr_group->keyboard.xkb_state, keycode, &syms);
	int handled = 0;
	uint32_t mods = wlr_keyboard_get_modifiers(&group->wlr_group->keyboard);
	const xkb_keysym_t *bsyms = NULL;
	xkb_keysym_t base = XKB_KEY_NoSymbol;

	if (group->wlr_group->keyboard.keymap &&
			xkb_keymap_key_get_syms_by_level(group->wlr_group->keyboard.keymap, keycode, 0, 0,
			&bsyms) > 0 && bsyms)
		base = bsyms[0];
	wlr_idle_notifier_v1_notify_activity(idle_notifier, seat);
	if (!locked && event->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		for (i = 0; i < nsyms && !handled; i++)
			handled = keybinding(mods, syms[i], base);
	}
	if (handled && group->wlr_group->keyboard.repeat_info.delay > 0) {
		group->mods = mods;
		group->base = base;
		group->keysyms = syms;
		group->nsyms = nsyms;
		wl_event_source_timer_update(group->key_repeat_source,
			group->wlr_group->keyboard.repeat_info.delay);
	} else {
		group->nsyms = 0;
		wl_event_source_timer_update(group->key_repeat_source, 0);
	}
	if (handled)
		return;
	wlr_seat_set_keyboard(seat, &group->wlr_group->keyboard);
	wlr_seat_keyboard_notify_key(seat, event->time_msec, event->keycode, event->state);
}

static void
keypressmod(struct wl_listener *listener, void *data)
{
	KeyboardGroup *group = wl_container_of(listener, group, modifiers);

	(void)data;
	wlr_seat_set_keyboard(seat, &group->wlr_group->keyboard);
	wlr_seat_keyboard_notify_modifiers(seat, &group->wlr_group->keyboard.modifiers);
	kblayout_notify(group);
}

static int
keyrepeat(void *data)
{
	KeyboardGroup *group = data;
	int i;

	if (!group->nsyms || group->wlr_group->keyboard.repeat_info.rate <= 0)
		return 0;
	wl_event_source_timer_update(group->key_repeat_source,
		1000 / group->wlr_group->keyboard.repeat_info.rate);
	for (i = 0; i < group->nsyms; i++)
		if (keybinding(group->mods, group->keysyms[i], group->base))
			break;
	return 0;
}

static void
virtualkeyboard(struct wl_listener *listener, void *data)
{
	struct wlr_virtual_keyboard_v1 *kb = data;
	KeyboardGroup *group = createkeyboardgroup();

	(void)listener;
	wlr_keyboard_set_keymap(&kb->keyboard, group->wlr_group->keyboard.keymap);
	LISTEN(&kb->keyboard.base.events.destroy, &group->destroy, destroykeyboardgroup);
	wlr_keyboard_group_add_keyboard(group->wlr_group, &kb->keyboard);
}

#endif
