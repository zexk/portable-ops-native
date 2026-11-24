/* cc -std=gnu99 -O2 -Wall -Wextra scripts/test-match-statistics.c -o out/test-match-statistics */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main

#include <assert.h>

static unsigned receive_lobby(int peer, uint16_t command, uint8_t *body, size_t capacity) {
    uint8_t header[24], mac[16];
    assert(recv(peer, header, 24, MSG_WAITALL) == 24);
    mask(header, 24);
    assert((header[0] << 8 | header[1]) == command);
    const unsigned length = header[2] << 8 | header[3];
    assert(length >= 4 && length <= capacity);
    assert(recv(peer, body, length, MSG_WAITALL) == (ssize_t)length);
    mask(body, length);
    hmac_md5(mac, header, 8, body, length, NULL, 0);
    assert(!memcmp(mac, header + 8, 16));
    return length;
}

static uint32_t send_lobby(client_t *client, int peer, uint16_t command,
                           const uint8_t *payload, size_t size) {
    uint8_t reply[40];
    assert(lobby(client, command, payload, size));
    receive_lobby(peer, command + 1, reply, sizeof reply);
    return get_u32(reply);
}

static void test_gate_list(void) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    client_t client = {.fd = pair[0], .kind = GATE};
    for (int original = 0; original <= 1; original++) {
        const uint16_t base = original ? 0x2000 : 0x2800;
        const size_t stride = original ? 45 : 49;
        uint8_t reply[160];
        assert(gate(&client, base + 5, NULL, 0));
        assert(receive_lobby(pair[1], base + 2, reply, sizeof reply) == 4);
        assert(!get_u32(reply));
        assert(receive_lobby(pair[1], base + 3, reply, sizeof reply) == 3 * stride);
        const uint8_t *lobby_entry = reply + 2 * stride;
        assert(!memcmp(lobby_entry + 8, "SOLID_SNAKE", 11));
        assert(((lobby_entry[39] << 8) | lobby_entry[40]) == LOBBY_PORT);
        assert(lobby_entry[43] == 0 && lobby_entry[44] == 4);
        assert(receive_lobby(pair[1], base + 4, reply, sizeof reply) == 4 && !get_u32(reply));
    }
    close(pair[0]);
    close(pair[1]);
}

static void read_rankings(int plus, const char *form, char reply[1024]) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    uint8_t request[512];
    const int length = snprintf((char *)request, sizeof request,
        "POST /us/mpo/rank/mg3getrank%s.html HTTP/1.0\r\nContent-Length: %zu\r\n\r\n%s",
        plus ? "15" : "", strlen(form), form);
    assert(length > 0 && (size_t)length < sizeof request);
    client_t web = {.fd = pair[0], .kind = WEB, .buffer = request, .have = (size_t)length};
    assert(web_input(&web) == 0);
    close(pair[0]);
    const ssize_t bytes = recv(pair[1], reply, 1023, MSG_WAITALL);
    close(pair[1]);
    assert(bytes > 0);
    reply[bytes] = 0;
    assert(!strncmp(reply, "HTTP/1.0 200 OK", 15));
    const char *body = strstr(reply, "\r\n\r\n");
    assert(body);
    memmove(reply, body + 4, strlen(body + 4) + 1);
}

static void test_profile_blocks(int peer) {
    client_t *writer = &clients[0];
    uint8_t large[320], small[32], reply[1024], join[24] = {0};
    memset(large, 0x51, sizeof large);
    memset(small, 0x62, sizeof small);
    assert(send_lobby(writer, peer, 0x4110, large, sizeof large) == 0);
    assert(send_lobby(writer, peer, 0x4112, small, sizeof small) == 0);
    assert(send_lobby(writer, peer, 0x4112, large, sizeof small - 1) == UINT32_MAX);

    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    client_t reconnect = {.fd = pair[0], .kind = LOBBY};
    strcpy(writer->user->token, "profile-fixture");
    put_u32(join, writer->user->id);
    memcpy(join + 4, writer->user->token, 16);
    blowfish(join, sizeof join, 0);
    assert(lobby(&reconnect, 0x3003, join, sizeof join));
    assert(receive_lobby(pair[1], 0x3004, reply, sizeof reply) == 256 && !get_u32(reply));
    for (int original = 0; original <= 1; original++) {
        const uint16_t base = original ? 0x4100 : 0x4900;
        assert(lobby(&reconnect, base, NULL, 0));
        assert(receive_lobby(pair[1], base + 1, reply, sizeof reply) == 1024);
        assert(!memcmp(reply + 60, large, sizeof large));
        assert(!memcmp(reply + 380, small, sizeof small));
        for (int page = 0; page < (original ? 2 : 3); page++) {
            assert(receive_lobby(pair[1], base + 4, reply, sizeof reply) == 700);
            assert(receive_lobby(pair[1], base + 5, reply, sizeof reply) == 700);
        }
    }
    char path[1200];
    profile_block_path(path, sizeof path, writer->user->id, 0x4112);
    struct stat info;
    assert(!stat(path, &info) && !(info.st_mode & 077));
    FILE *damaged = fopen(path, "ab");
    assert(damaged && fputc(0, damaged) == 0 && !fclose(damaged));
    assert(lobby(&reconnect, 0x4900, NULL, 0));
    assert(receive_lobby(pair[1], 0x4901, reply, sizeof reply) == 1024);
    const uint8_t empty[32] = {0};
    assert(!memcmp(reply + 60, large, sizeof large) && !memcmp(reply + 380, empty, sizeof empty));
    assert(send_lobby(writer, peer, 0x4112, small, sizeof small) == 0);
    close(pair[0]);
    close(pair[1]);
}

static void test_room_cycle(int pool, int host_peer, int guest_peer) {
    client_t *host = &clients[0], *guest = &clients[1];
    uint8_t room[320] = {0}, reply[1024], field[4], join[24] = {0};
    const uint8_t next_round[] = {1};
    const uint16_t list = pool ? 0x4b00 : 0x4300;
    const size_t settings_size = pool ? 320 : 312;
    const unsigned list_shift = pool ? 0 : 12, detail_header = pool ? 341 : 324;
    strcpy(host->ip, "198.51.100.7");
    strcpy(guest->ip, "203.0.113.8");
    uint8_t endpoint[22] = {0xaa, 0x85};
    const char local_address[16] = "192.168.1.221";
    memcpy(endpoint + 2, local_address, sizeof local_address);
    endpoint[18] = 0x16;
    endpoint[19] = 0x62;
    assert(send_lobby(host, host_peer, 0x4700, endpoint, sizeof endpoint) == 0);
    put_fixed(room + S_NAME, pool ? "PLUS ROOM" : "PO ROOM", 16);
    memcpy(room + S_COMMENT, "Settings fixture", 16);
    memcpy(room + S_PASSWORD, "Example", 7);
    room[S_CAPACITY] = 2;
    room[S_RATING_MODE] = 1;
    put_u32(room + S_BASE_RATING, 1100);
    room[S_RULES] = 4, room[S_RULES + 1] = 17;
    room[S_RULES + 2] = 6, room[S_RULES + 3] = 2;
    blowfish(room, settings_size, 0);
    assert(send_lobby(host, host_peer, list + 0x10, room, settings_size) == 0);
    const game_t *game = game_by_host(host->fd);
    assert(game);
    const uint32_t game_id = game->id;
    assert(lobby(guest, list, NULL, 0));
    assert(receive_lobby(guest_peer, list + 1, reply, sizeof reply) == 4);
    assert(receive_lobby(guest_peer, list + 2, reply, sizeof reply) == (pool ? 58u : 45u));
    assert(get_u32(reply) == game_id && reply[34 - list_shift] == 4 && reply[35 - list_shift] == 17);
    assert(receive_lobby(guest_peer, list + 3, reply, sizeof reply) == 4);
    const uint8_t profile_block[320] = {0};
    assert(lobby(guest, 0x4110, profile_block, sizeof profile_block));
    assert(receive_lobby(guest_peer, 0x4111, reply, sizeof reply) == 4 && !get_u32(reply));
    assert(lobby(guest, 0x4112, profile_block, 32));
    assert(receive_lobby(guest_peer, 0x4113, reply, sizeof reply) == 4 && !get_u32(reply));
    assert(send_lobby(guest, guest_peer, 0x4112, profile_block, 31) == UINT32_MAX);
    put_u32(join, game_id);
    blowfish(join, sizeof join, 0);
    assert(lobby(guest, 0x4320, join, sizeof join));
    assert(receive_lobby(guest_peer, 0x4321, reply, sizeof reply) == 40);
    assert(!get_u32(reply) && !strcmp((const char *)reply + 4, host->ip));
    assert(reply[20] == 0xaa && reply[21] == 0x85);
    assert(!memcmp(reply + 22, endpoint + 2, 18));
    assert(send_lobby(guest, guest_peer, 0x4322, NULL, 0) == 0);

    endpoint[0] = endpoint[1] = 0;
    assert(send_lobby(host, host_peer, 0x4700, endpoint, sizeof endpoint) == 0);
    assert(lobby(guest, 0x4320, join, sizeof join));
    assert(receive_lobby(guest_peer, 0x4321, reply, sizeof reply) == 40);
    assert(!get_u32(reply) && !strcmp((const char *)reply + 4, host->ip));
    assert(reply[20] == 0x16 && reply[21] == 0x62);
    assert(send_lobby(guest, guest_peer, 0x4322, NULL, 0) == 0);

    endpoint[0] = 0xaa, endpoint[1] = 0x85;
    assert(send_lobby(host, host_peer, 0x4700, endpoint, sizeof endpoint) == 0);
    strcpy(guest->ip, host->ip);
    assert(lobby(guest, 0x4320, join, sizeof join));
    assert(receive_lobby(guest_peer, 0x4321, reply, sizeof reply) == 40);
    assert(!get_u32(reply) && !memcmp(reply + 4, endpoint + 2, 18));
    assert(!memcmp(reply + 22, endpoint + 2, 18));
    put_u32(field, guest->user->id);
    assert(send_lobby(host, host_peer, 0x4340, field, sizeof field) == 0);
    assert(send_lobby(host, host_peer, 0x4392, next_round, sizeof next_round) == 0);

    assert(lobby(guest, list, NULL, 0));
    assert(receive_lobby(guest_peer, list + 1, reply, sizeof reply) == 4);
    assert(receive_lobby(guest_peer, list + 2, reply, sizeof reply) == (pool ? 58u : 45u));
    assert(get_u32(reply) == game_id && reply[34 - list_shift] == 6 && reply[35 - list_shift] == 2);
    assert(reply[37 - list_shift] == 2 && reply[40 - list_shift] == 2);
    assert(reply[46 - list_shift] == 1 && get_u32(reply + 47 - list_shift) == 1100);
    assert(receive_lobby(guest_peer, list + 3, reply, sizeof reply) == 4);
    put_u32(field, game_id);
    assert(lobby(guest, list + 0x12, field, sizeof field));
    const unsigned detail_size = receive_lobby(guest_peer, list + 0x13, reply, sizeof reply);
    assert(detail_size == detail_header + 2 * 41 && get_u32(reply + 4) == game_id);
    assert(get_u32(reply + detail_header) == host->user->id);
    assert(get_u32(reply + detail_header + 41) == guest->user->id);

    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    clients[2] = (client_t){.fd = pair[0], .kind = LOBBY, .user = user_by_id(9), .original = !pool};
    client_count = 3;
    assert(send_lobby(&clients[2], pair[1], 0x4320, join, sizeof join) == 1); /* full */
    put_u32(field, guest->user->id);
    assert(send_lobby(host, host_peer, 0x4342, field, sizeof field) == 0);
    assert(game_population(game) == 1);
    assert(send_lobby(&clients[2], pair[1], 0x4320, join, sizeof join) == 1); /* below rating floor */
    clients[2].user->matches[pool].scores[MATCH_TOTAL][MATCH_ALL_RULES].vs_rating = 1100;
    assert(send_lobby(&clients[2], pair[1], 0x4320, join, sizeof join) == 0);
    put_u32(field, clients[2].user->id);
    assert(send_lobby(host, host_peer, 0x4340, field, sizeof field) == 0 && game_population(game) == 2);
    close_client(2);
    close(pair[1]);
    assert(game_population(game) == 1);

    const uint8_t chat[6] = {0, 0, 0, 7, 'X', 0};
    const uint8_t response[8] = {0, 0, 0, 8, 0, 0, 0, 5};
    if (pool) {
        assert(lobby(host, 0x4400, chat, sizeof chat));
        assert(recv(host_peer, reply, sizeof reply, MSG_DONTWAIT) < 0);
        assert(errno == EAGAIN || errno == EWOULDBLOCK);
        assert(send_lobby(host, host_peer, 0x43a0, response, sizeof response) == 0);
    }
    assert(send_lobby(host, host_peer, 0x4380, NULL, 0) == 0);
    assert(send_lobby(guest, guest_peer, 0x4320, join, sizeof join) == 1);
    assert(lobby(guest, list, NULL, 0));
    assert(receive_lobby(guest_peer, list + 1, reply, sizeof reply) == 4);
    assert(receive_lobby(guest_peer, list + 3, reply, sizeof reply) == 4);
    uint8_t report[0x84] = {0};
    const uint16_t upload = pool ? 0x4b90 : 0x4390;
    const size_t report_size = pool ? 0x84 : 0x80;
    put_u32(report, guest->user->id);
    assert(send_lobby(host, host_peer, upload, report, report_size) == 0);
    put_u32(report, host->user->id);
    assert(send_lobby(host, host_peer, upload, report, report_size) == 0);

    end_games(host->fd);
    assert(lobby(host, list + 4, NULL, 0));
    assert(receive_lobby(host_peer, list + 5, reply, sizeof reply) == 320);
    blowfish(reply, 320, 1);
    assert(!get_u32(reply));
    blowfish(room, settings_size, 1);
    assert(!memcmp(reply + 4, room, pool ? 315 : 310));

    assert(lobby(guest, list + 4, NULL, 0));
    assert(receive_lobby(guest_peer, list + 5, reply, sizeof reply) == 8);
    blowfish(reply, 8, 1);
    assert(get_u32(reply) == (uint32_t)-506);
}

/* The native port's host marks the create-game padding with its rules. */
static void test_native_room(int peer) {
    const struct {
        int original;
        const char *name;
        uint8_t magic, flags;
        const char *listed;
    } cases[] = {
        {0, "ABCDEFGHIJKLMNOP", NATIVE_MAGIC, 0x08, "ABCDEFGHIJKLM *"}, /* extras allowed, name cut */
        {1, "FOX", NATIVE_MAGIC, 0, "FOX *"},                           /* none on, still allowed */
        {0, "FOX", NATIVE_MAGIC, NATIVE_STOCK, "FOX"},                  /* stock rules */
        {1, "FOX", 0, 0, "FOX"},                                        /* a PSP or PPSSPP host */
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) {
        const size_t used = cases[i].original ? ORIGINAL_SETTINGS_SIZE : SETTINGS_SIZE;
        const size_t padded = cases[i].original ? 312 : 320;
        uint8_t settings[320] = {0}, entry[58] = {0}, listed[16] = {0}, details[1024] = {0};
        memcpy(settings, cases[i].name, strlen(cases[i].name));
        settings[used] = cases[i].magic, settings[used + 1] = cases[i].flags;
        clients[0].original = cases[i].original;
        blowfish(settings, padded, 0);
        assert(send_lobby(&clients[0], peer, cases[i].original ? 0x4310 : 0x4b10, settings, padded) == 0);
        const game_t *game = game_by_host(clients[0].fd);
        assert(game && game->native == (cases[i].magic == NATIVE_MAGIC) && game->host_flags == cases[i].flags);
        memcpy(listed, cases[i].listed, strlen(cases[i].listed));
        game_entry(entry, game);
        assert(!memcmp(entry + 4, listed, 16));
        game_details(details, game);
        assert(!memcmp(details + 8, listed, 16));
        assert(!strcmp((char *)details + 24, cases[i].magic && !cases[i].flags ? "* Extras allowed"
                                             : cases[i].flags == 0x08     ? "* Extras allowed"
                                                                          : ""));
        end_games(clients[0].fd);
    }
}

int main(void) {
    test_gate_list();
    char directory[] = "/tmp/mpo-match-XXXXXX", path[1200];
    assert(mkdtemp(directory));
    snprintf(data_dir, sizeof data_dir, "%s", directory);
    snprintf(path, sizeof path, "%s/match-stats.bin", directory);
    const user_t accounts[] = {{.id = 7, .player = "HOST"}, {.id = 8, .player = "JOINER"}, {.id = 9, .player = "OUTSIDE"}};
    for (unsigned i = 0; i < sizeof accounts / sizeof *accounts; i++) remember_user(&accounts[i]);
    user_t *host = user_by_id(7), *joiner = user_by_id(8);
    int peers[2];
    for (int i = 0; i < 2; i++) {
        int pair[2];
        assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
        clients[i] = (client_t){.fd = pair[0], .kind = LOBBY, .user = users[i]};
        peers[i] = pair[1];
    }
    client_count = 2;

    for (int pool = 0; pool < 2; pool++) {
        const uint16_t create = pool ? 0x4b10 : 0x4310;
        const uint16_t upload = pool ? 0x4b90 : 0x4390;
        const size_t settings_size = pool ? 320 : 312, report_size = pool ? 0x84 : 0x80;
        uint8_t settings[320] = {0}, report[0x84] = {0}, join[24] = {0}, member[4];
        const uint8_t first_round[] = {0}, second_round[] = {1};
        clients[0].original = clients[1].original = !pool;
        memcpy(settings, "FIXTURE", 7);
        settings[S_RULES] = (uint8_t)pool;
        settings[S_RULES + 2] = (uint8_t)!pool;
        settings[S_MODE_FLAGS] = S_REAL_COMBAT;
        blowfish(settings, settings_size, 0);
        assert(send_lobby(&clients[0], peers[0], create, settings, settings_size) == 0);
        const game_t *game = game_by_host(clients[0].fd);
        assert(game && game->original == !pool);

        put_u32(report, joiner->id);
        put_u32(report + 4, 6 + pool);
        put_u32(report + 8, 2);
        put_u32(report + 0x1c, 30 + pool);
        put_u32(report + 0x28, 1);
        put_u32(report + 0x30, 2);
        put_u32(report + 0x58, 1);
        if (pool) {
            put_u32(report + 0x6c, 3);   /* White Flag */
            put_u32(report + 0x70, 9);   /* Fulton */
        }
        put_u32(report + (pool ? 0x78 : 0x74), 120 + pool);
        const unsigned rating_at = pool ? 0x80 : 0x7c;
        put_u32(report + rating_at, 1150 + pool);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
        assert(send_lobby(&clients[0], peers[0], 0x4392, first_round, sizeof first_round) == 0);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
        assert(send_lobby(&clients[1], peers[1], upload, report, report_size) == UINT32_MAX);

        put_u32(join, game->id);
        blowfish(join, sizeof join, 0);
        assert(send_lobby(&clients[1], peers[1], 0x4320, join, sizeof join) == 0);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
        put_u32(member, joiner->id);
        assert(send_lobby(&clients[1], peers[1], 0x4322, NULL, 0) == 0);
        assert(send_lobby(&clients[0], peers[0], 0x4340, member, sizeof member) == 0);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
        assert(send_lobby(&clients[1], peers[1], 0x4320, join, sizeof join) == 0);
        assert(send_lobby(&clients[0], peers[0], 0x4340, member, sizeof member) == 0);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size - 1) == UINT32_MAX);
        if (pool) {
            put_u32(report + 0x70, 256);
            assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
            put_u32(report + 0x70, 9);
        }
        put_u32(report + rating_at, UINT16_MAX + 1u);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
        put_u32(report + rating_at, 1150 + pool);
        snprintf(data_dir, sizeof data_dir, "%s/missing", directory);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == UINT32_MAX);
        assert(!joiner->matches[pool].scores[0][MATCH_ALL_RULES].uploads);
        snprintf(data_dir, sizeof data_dir, "%s", directory);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == 0);
        put_u32(report + rating_at, 2000);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == 0);
        assert(send_lobby(&clients[0], peers[0], 0x4392, second_round, sizeof second_round) == 0);
        put_u32(report, host->id);
        put_u32(report + 4, 11 + pool);
        put_u32(report + 8, 4);
        put_u32(report + 0x1c, (uint32_t)-14);
        put_u32(report + rating_at, 1240 + pool);
        assert(send_lobby(&clients[0], peers[0], upload, report, report_size) == 0);
    }
    memset(host->matches, 0, sizeof host->matches);
    memset(joiner->matches, 0, sizeof joiner->matches);
    match_scores_load();
    for (unsigned pool = 0; pool < 2; pool++) {
        const match_score score = joiner->matches[pool].scores[0][MATCH_ALL_RULES];
        assert(score.uploads == 1 && score.kills == 6 + pool && score.deaths == 2);
        assert(score.teammate_kills == 1 && score.seconds == 120 + pool);
        assert(score.fulton == (pool ? 9u : 0u) && score.white_flags == (pool ? 3u : 0u));
        assert(score.vs_rating == 1150 + pool);
        assert(score.rounds == 2 && score.wins == 1 && score.game_score == 30 + (int)pool);
        assert(host->matches[pool].scores[0][MATCH_ALL_RULES].uploads == 1);
        assert(host->matches[pool].scores[0][MATCH_ALL_RULES].game_score == -14);
        assert(!host->matches[pool].scores[0][pool].uploads && joiner->matches[pool].scores[0][pool].uploads == 1);

        char reply[1024], form[100];
        read_rankings(pool, "rule=5&skey=0", reply);
        assert(!strncmp(reply, "2/2\n", 4));
        assert(strstr(reply, pool ? "1,8,JOINER,7,2,3,9,31,0,1151,0,0\n" : "1,8,JOINER,6,2,0,30,0,1150\n"));
        assert(strstr(reply, pool ? "2,7,HOST,12,4,3,9,-14,0,1241,0,0\n" : "2,7,HOST,11,4,0,-14,0,1240\n"));
        read_rankings(pool, "rule=5&skey=1", reply);
        assert(strstr(reply, pool ? "1,7,HOST,12,4,3,9,-14,0,1241,0,0\n" : "1,7,HOST,11,4,0,-14,0,1240\n"));
        assert(strstr(reply, pool ? "2,8,JOINER,7,2,3,9,31,0,1151,0,0\n" : "2,8,JOINER,6,2,0,30,0,1150\n"));
        read_rankings(pool, "rule=5&records=1&pid=8", reply);
        assert(!strncmp(reply, "1/2\n", 4) && strstr(reply, "1,8,JOINER,"));
        snprintf(form, sizeof form, "term=1&rule=%u", pool);
        read_rankings(pool, form, reply);
        assert(!strncmp(reply, "1/1\n", 4) && strstr(reply, "1,8,JOINER,"));
        joiner->matches[pool].week--;
        read_rankings(pool, form, reply);
        assert(!strncmp(reply, "0/0\n", 4));
    }

    uint8_t settings[320] = {0}, report[0x84] = {0}, lookup[4], reply[1024];
    blowfish(settings, sizeof settings, 0);
    /* Round 0 needs no 4392: the game sends one only for later rounds. */
    assert(send_lobby(&clients[0], peers[0], 0x4b10, settings, sizeof settings) == 0);
    put_u32(report, host->id);
    put_u32(report + 4, 19);
    put_u32(report + 0x1c, 67);
    put_u32(report + 0x78, 42);
    put_u32(report + 0x80, 1300);
    assert(send_lobby(&clients[0], peers[0], 0x4b90, report, sizeof report) == 0);
    memset(host->matches, 0, sizeof host->matches);
    match_scores_load();
    char leaderboard[1024];
    read_rankings(1, "rule=5&skey=0", leaderboard);
    assert(strstr(leaderboard, "1,7,HOST,31,4,3,9,53,0,1300,0,0\n"));

    test_profile_blocks(peers[0]);
    put_u32(lookup, host->id);
    assert(lobby(&clients[1], 0x4902, lookup, sizeof lookup));
    assert(receive_lobby(peers[1], 0x4903, reply, sizeof reply) == 512);
    assert(get_u32(reply + 4) == host->id && get_u32(reply + 52) == 1300);
    const uint8_t no_profile_blocks[352] = {0};
    assert(!memcmp(reply + 64, no_profile_blocks, sizeof no_profile_blocks));
    for (unsigned page = 0; page < 3; page++) {
        assert(receive_lobby(peers[1], 0x4904, reply, sizeof reply) == 700);
        assert(get_u32(reply) == page);
        const uint8_t *tdm = reply + 4 + 0x84;
        assert(get_u32(tdm) == (page == 0 ? 7 : 0));
        if (page == 0) {
            assert(get_u32(tdm + 0x18) == 31);
            assert(get_u32(tdm + 0x2c) == 2 && get_u32(tdm + 0x54) == 1);
            assert(get_u32(tdm + 0x68) == 3 && get_u32(tdm + 0x6c) == 9);
            assert(get_u32(tdm + 0x74) == 121 && get_u32(tdm + 0x78) == 121);
        }
        assert(receive_lobby(peers[1], 0x4905, reply, sizeof reply) == 700);
        assert(get_u32(reply) == 0 && get_u32(reply + 4) == page);
        assert(get_u32(reply + 8) == (page == 2 ? 19 : 0));
        assert(get_u32(reply + 8 + 0x18) == (page == 2 ? 67 : 0));
        assert(get_u32(reply + 8 + 0x74) == (page == 2 ? 42 : 0));
    }
    clients[1].original = 1;
    assert(lobby(&clients[1], 0x4100, NULL, 0));
    assert(receive_lobby(peers[1], 0x4101, reply, sizeof reply) == 1024);
    assert(get_u32(reply + 48) == 1150);
    assert(!memcmp(reply + 60, no_profile_blocks, sizeof no_profile_blocks));
    for (unsigned page = 0; page < 2; page++) {
        assert(receive_lobby(peers[1], 0x4104, reply, sizeof reply) == 700);
        assert(get_u32(reply) == page && get_u32(reply + 4) == (page == 0 ? 6 : 0));
        assert(get_u32(reply + 4 + 0x70) == (page == 0 ? 120 : 0));
        assert(receive_lobby(peers[1], 0x4105, reply, sizeof reply) == 700);
        assert(!get_u32(reply) && get_u32(reply + 4) == page && get_u32(reply + 8) == (page == 0 ? 6 : 0));
    }

    test_room_cycle(0, peers[0], peers[1]);
    test_room_cycle(1, peers[0], peers[1]);
    assert(lobby(&clients[0], 0x4304, NULL, 0));
    assert(receive_lobby(peers[0], 0x4305, reply, sizeof reply) == 320);
    blowfish(reply, 320, 1);
    assert(!get_u32(reply) && !strcmp((char *)reply + 4, "PO ROOM"));
    char room_path[1200];
    room_settings_path(room_path, sizeof room_path, host->id, 1);
    struct stat info;
    assert(!stat(room_path, &info) && !(info.st_mode & 077));
    FILE *damaged = fopen(room_path, "ab");
    assert(damaged && fputc(0, damaged) == 0 && !fclose(damaged));
    assert(lobby(&clients[0], 0x4304, NULL, 0));
    assert(receive_lobby(peers[0], 0x4305, reply, sizeof reply) == 8);
    blowfish(reply, 8, 1);
    assert(get_u32(reply) == (uint32_t)-506 && !get_u32(reply + 4));

    FILE *legacy = fopen(path, "wb");
    uint8_t row[25] = {0};
    put_le32(row, host->id);
    put_le32(row + 5, 1);
    put_le32(row + 9, 5);
    assert(legacy && fwrite("MPS\1", 4, 1, legacy) == 1 && fwrite(row, sizeof row, 1, legacy) == 1 && !fclose(legacy));
    memset(host->matches, 0, sizeof host->matches);
    match_scores_load();
    assert(host->matches[0].scores[0][MATCH_ALL_RULES].kills == 5 && !host->matches[0].scores[1][MATCH_ALL_RULES].uploads);
    legacy = fopen(path, "wb");
    uint8_t weekly[31] = {0};
    put_le32(weekly, host->id);
    weekly[4] = weekly[5] = 1;
    weekly[6] = MATCH_ALL_RULES;
    put_le32(weekly + 7, jst_week((uint64_t)time(NULL)));
    put_le32(weekly + 11, 1);
    put_le32(weekly + 15, 7);
    assert(legacy && fwrite("MPS\2", 4, 1, legacy) == 1 && fwrite(weekly, sizeof weekly, 1, legacy) == 1 && !fclose(legacy));
    match_scores_load();
    const match_score migrated = host->matches[1].scores[1][MATCH_ALL_RULES];
    assert(migrated.kills == 7 && migrated.fulton == 0 && migrated.white_flags == 0 && !migrated.vs_rating);
    legacy = fopen(path, "wb");
    uint8_t v3[39] = {0};
    memcpy(v3, weekly, sizeof weekly);
    put_le32(v3 + 31, 9);
    put_le32(v3 + 35, 3);
    assert(legacy && fwrite("MPS\3", 4, 1, legacy) == 1 && fwrite(v3, sizeof v3, 1, legacy) == 1 && !fclose(legacy));
    match_scores_load();
    const match_score migrated_v3 = host->matches[1].scores[1][MATCH_ALL_RULES];
    assert(migrated_v3.kills == 7 && migrated_v3.fulton == 9 && migrated_v3.white_flags == 3 && !migrated_v3.vs_rating);
    legacy = fopen(path, "wb");
    uint8_t v4[41] = {0};
    memcpy(v4, v3, sizeof v3);
    v4[39] = 0x80, v4[40] = 0x05;
    assert(legacy && fwrite("MPS\4", 4, 1, legacy) == 1 && fwrite(v4, sizeof v4, 1, legacy) == 1 && !fclose(legacy));
    match_scores_load();
    const match_score migrated_v4 = host->matches[1].scores[1][MATCH_ALL_RULES];
    assert(migrated_v4.vs_rating == 1408 && !migrated_v4.rounds && !migrated_v4.wins && !migrated_v4.game_score);
    test_native_room(peers[0]);
    for (int i = 0; i < 2; i++) {
        close(clients[i].fd);
        close(peers[i]);
    }
    assert(!unlink(path));
    for (unsigned original = 0; original < 2; original++) {
        room_settings_path(path, sizeof path, host->id, original);
        assert(!unlink(path));
    }
    for (uint16_t command = 0x4110; command <= 0x4112; command += 2) {
        profile_block_path(path, sizeof path, host->id, command);
        assert(!unlink(path));
        profile_block_path(path, sizeof path, joiner->id, command);
        assert(!unlink(path));
    }
    assert(!rmdir(directory));
}
