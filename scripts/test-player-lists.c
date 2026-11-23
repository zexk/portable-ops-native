/* cc -std=gnu99 -O2 -Wall -Wextra scripts/test-player-lists.c -o out/test-player-lists */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main
#include <assert.h>

static uint8_t reply[2048];

static size_t read_reply(int peer, uint16_t command) {
    uint8_t header[24], mac[16];
    assert(recv(peer, header, sizeof header, MSG_WAITALL) == sizeof header);
    mask(header, sizeof header);
    assert((header[0] << 8 | header[1]) == command);
    const size_t length = header[2] << 8 | header[3];
    assert(length <= sizeof reply);
    assert(recv(peer, reply, length, MSG_WAITALL) == (ssize_t)length);
    mask(reply, length);
    hmac_md5(mac, header, 8, reply, length, NULL, 0);
    assert(!memcmp(mac, header + 8, 16));
    return length;
}

static void read_pages(int peer, uint16_t base, unsigned pages) {
    for (unsigned i = 0; i < pages; i++) {
        assert(read_reply(peer, base + 4) == 700 && get_u32(reply) == i);
        assert(read_reply(peer, base + 5) == 700 && get_u32(reply + 4) == i);
    }
}

int main(void) {
    char directory[] = "/tmp/mpo-player-lists-XXXXXX", path[128];
    assert(mkdtemp(directory));
    snprintf(data_dir, sizeof data_dir, "%s", directory);
    snprintf(path, sizeof path, "%s/player-lists.bin", directory);
    for (uint32_t id = 7; id < 41; id++) {
        const user_t account = {.id = id, .player = "PLAYER"};
        remember_user(&account);
    }
    user_t *host = user_by_id(7), *guest = user_by_id(8);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    client_t client = {.fd = pair[0], .kind = LOBBY, .user = host};
    const int peer = pair[1];
    uint8_t edit[5] = {0}, join[24] = {0};
    put_u32(edit + 1, guest->id);
    for (unsigned attempt = 0; attempt < 2; attempt++) {
        assert(lobby(&client, 0x4500, edit, sizeof edit));
        assert(read_reply(peer, 0x4502) == 25 && get_u32(reply) == 0);
        assert(get_u32(reply + 4) == guest->id && reply[8] == 0);
        assert(!strcmp((const char *)reply + 9, guest->player));
    }
    edit[0] = 1;
    assert(lobby(&client, 0x4500, edit, sizeof edit));
    assert(read_reply(peer, 0x4502) == 25 && get_u32(reply) == 0 && reply[8] == 1);
    memset(host->player_lists, 0, sizeof host->player_lists);
    player_lists_load();
    assert(host->player_lists[0][0] == guest->id && !host->player_lists[0][1]);
    assert(host->player_lists[1][0] == guest->id && !host->player_lists[1][1]);

    assert(lobby(&client, 0x4580, edit, 1));
    assert(read_reply(peer, 0x4581) == 4 && get_u32(reply) == 0);
    assert(read_reply(peer, 0x4582) == 58 && get_u32(reply) == guest->id);
    assert(!strcmp((const char *)reply + 4, guest->player) && reply[21] == 1);
    assert(read_reply(peer, 0x4583) == 4 && get_u32(reply) == 0);
    for (int original = 0; original < 2; original++) {
        const uint16_t base = original ? 0x4100 : 0x4900;
        const unsigned first = original ? 412 : 437, stride = original ? 64 : 128;
        assert(lobby(&client, base, NULL, 0));
        assert(read_reply(peer, base + 1) == 1024);
        assert(get_u32(reply + first) == guest->id);
        assert(get_u32(reply + first + stride) == guest->id);
        read_pages(peer, base, original ? 2 : 3);

        client.user = guest;
        uint8_t lookup[4];
        put_u32(lookup, host->id);
        assert(lobby(&client, base + 2, lookup, sizeof lookup));
        assert(read_reply(peer, base + 3) == 512 && get_u32(reply + 4) == host->id);
        assert(get_u32(reply + first - 348) == 0 && get_u32(reply + first - 348 + stride) == 0);
        read_pages(peer, base, original ? 2 : 3);
        client.user = host;
    }

    games[0] = (game_t){.id = 1, .user = host, .original = 1};
    game_count = 1;
    client.user = guest;
    put_u32(join, games[0].id);
    blowfish(join, sizeof join, 0);
    assert(lobby(&client, 0x4320, join, sizeof join));
    assert(read_reply(peer, 0x4321) == 4 && get_u32(reply) == 1);
    client.user = host;
    assert(lobby(&client, 0x4510, edit, sizeof edit));
    assert(read_reply(peer, 0x4512) == 9 && get_u32(reply) == 0);
    assert(reply[4] == 1 && get_u32(reply + 5) == guest->id);
    client.user = guest;
    assert(lobby(&client, 0x4320, join, sizeof join));
    assert(read_reply(peer, 0x4321) == 40 && get_u32(reply) == 0);

    client.user = host;
    edit[0] = 0;
    for (uint32_t id = 9; id <= 40; id++) {
        put_u32(edit + 1, id);
        assert(lobby(&client, 0x4500, edit, sizeof edit));
        const int full = id == 24 || id == 40;
        assert(read_reply(peer, 0x4502) == (full ? 4u : 25u));
        assert(get_u32(reply) == (full ? (uint32_t)-602 : 0));
        if (id == 24) {
            /* Switch to a fresh PO+ session and insert the PO-rejected entry. */
            client.original = 0;
            assert(lobby(&client, 0x4500, edit, sizeof edit));
            assert(read_reply(peer, 0x4502) == 25 && get_u32(reply) == 0);
        }
    }
    snprintf(data_dir, sizeof data_dir, "%s/missing", directory);
    put_u32(edit + 1, guest->id);
    assert(lobby(&client, 0x4510, edit, sizeof edit));
    assert(read_reply(peer, 0x4512) == 4 && get_u32(reply) == UINT32_MAX);
    assert(host->player_lists[0][0] == guest->id);

    close(pair[0]);
    close(pair[1]);
    assert(!unlink(path) && !rmdir(directory));
}
