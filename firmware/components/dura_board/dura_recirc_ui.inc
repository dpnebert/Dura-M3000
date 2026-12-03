/* Included by the board UI in the private RECIRC profile only. All actions
 * run on the board task. The four arguments at the end of each menu are
 * the actual physical key positions (left to right), not protocol buttons. */
static const char *group_status(unsigned state)
{
    switch (state) {
    case RG_READY: return "Ready";
    case RG_BUSY: return "Busy";
    case RG_STARTED: return "Started";
    case RG_PENDING: return "Waiting";
    case RG_NO_ACK: return "No ACK";
    case RG_UNAVAILABLE: return "Offline";
    default: return "Unknown";
    }
}

static void group_peer_id(char *line, size_t size, const uint8_t mac[6])
{
    snprintf(line, size, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static void render_group(void)
{
    rg_t *g = rg_service_state();
    char code[24], detail[32], id[24];
    if (!g) {
        draw_legacy_menu_screen("RECIRC Group", "Service not ready", NULL, NULL, NULL,
                                "Back", NULL, NULL, NULL);
        return;
    }
    unsigned count = g->record.count;
    unsigned role = g->record.role;
    snprintf(code, sizeof(code), "Group %06u", rg_code(g->record.gid));
    snprintf(detail, sizeof(detail), count ? "%u meters total" : "%u meter total", count + 1u);
    switch (s_group_page) {
    case GROUP_HOME:
        if (rg_service_bad_record()) {
            draw_legacy_menu_screen("RECIRC Group", "Invalid group record", "Reset to pair again", NULL, NULL,
                                    "Done", NULL, NULL, "Reset");
        } else if (role == RG_NONE) {
            draw_legacy_menu_screen("RECIRC Group", "Not paired", NULL, NULL, NULL,
                                    "Done", "Create", "Join", NULL);
        } else {
            bool origin = role == RG_ORIGIN;
            draw_legacy_menu_screen(code, origin ? "Origin" : "Follower", origin ? detail : "1 origin",
                                    count && !rg_service_online() ? "Radio offline" : NULL, NULL,
                                    "Done", origin && count < RG_MAX ? "Add" : NULL,
                                    count ? "Peers" : NULL, origin ? "Reset" : "Leave");
        }
        break;
    case GROUP_PAIR: {
        uint64_t now = rg_now();
        unsigned seconds = now < g->close_at ? (unsigned)((g->close_at - now + 999) / 1000) : 0;
        snprintf(detail, sizeof(detail), "%u seconds left", seconds);
        if (!g->phase) {
            draw_legacy_menu_screen("RECIRC Group", g->save_error ? "Save failed" :
                                    count > s_pair_initial_count ? "Peer added" : "Pairing closed",
                                    NULL, NULL, NULL, "Done", NULL, NULL, NULL);
        } else if (g->phase == RG_COMPARE) {
            snprintf(code, sizeof(code), "%06u", g->sas);
            group_peer_id(id, sizeof(id), g->candidate.mac);
            draw_legacy_menu_screen("Match both displays", code, id,
                                    g->confirmed ? "Waiting for peer" : "Same code?", detail,
                                    "Cancel", NULL, NULL, g->confirmed ? NULL : "Match");
        } else if (role == RG_ORIGIN) {
            draw_legacy_menu_screen(code, "On the other meter", "select Join", detail, NULL,
                                    "Cancel", NULL, NULL, NULL);
        } else if (g->phase == RG_LISTEN && g->found_count) {
            const rg_offer *offer = &g->found[s_group_index % g->found_count];
            snprintf(code, sizeof(code), "Group %06u", rg_code(offer->gid));
            group_peer_id(id, sizeof(id), offer->mac);
            draw_legacy_menu_screen("Select a group", code, id, detail, NULL,
                                    "Cancel", g->found_count > 1 ? "Next" : NULL, "Pick", NULL);
        } else {
            draw_legacy_menu_screen("Join group", g->phase == RG_WAIT_KEY ? "Waiting for origin" : "Searching...",
                                    detail, NULL, NULL, "Cancel", NULL, NULL, NULL);
        }
        break;
    }
    case GROUP_MEMBERS:
    case GROUP_REMOVE:
        if (s_group_index >= count) break;
        group_peer_id(id, sizeof(id), g->record.member[s_group_index].mac);
        if (s_group_page == GROUP_REMOVE) {
            draw_legacy_menu_screen("Remove this peer?", id, NULL, NULL, NULL, "Back", NULL, NULL, "Yes");
        } else {
            snprintf(detail, sizeof(detail), "%s %u of %u", role == RG_ORIGIN ? "Peer" : "Origin", s_group_index + 1, count);
            const rg_live *live = &g->live[s_group_index];
            const char *status = !rg_service_online() || rg_now() >= live->valid_until ?
                                 "Offline" : group_status(live->status);
            draw_legacy_menu_screen(code, detail, id, status, NULL,
                                    "Back", count > 1 ? "Next" : NULL, role == RG_ORIGIN ? "Del" : NULL, NULL);
        }
        break;
    case GROUP_CLEAR:
        draw_legacy_menu_screen(role == RG_FOLLOWER ? "Leave this group?" : "Reset RECIRC group?",
                                "This meter only", NULL, NULL, NULL, "Back", NULL, NULL, "Yes");
        break;
    }
}

static void group_open_pair(rg_t *g)
{
    if (rg_service_radio() && rg_open(g, rg_now())) {
        s_group_index = 0;
        s_pair_initial_count = g->record.count;
        s_group_page = GROUP_PAIR;
    } else ui_show_notice("Cannot open pairing", "Try again");
}

static void handle_group_button(dura_button_t b)
{
    if (s_queued_key || !group_board_available()) return;
    rg_t *g = rg_service_state();
    if (b == DURA_BUTTON_UP) {
        if (s_group_page == GROUP_PAIR && g) rg_close(g);
        if (s_group_page == GROUP_HOME) s_ui_screen = DURA_UI_SETUP;
        s_group_page = s_group_page == GROUP_REMOVE ? GROUP_MEMBERS : GROUP_HOME;
        return;
    }
    if (!g) return;
    bool bad = rg_service_bad_record();
    unsigned role = g->record.role, count = g->record.count;
    switch (s_group_page) {
    case GROUP_HOME:
        if (b == DURA_BUTTON_BACK && (bad || role)) s_group_page = GROUP_CLEAR;
        else if (bad) return;
        else if (b == DURA_BUTTON_DOWN && !role) {
            if (rg_create(g)) group_open_pair(g);
            else ui_show_notice("Cannot create group", "Try again");
        } else if ((b == DURA_BUTTON_DOWN && role == RG_ORIGIN && count < RG_MAX) ||
                   (b == DURA_BUTTON_SELECT && !role)) group_open_pair(g);
        else if (b == DURA_BUTTON_SELECT && count) { s_group_index = 0; s_group_page = GROUP_MEMBERS; }
        break;
    case GROUP_PAIR:
        if (g->phase == RG_COMPARE && !g->confirmed && b == DURA_BUTTON_BACK) rg_confirm(g, rg_now());
        else if (g->phase == RG_LISTEN && !role && g->found_count) {
            if (b == DURA_BUTTON_DOWN) s_group_index = (s_group_index + 1) % g->found_count;
            if (b == DURA_BUTTON_SELECT) (void)rg_choose(g, s_group_index % g->found_count, rg_now());
        }
        break;
    case GROUP_MEMBERS:
        if (b == DURA_BUTTON_DOWN && count) s_group_index = (s_group_index + 1) % count;
        else if (b == DURA_BUTTON_SELECT && role == RG_ORIGIN && s_group_index < count) s_group_page = GROUP_REMOVE;
        break;
    case GROUP_REMOVE:
        if (b == DURA_BUTTON_BACK) {
            if (rg_remove(g, s_group_index)) { s_group_index = 0; s_group_page = GROUP_HOME; }
            else ui_show_notice("Remove failed", "Retry or Back");
        }
        break;
    case GROUP_CLEAR:
        if (b == DURA_BUTTON_BACK) {
            if (rg_clear(g)) { s_group_index = 0; s_group_page = GROUP_HOME; }
            else ui_show_notice("Reset failed", "Retry or Back");
        }
        break;
    }
}

static void render_group_results(const rg_t *g)
{
    char lines[RG_MAX][32];
    draw_legacy_titles("RECIRC start results", NULL, NULL, NULL, NULL);
    for (unsigned i = 0; i < g->record.count; i++) {
        const uint8_t *mac = g->record.member[i].mac;
        /* A follower only knows the origin's result, not any relayed starts. */
        const char *status = group_status(g->live[i].result);
        if (g->record.role == RG_FOLLOWER)
            snprintf(lines[i], sizeof(lines[i]), "Origin %02X%02X: %s", mac[4], mac[5], status);
        else
            snprintf(lines[i], sizeof(lines[i]), "Peer %u %02X%02X: %s", i + 1, mac[4], mac[5], status);
        draw_legacy_text_aligned('C', 64, 12 + (int)i * 10, lines[i], false);
    }
    draw_legacy_buttons("Back", "Meter", "Stop", "Start");
}
