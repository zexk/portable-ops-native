/* cc -std=gnu99 -O2 scripts/test-cyber-deployment.c -o out/test-cyber-deployment */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main
#include <assert.h>

static int post(const char *path, const uint8_t *body, size_t size, uint8_t *reply, size_t response_size) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint8_t signed_data[CYBER_SENT_SIZE + 18] = {0};
    assert(size <= CYBER_SENT_SIZE);
    memcpy(signed_data + 16, body, size);
    hmac_md5(signed_data, body, size, NULL, 0, NULL, 0);
    size += 16;
    mask(signed_data, size);

    char form[4 * sizeof signed_data] = "data=";
    char *out = form + 5;
    for (size_t i = 0; i < size; i += 3) {
        uint32_t word = (uint32_t)signed_data[i] << 16 | (uint32_t)signed_data[i + 1] << 8 | signed_data[i + 2];
        for (unsigned j = 0; j < 4; j++) {
            char ch = i + (j ? j - 1 : 0) < size ? alphabet[(word >> (18 - 6 * j)) & 63] : '=';
            if (ch == '+') {
                memcpy(out, "%2B", 3);
                out += 3;
            } else {
                *out++ = ch;
            }
        }
    }
    *out = 0;
    uint8_t request[BUFFER_SIZE], raw[CYBER_MAX_REPLY + 256] = {0};
    int n = snprintf((char *)request, sizeof request, "POST /us/mpo/%s HTTP/1.0\r\nContent-Length: %zu\r\n\r\n%s",
                     path, strlen(form), form);
    assert(n > 0 && (size_t)n < sizeof request);
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    client_t c = {.fd = fds[0], .kind = WEB, .buffer = request, .have = (size_t)n};
    assert(web_input(&c) == 0);
    close(fds[0]);
    int got = recv(fds[1], raw, sizeof raw, MSG_WAITALL);
    close(fds[1]);

    const char *payload = strstr((char *)raw, "\r\n\r\n");
    assert(got > 0 && payload && !strncmp((char *)raw, "HTTP/1.0 200 OK", 15));
    payload += 4;
    const size_t bytes = got - (payload - (char *)raw);
    assert(bytes >= 17 && bytes <= response_size);
    memcpy(reply, payload, bytes);
    const int withdrawal = strstr(path, "cyb_dl.html") != NULL;
    const size_t signed_size = withdrawal && bytes >= CYBER_REPLY_SIZE && strstr(path, "cyberval_15/") ? CYBER_SIGNED_SIZE :
                               withdrawal && bytes >= CYBER_PO_SIGNED_SIZE + 24 ? CYBER_PO_SIGNED_SIZE : bytes;
    mask(reply, signed_size);
    uint8_t expected[16];
    hmac_md5(expected, reply + 17, signed_size - 17, NULL, 0, NULL, 0);
    assert(!memcmp(expected, reply + 1, 16));
    return (int8_t)reply[0];
}

int main(void) {
    char dir[] = "/tmp/mpo-cyber-XXXXXX", path[1200];
    assert(mkdtemp(dir));
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    snprintf(path, sizeof path, "%s/cyber.bin", dir);
    const user_t account = {.id = 7, .name = "TEST", .player = "WINNER", .token = "16-BYTE-TOKEN!XY"};
    remember_user(&account);

    const char *up = "cyberval_15/cyb_up.html?disc=ULUS10290", *down = "cyberval_15/cyb_dl.html";
    const char *rival_up = "cyberval_15/cyb_up.html?disc=ULES01003";
    uint8_t upload[CYBER_SENT_SIZE] = {0}, download[24] = {0}, reply[CYBER_MAX_REPLY];
    put_le32(upload, account.id);
    memcpy(upload + 4, account.token, 16);
    memcpy(download + 8, account.token, 16);
    put_le32(download, account.id);
    assert(post(up, upload, sizeof upload, reply, sizeof reply) == -1);
    uint8_t *commander = upload + CYBER_TEAM_AT + 3 * CYBER_SENT_SLOT;
    commander[1] = 21;
    memcpy(commander + 2, "TEST SOLDIER", 12);
    commander[18] = 40;
    commander[0x48] = 0xab;

    assert(post(up, upload, sizeof upload, reply, sizeof reply) == 0);
    uint32_t id = get_le32(reply + 17);
    assert(id != 0);
    memset(deployments, 0, sizeof deployments);
    deployment_count = 0, next_deployment = 1;
    cyber_load();
    assert(post(up, upload, sizeof upload, reply, sizeof reply) == 0 && id == get_le32(reply + 17));
    commander[18]++;
    assert(post(up, upload, sizeof upload, reply, sizeof reply) == -1);
    commander[18]--;
    put_le32(download + 4, id + 1);
    assert(post(down, download, sizeof download, reply, sizeof reply) == -1);
    put_le32(download + 4, id);
    assert(post("cyberval/cyb_dl.html", download, sizeof download, reply, sizeof reply) == -1);
    download[8] ^= 1;
    assert(post(down, download, sizeof download, reply, sizeof reply) == -1);
    download[8] ^= 1;
    assert(post(down, download, sizeof download, reply, sizeof reply) == 0);
    assert(reply[0x31] == 0 && reply[0x32] == 0 && reply[0x33] == 0);
    const uint8_t *returned = reply + CYBER_TEAM_REPLY_AT + 3 * CYBER_RETURNED_SLOT;
    assert(returned[0] == 3 && !memcmp(returned + 1, commander, 18));
    assert(!memcmp(returned + 35, commander + 18, CYBER_SENT_SLOT - 18));
    for (size_t i = CYBER_SIGNED_SIZE; i < CYBER_REPLY_SIZE; i++) assert(reply[i] == 0);

    cyber_load();
    assert(post(down, download, sizeof download, reply, sizeof reply) == 0);
    assert(post(up, upload, sizeof upload, reply, sizeof reply) == 0 && id < get_le32(reply + 17));
    assert(post(down, download, sizeof download, reply, sizeof reply) == -1);

    uint8_t original[CYBER_PO_TEAM_AT + 4 * CYBER_PO_SENT_SLOT] = {0};
    memcpy(original, upload, CYBER_PO_TEAM_AT);
    memcpy(original + CYBER_PO_TEAM_AT, commander, CYBER_PO_SENT_SLOT);
    assert(post("cyberval/cyb_up.html", original, sizeof original, reply, sizeof reply) == 0);
    put_le32(download + 4, get_le32(reply + 17));
    assert(post("cyberval/cyb_dl.html", download, sizeof download, reply, sizeof reply) == 0);
    assert(reply[CYBER_PO_TEAM_REPLY_AT + 2] == 21);
    assert(!memcmp(reply + CYBER_PO_TEAM_REPLY_AT + 35, commander + 18, CYBER_PO_SENT_SLOT - 18));
    assert(cyber_equipment(0, 4) == 6 && cyber_equipment(1, 4) == 4);
    assert(cyber_equipment(0, 39) == 0x81 && cyber_equipment(0, 42) == 0x84);

    const user_t rival = {.id = 8, .name = "RIVAL", .player = "ENEMY", .token = "ANOTHER-TEST-KEY"};
    remember_user(&rival);
    put_le32(upload, rival.id);
    memcpy(upload + 4, rival.token, 16);
    upload[36] = CYBER_RETREAT_UNABLE;
    commander[20] = 200;
    commander[18] = 1;
    memset(commander + 0x2c, 0x81, 4);  /* support only */
    commander[1] = commander[24] = 27;  /* EU type 26 maps to US type 24. */
    uint8_t *source_record = commander + CYBER_POP_RECORD_AT;
    put_le32(source_record, 0x500);
    put_le32(source_record + 4, 26);
    memcpy(source_record + 0x10, "EU SOLDIER", 10);
    put_le32(source_record + 0x28, 1);
    put_le32(source_record + 0x30, 2000);
    put_le32(source_record + 0x4c, 0x4001);
    put_le32(source_record + 0x80, 0x988c5b5d);
    assert(post(rival_up, upload, sizeof upload, reply, sizeof reply) == 0);
    const uint32_t rival_id = get_le32(reply + 17);
    cyber_deployment *first = cyber_find(account.id, 1);
    cyber_deployment *second = cyber_find(rival.id, 1);
    uint8_t *first_slot = first->team + 3 * CYBER_SENT_SLOT;
    first_slot[18] = 100;
    first_slot[20] = 200;
    memset(first_slot + 0x2c, 6, 4);  /* SCORPION */
    const uint32_t window = first->next_window;
    assert(window == second->next_window);
    cyber_tick(window - 1);
    assert(first->battles == 0 && second->battles == 0);
    snprintf(data_dir, sizeof data_dir, "%s/missing", dir);
    cyber_tick(window);
    assert(first->battles == 0 && second->battles == 0);
    assert(user_by_id(account.id)->cyber[1][0].battles == 0);
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    cyber_tick(window);
    assert(first->battles == 1 && first->wins == 1 && second->losses == 1 && second->lost == 8);
    assert(first->prisoner_count == 1 && second->captured == 8);
    assert(second->next_window == UINT32_MAX);
    cyber_tick(window);
    assert(first->battles == 1 && second->battles == 1);

    const uint32_t winner_id = first->id;
    memset(deployments, 0, sizeof deployments);
    cyber_load();
    assert(cyber_find(rival.id, 1)->next_window == UINT32_MAX);
    put_le32(download + 4, winner_id);
    assert(post("cyberval_15/cyb_dl.html?disc=ULES01003", download, sizeof download, reply, sizeof reply) == -1);
    assert(post(down, download, sizeof download, reply, sizeof reply) == 0);
    assert(reply[0x31] == 1 && reply[0x32] == 1 && get_le32(reply + 0x44) == 0);
    const uint8_t *prisoner = reply + CYBER_TEAM_REPLY_AT + 4 * CYBER_RETURNED_SLOT;
    const uint8_t *record = prisoner + CYBER_POP_RECORD_AT + 17;
    assert(prisoner[1] == 3 && prisoner[2] == 25 && prisoner[41] == 25);
    assert(get_le32(record + 4) == 24 && get_le32(record + 0x4c) == 0);
    assert(get_le32(record + 0x80) == 0x5ced75ef);
    const unsigned compressed = cyber_u16(reply + CYBER_SIGNED_SIZE);
    const uint8_t *gzip = reply + CYBER_REPLY_SIZE;
    assert(compressed > 23 && gzip[0] == 0x1f && gzip[1] == 0x8b && gzip[10] == 1);
    assert(get_le32(reply + CYBER_SIGNED_SIZE + 2) == window);
    const unsigned length = cyber_u16(gzip + 11);
    assert(length + 23 == compressed && get_le32(gzip + 19 + length) == length);
    assert(get_le32(gzip + 15 + length) == crc32(gzip + 15, length));
    const cyber_report *report = &cyber_find(account.id, 1)->reports[0];
    assert(!memcmp(gzip + 15, report->text, length) && !strncmp(report->text + 22, "ENEMY", 5));
    assert(strstr(report->text, "SCORPION: 4 attacks") && strstr(report->text, "Victory"));
    const uint32_t withdrawal_crc = crc32(reply, CYBER_REPLY_SIZE + compressed);
    assert(post(down, download, sizeof download, reply, sizeof reply) == 0);
    assert(crc32(reply, CYBER_REPLY_SIZE + compressed) == withdrawal_crc);

    put_le32(download, rival.id);
    put_le32(download + 4, rival_id);
    memcpy(download + 8, rival.token, 16);
    assert(post(down, download, sizeof download, reply, sizeof reply) == 0);
    assert(reply[0x33] == 1 && reply[CYBER_TEAM_REPLY_AT + 3 * CYBER_RETURNED_SLOT + 1] == 2);

    const char *rank = "cyberval_15/cyb_get_rank.html";
    uint8_t ranking[30] = {0};
    put_le32(ranking + 6, 50);
    put_le32(ranking + 10, account.id);
    memcpy(ranking + 14, account.token, 16);
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == 0);
    assert(get_le32(reply + 17) == 2 && get_le32(reply + 29) == 1);
    assert(!strcmp((const char *)reply + 33, "WINNER"));
    assert(get_le32(reply + 49) == 1 && get_le32(reply + 53) == 1 && get_le32(reply + 57) == 0);
    assert(get_le32(reply + 81) == 1 && get_le32(reply + 85) == 0 && get_le32(reply + 89) == 1);
    assert(post("cyberval/cyb_get_rank.html", ranking, sizeof ranking, reply, sizeof reply) == 0);
    assert(get_le32(reply + 17) == 0);
    ranking[14] ^= 1;
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == -1);
    ranking[14] ^= 1;

    cyber_score *rival_scores = user_by_id(rival.id)->cyber[1];
    cyber_score *winner_scores = user_by_id(account.id)->cyber[1];
    const cyber_score winner_total = winner_scores[0], rival_total = rival_scores[0];
    winner_scores[0] = (cyber_score){.battles = 20, .wins = 4, .losses = 1};
    rival_scores[0] = (cyber_score){.battles = 10, .wins = 7, .losses = 3};
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == 0);
    assert(get_le32(reply + 17) == 2 && !strcmp((const char *)reply + 33, "ENEMY"));
    assert(get_le32(reply + 49) == 10 && get_le32(reply + 53) == 7 && get_le32(reply + 57) == 3);
    assert(get_le32(reply + 81) == 20 && get_le32(reply + 85) == 4 && get_le32(reply + 89) == 1);
    winner_scores[0] = winner_total;
    rival_scores[0] = rival_total;

    const uint32_t last_week = cyber_now() - 7 * 86400;
    cyber_record_score(rival_scores, last_week, 1, 0);
    cyber_record_score(rival_scores, last_week, 1, 0);
    assert(cyber_save());
    assert(post(rival_up, upload, sizeof upload, reply, sizeof reply) == 0);
    cyber_load();
    put_le32(ranking + 6, 1);
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == 0);
    assert(get_le32(reply + 17) == 1 && !strcmp((const char *)reply + 33, "WINNER"));
    ranking[0] = 1, ranking[1] = 1;
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == 0);
    assert(get_le32(reply + 17) == 1 && !strcmp((const char *)reply + 33, "ENEMY"));
    assert(get_le32(reply + 49) == 2 && get_le32(reply + 53) == 2);

    const uint32_t now = cyber_now();
    uint32_t last_month = now - 28 * 86400;
    if (cyber_period(last_month, 2) == cyber_period(now, 2)) last_month = now - 31 * 86400;
    for (unsigned i = 0; i < 3; i++) cyber_record_score(winner_scores, last_month, 1, 0);
    ranking[0] = 2;
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == 0);
    assert(get_le32(reply + 17) == 1 && !strcmp((const char *)reply + 33, "WINNER"));
    ranking[1] = 0;
    assert(post(rank, ranking, sizeof ranking, reply, sizeof reply) == 0);
    const uint32_t this_month = cyber_period(now, 2);
    if (cyber_period(window, 2) == this_month) {
        assert(get_le32(reply + 17) == 1 && !strcmp((const char *)reply + 33, "WINNER"));
    } else if (cyber_period(last_week, 2) == this_month) {
        assert(get_le32(reply + 17) == 1 && !strcmp((const char *)reply + 33, "ENEMY"));
    } else {
        assert(get_le32(reply + 17) == 0);
    }

    /* A v2 file ends after the deployment records. Import surviving results. */
    const cyber_deployment *previous = cyber_find(account.id, 1);
    FILE *legacy = fopen(path, "wb");
    uint8_t legacy_header[12] = {'C', 'Y', 'B', 2}, legacy_team[12] = {0}, legacy_summary[8] = {0};
    put_le32(legacy_header + 4, next_deployment);
    put_le32(legacy_header + 8, 1);
    put_le32(legacy_team, previous->id);
    put_le32(legacy_team + 4, account.id);
    legacy_team[8] = legacy_team[9] = legacy_summary[4] = legacy_summary[5] = 1;
    uint8_t legacy_report[6];
    put_le32(legacy_report, previous->reports[0].time);
    legacy_report[4] = previous->reports[0].length, legacy_report[5] = previous->reports[0].length >> 8;
    assert(legacy && fwrite(legacy_header, sizeof legacy_header, 1, legacy) == 1);
    assert(fwrite(legacy_team, sizeof legacy_team, 1, legacy) == 1);
    assert(fwrite(previous->team, sizeof previous->team, 1, legacy) == 1);
    assert(fwrite(legacy_summary, sizeof legacy_summary, 1, legacy) == 1);
    assert(fwrite(legacy_report, sizeof legacy_report, 1, legacy) == 1);
    assert(fwrite(previous->reports[0].text, previous->reports[0].length, 1, legacy) == 1 && !fclose(legacy));
    cyber_load();
    assert(winner_scores[0].wins == 1 && rival_scores[0].battles == 0);
    put_le32(download, account.id);
    put_le32(download + 4, winner_id);
    memcpy(download + 8, account.token, 16);
    assert(post(down, download, sizeof download, reply, sizeof reply) == 0);
    assert(get_le32(reply + 0x44) == 0x100);

    const user_t *pair[] = {&account, &rival};
    for (unsigned i = 0; i < 2; i++) {
        memset(original, 0, sizeof original);
        put_le32(original, pair[i]->id);
        memcpy(original + 4, pair[i]->token, 16);
        uint8_t *soldier = original + CYBER_PO_TEAM_AT;
        soldier[1] = 1;  /* Generic archetype in PO's compact format. */
        memcpy(soldier + 2, "PO SOLDIER", 10);
        soldier[24] = 20; /* Actual regional soldier type. */
        const unsigned life = i ? 500 : 1000;
        soldier[18] = (uint8_t)life, soldier[19] = (uint8_t)(life >> 8);
        soldier[20] = 500 & 0xff, soldier[21] = 500 >> 8;
        soldier[22] = 10;
        memset(soldier + 0x2c, i ? 43 : 4, 4);
        assert(post("cyberval/cyb_up.html?disc=ULUS10202", original, sizeof original, reply, sizeof reply) == 0);
    }
    cyber_deployment *po_winner = cyber_find(account.id, 0);
    cyber_tick(po_winner->next_window);
    assert(po_winner->prisoner_count == 1 && cyber_find(rival.id, 0)->captured == 1);
    put_le32(download + 4, po_winner->id);
    assert(post("cyberval/cyb_dl.html?disc=ULUS10202", download, sizeof download, reply, sizeof reply) == 0);
    prisoner = reply + CYBER_PO_TEAM_REPLY_AT + 4 * (CYBER_PO_SENT_SLOT + 17);
    assert(prisoner[1] == 3 && prisoner[2] == 1 && cyber_u16(prisoner + 41) == 20);
    assert(cyber_u16(prisoner + 35) == 500 && get_le32(prisoner + 0x2c + 17) == 0);

    put_le32(original, account.id);
    memcpy(original + 4, account.token, 16);
    memset(original + CYBER_PO_TEAM_AT + 0x2c, 12, 4); /* SVD */
    const char *po_up = "cyberval/cyb_up.html?disc=ULUS10202";
    const char *po_down = "cyberval/cyb_dl.html?disc=ULUS10202";
    assert(post(po_up, original, sizeof original, reply, sizeof reply) == 0);
    put_le32(upload, account.id);
    memcpy(upload + 4, account.token, 16);
    memset(commander + 0x2c, 14, 4); /* SVD */
    assert(post(up, upload, sizeof upload, reply, sizeof reply) == 0);

    cyber_deployment *solo_po = cyber_find(account.id, 0), *solo_plus = cyber_find(account.id, 1);
    const uint32_t po_window = solo_po->next_window, plus_window = solo_plus->next_window;
    const uint32_t earlier = po_window < plus_window ? po_window : plus_window;
    const uint32_t later = po_window < plus_window ? plus_window : po_window;
    cyber_tick(earlier - 1);
    assert(solo_po->battles == 0 && solo_plus->battles == 0);
    cyber_tick(earlier);
    assert(solo_po->battles == (po_window == earlier));
    assert(solo_plus->battles == (plus_window == earlier));
    cyber_tick(later);
    cyber_tick(later);
    cyber_load();
    for (int plus = 0; plus <= 1; plus++) {
        const cyber_deployment *solo = cyber_find(account.id, plus);
        assert(solo->battles == 1 && solo->prisoner_count == 0);
        assert(!strncmp(solo->reports[0].text + 22, "[BOT] Patrol", 12));
        assert(solo->reports[0].time == (plus ? plus_window : po_window));
        put_le32(download + 4, solo->id);
        assert(post(plus ? down : po_down, download, sizeof download, reply, sizeof reply) == 0);
        assert(reply[0x31] == 1);
        assert(user_by_id(account.id)->cyber[plus][0].battles == 2);
    }

    /* Monday and month changes happen at local midnight in JST. */
    const uint32_t monday = 4 * 86400 - 9 * 3600;
    const uint32_t february = 31 * 86400 - 9 * 3600;
    assert(cyber_period(monday, 1) == cyber_period(monday - 1, 1) + 1);
    assert(cyber_period(february, 2) == cyber_period(february - 1, 2) + 1);

    for (unsigned i = 0; i < 3; i++) {
        const uint8_t choices[] = {CYBER_RETREAT_UNABLE, CYBER_RETREAT_HALF_LIFE, CYBER_RETREAT_THREE_LOSSES};
        cyber_deployment attacker = {.id = 1, .plus = 1};
        cyber_deployment defender = {.id = 2, .plus = 1, .retreat = {choices[i]}, .battles = 2, .losses = 2};
        attacker.team[1] = defender.team[1] = 21;
        attacker.team[18] = defender.team[18] = 20;
        memset(attacker.team + 0x2c, 6, 4);
        memset(defender.team + 0x2c, 0x85, 4);
        /* This seed yields one hit for 10 LIFE in the single round. */
        cyber_battle(&attacker, &defender, 124);
        assert(defender.losses == 3 && defender.lost == 0);
        assert(strstr(defender.reports[2].text, "10/20 LIFE"));
        assert(cyber_waiting(&defender, 124 + CYBER_PERIOD) == (choices[i] == CYBER_RETREAT_UNABLE));
    }
    cyber_deployment tranquilizer = {.id = 1, .plus = 1};
    cyber_deployment unarmed = {.id = 2, .plus = 1};
    tranquilizer.team[1] = unarmed.team[1] = 21;
    tranquilizer.team[18] = unarmed.team[18] = 100;
    tranquilizer.team[22] = 100;
    memset(tranquilizer.team + 0x2c, 15, 4);
    cyber_battle(&tranquilizer, &unarmed, 123);
    assert(strstr(unarmed.reports[0].text, "Mosin-Nagant: 1 attack, 1 hit"));
    assert(strstr(unarmed.reports[0].text, "% Stamina"));
    assert(strstr(unarmed.reports[0].text, "SAA: 2 attacks"));
    assert(strstr(unarmed.reports[0].text, "100/100 LIFE"));

    cyber_deployment back_row = {.id = 1}, expect_range = {.id = 2};
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *own = back_row.team + i * CYBER_PO_SENT_SLOT;
        uint8_t *enemy = expect_range.team + i * CYBER_PO_SENT_SLOT;
        own[1] = enemy[1] = 21;
        own[18] = enemy[18] = 700 & 0xff;
        own[19] = enemy[19] = 700 >> 8;
        memset(own + 0x2c, 43, 4);  /* Pentazemin alone has no attack. */
        memset(enemy + 0x2c, 43, 4);
    }
    uint8_t *supporter = back_row.team + 2 * CYBER_PO_SENT_SLOT;
    memset(supporter + 0x2c, 3, 4);  /* PO wire 3 is SAA. */
    cyber_battle(&back_row, &expect_range, 123);
    assert(!strstr(back_row.reports[0].text, "SAA"));
    assert(strstr(back_row.reports[0].text, "106/106 LIFE"));
    memset(supporter + 0x2c, 12, 4); /* PO wire 12 is SVD. */
    cyber_battle(&back_row, &expect_range, 123 + CYBER_PERIOD);
    assert(strstr(back_row.reports[1].text, "SVD: 8 attacks"));

    for (unsigned blast = 0; blast < 2; blast++) {
        cyber_deployment lighter = {.id = 1, .plus = 1}, heavier = {.id = 2, .plus = 1};
        lighter.team[1] = heavier.team[1] = 21;
        lighter.team[18] = heavier.team[18] = 500 & 0xff;
        lighter.team[19] = heavier.team[19] = 500 >> 8;
        lighter.team[20] = heavier.team[20] = 200;
        memset(heavier.team + 0x2c, blast ? 16 : 14, 4);
        cyber_battle(&lighter, &heavier, 123);
        const char *detail = lighter.reports[0].text;
        assert(strstr(detail, "reloads SAA"));
        assert((strstr(detail, "interrupted") != NULL) == !blast);
    }
    const uint8_t support[] = {0xff, 24, 26};  /* Unused, smoke, TNT. */
    unsigned defender_life[3], shooter_life[3];
    for (unsigned i = 0; i < 3; i++) {
        cyber_deployment shooter = {.id = 1, .plus = 1}, defender = {.id = 2, .plus = 1};
        shooter.team[1] = defender.team[1] = 21;
        shooter.team[18] = defender.team[18] = 500 & 0xff;
        shooter.team[19] = defender.team[19] = 500 >> 8;
        shooter.team[20] = defender.team[20] = 250;
        memcpy(shooter.team + 2, "SHOOTER", 7);
        memcpy(defender.team + 2, "DEFENDER", 8);
        memset(defender.team + 0x2c, support[i], 4);
        cyber_battle(&shooter, &defender, 123);
        const char *detail = defender.reports[0].text;
        const char *result = strstr(detail, "[Result]");
        const char *opposing_result = strstr(shooter.reports[0].text, "[Result]");
        assert((strstr(detail, "used smoke grenade") != NULL) == (i == 1));
        assert((strstr(detail, "used TNT") != NULL) == (i == 2));
        assert(result && opposing_result);
        const char *ally = strstr(result, "DEFENDER"), *enemy = strstr(opposing_result, "SHOOTER");
        assert(ally && enemy);
        ally = strchr(ally, ':'), enemy = strchr(enemy, ':');
        assert(ally && sscanf(ally + 1, "%*u attacks, %*u hits, %u/", &defender_life[i]) == 1);
        assert(enemy && sscanf(enemy + 1, "%*u attacks, %*u hits, %u/", &shooter_life[i]) == 1);
    }
    assert(defender_life[1] > defender_life[0]);
    assert(shooter_life[2] < shooter_life[0]);

    /* Commander careers (PO+ block +0x38, bit n = career n + 1). */
    const cyber_mods plain = cyber_commander(0), bait = cyber_commander(1u << CAREER_BAIT),
                     politician = cyber_commander(1u << CAREER_POLITICIAN);
    assert(plain.attack == 100 && plain.defense == 100 && plain.support == 100 && !plain.actions);
    assert(!memcmp(&plain, &politician, sizeof plain));
    assert(bait.evasion == 5 && bait.commander_evasion == -10);
    assert(cyber_commander(1u << CAREER_SPY).life_cut == 10);
    for (unsigned career = 0; career < 2; career++) {
        cyber_deployment commander = {.id = 1, .plus = 1}, other = {.id = 2, .plus = 1};
        commander.team[1] = other.team[1] = 21;
        commander.team[18] = other.team[18] = 100;
        commander.team[20] = other.team[20] = 100;
        memset(commander.team + 0x2c, career ? 5 : 0x85, 4);  /* SAA, or Pentazemin (no attack) */
        memset(other.team + 0x2c, 0x85, 4);
        put_le32(commander.team + 0x38, 1u << (career ? CAREER_ATHLETE : CAREER_SPY));
        cyber_battle(&commander, &other, 123);
        if (career) assert(strstr(other.reports[0].text, "SAA: 4 attacks"));
        else assert(strstr(other.reports[0].text, "90/100 LIFE") && strstr(commander.reports[0].text, "100/100 LIFE"));
    }
    assert(!unlink(path));
    assert(!rmdir(dir));
}
