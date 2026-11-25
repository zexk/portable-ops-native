/* cc -std=gnu99 -O2 -Wall -Wextra scripts/test-data-reload.c -o out/test-data-reload */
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

static void serial(client_t *client, int peer, uint16_t value) {
    const uint8_t body[2] = {value >> 8, value};
    assert(lobby(client, 0x4702, body, sizeof body));
    assert(read_reply(peer, 0x4703) == 4 && get_u32(reply) == 0);
}

int main(void) {
    char directory[] = "/tmp/mpo-data-reload-XXXXXX";
    assert(mkdtemp(directory));
    snprintf(data_dir, sizeof data_dir, "%s", directory);
    const user_t account = {.id = 7, .player = "PLAYER"}, other = {.id = 8, .player = "OTHER"};
    remember_user(&account);
    remember_user(&other);
    user_t *user = user_by_id(7);
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    client_t client = {.fd = pair[0], .kind = LOBBY, .user = user};
    const int peer = pair[1];

    /* Each lobby save sends the next serial; an older save sends one at or
     * below the last: 3, 4, then 4 again (the save before), 2, then on. */
    serial(&client, peer, 3);
    serial(&client, peer, 4);
    assert(user->data_reloads == 0);
    serial(&client, peer, 4);
    serial(&client, peer, 2);
    serial(&client, peer, 3);
    assert(user->data_reloads == 2 && user->save_serial == 4);

    user->save_serial = user->data_reloads = 0;
    save_serials_load();
    assert(user->data_reloads == 2 && user->save_serial == 4);

    uint8_t record[1024] = {0};
    player_record(record, user, 0, 1, 1);
    assert((record[434] << 8 | record[435]) == 2);
    memset(record, 0, sizeof record);
    player_record(record + 4, user, 0, 0, 0);
    assert((record[86] << 8 | record[87]) == 2);
    memset(record, 0, sizeof record);
    player_record(record, user, 1, 1, 1);
    assert(!record[434] && !record[435]);
    puts("data reload ok");
    return 0;
}
