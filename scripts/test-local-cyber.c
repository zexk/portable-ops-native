/* cc -std=gnu99 -O2 -Wall -Wextra scripts/test-local-cyber.c -o out/test-local-cyber
 * Local Cyber-Survival (server/mpo_server.c in local mode): logins make
 * accounts, PO patrol soldiers become prisoners, instant deployments fight
 * at once. */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main
#include <assert.h>

/* A PO+ team of four, each with a whole record that checks out. */
static void team(cyber_deployment *d) {
    static const char *const names[] = {"DINGO", "NIGHTHAWK", "HAMSTER", "VIPER"};
    memset(d, 0, sizeof *d);
    d->id = 1, d->user = 1, d->plus = 1, d->release = MPO_POP_US;
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *slot = d->team + i * CYBER_SENT_SLOT, *record = slot + CYBER_POP_RECORD_AT;
        slot[1] = 21; /* type 20 + 1 */
        memcpy(slot + 2, names[i], strlen(names[i]));
        slot[18] = 250, slot[20] = 0xd0, slot[21] = 0x07, slot[22] = 80; /* LIFE 250, Stamina 2000, Sense 80 */
        slot[0x2c] = slot[0x2d] = slot[0x2e] = slot[0x2f] = 5;
        put_le32(record + 4, 20);
        memcpy(record + 0x10, names[i], strlen(names[i]));
        put_le32(record + 0x24, 250), put_le32(record + 0x28, 250);
        put_le32(record + 0x2c, 20000), put_le32(record + 0x30, 20000), put_le32(record + 0x34, 80);
        put_le32(record + 0x80, cyber_soldier_crc(record));
    }
}

/* A PO team of four generic soldiers: wire LIFE and Stamina 900, Sense 80. */
static void po_team(cyber_deployment *d) {
    memset(d, 0, sizeof *d);
    d->id = 2, d->user = 1, d->release = MPO_PO_US;
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *slot = d->team + i * CYBER_PO_SENT_SLOT;
        slot[1] = 1, slot[24] = 20;
        memcpy(slot + 2, "SOLDIER", 7);
        slot[18] = slot[20] = 0x84, slot[19] = slot[21] = 0x03, slot[22] = 80;
        slot[0x2c] = slot[0x2d] = slot[0x2e] = slot[0x2f] = 3;
    }
}

/* Whether a downed soldier of the patrol cyber_patrol fields would be taken. */
static int patrol_capturable(int plus) {
    cyber_deployment player, patrol = {.id = local_mode ? UINT32_MAX : 0, .plus = (uint8_t)plus,
                                       .release = plus ? MPO_POP_US : MPO_PO_US};
    if (plus) team(&player);
    else po_team(&player);
    uint8_t *slot = patrol.team;
    slot[1] = plus ? 21 : 1, slot[24] = plus ? 21 : 20;
    if (!cyber_capture(&player, &patrol, slot)) return 0;
    assert(!plus && player.prisoners[0][0] == 3 && cyber_u16(player.prisoners[0] + 24) == 20);
    return 1;
}

/* PO+ patrol battles win but never take prisoners: those wins bring
 * volunteers, one for each win without a prisoner. */
static void plus_patrols(void) {
    unsigned wins = 0;
    for (uint32_t window = 1; window < 400; window++) {
        cyber_deployment player;
        team(&player);
        cyber_patrol(&player, window * CYBER_PERIOD);
        wins += player.wins;
        assert(!player.prisoner_count);
    }
    assert(wins);
}

static int deploy(const char *query, uint32_t *id) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint8_t body[CYBER_SENT_SIZE] = {0}, data[16 + CYBER_SENT_SIZE + 2] = {0};
    cyber_deployment d;
    team(&d);
    put_le32(body, 1), memcpy(body + 4, users[0]->token, 16);
    memcpy(body + CYBER_TEAM_AT, d.team, 4 * CYBER_SENT_SLOT);
    memcpy(data + 16, body, sizeof body);
    hmac_md5(data, body, sizeof body, NULL, 0, NULL, 0);
    mask(data, 16 + sizeof body);
    static char form[8 * sizeof data];
    char *out = form + sprintf(form, "data=");
    for (size_t i = 0; i < 16 + sizeof body; i += 3) {
        const uint32_t word = (uint32_t)data[i] << 16 | (uint32_t)data[i + 1] << 8 | data[i + 2];
        for (unsigned j = 0; j < 4; j++) {
            const char ch = i + (j ? j - 1 : 0) < 16 + sizeof body ? alphabet[(word >> (18 - 6 * j)) & 63] : '=';
            out += ch == '+' ? sprintf(out, "%%2B") : ch == '/' ? sprintf(out, "%%2F") : sprintf(out, "%c", ch);
        }
    }
    static uint8_t request[BUFFER_SIZE];
    const int n = snprintf((char *)request, sizeof request,
                           "POST /us/mpo/cyberval_15/cyb_up.html?%s HTTP/1.0\r\nContent-Length: %zu\r\n\r\n%s", query,
                           strlen(form), form);
    int fds[2];
    assert(n > 0 && !socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    client_t c = {.fd = fds[0], .kind = WEB, .buffer = request, .have = (size_t)n};
    assert(web_input(&c) == 0);
    close(fds[0]);
    static uint8_t raw[1024];
    const int got = (int)recv(fds[1], raw, sizeof raw, MSG_WAITALL);
    close(fds[1]);
    const uint8_t *reply = (const uint8_t *)strstr((char *)raw, "\r\n\r\n") + 4;
    assert(got > 0 && reply - raw + 21 <= got);
    uint8_t answer[21];
    memcpy(answer, reply, sizeof answer);
    mask(answer, sizeof answer);
    *id = get_le32(answer + 17);
    return (int8_t)answer[0];
}

int main(void) {
    char dir[] = "/tmp/mpo-local-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    blowfish_init(CIPHER_KEY, sizeof CIPHER_KEY);

    /* A dedicated server never lets patrol soldiers go. Locally PO takes
     * prisoners, which the game makes anew; PO+ wins bring volunteers. */
    assert(!patrol_capturable(0) && !patrol_capturable(1));
    local_mode = 1;
    assert(patrol_capturable(0) && !patrol_capturable(1));
    plus_patrols();

    /* Any login opens its account, made on first use. */
    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    client_t account_client = {.fd = fds[0], .kind = ACCOUNT, .challenge_length = 16};
    uint8_t proof[32] = {0};
    memcpy(proof, "localsnake", 10);
    blowfish(proof, sizeof proof, 0);
    assert(account(&account_client, 0x3003, proof, sizeof proof));
    assert(account_client.user && !strcmp(account_client.user->name, "LOCALSNAKE") && user_count == 1);
    assert(account(&account_client, 0x3003, proof, sizeof proof) && user_count == 1);
    close(fds[0]), close(fds[1]);

    /* Instant: all battles before the deployment's id comes back. */
    uint32_t id;
    assert(deploy("disc=ULUS10290", &id) == 0 && id);
    assert(cyber_find(1, 1)->battles == 0);
    cyber_find(1, 1)->withdrawn = 1;
    assert(deploy("disc=ULUS10290&instant=1", &id) == 0);
    const cyber_deployment *d = cyber_find(1, 1);
    assert(d->id == id && (d->battles == CYBER_BATTLES || d->next_window == UINT32_MAX) && d->battles > 0);
    local_mode = 0;
    cyber_find(1, 1)->withdrawn = 1;
    assert(deploy("disc=ULUS10290&instant=1", &id) == 0 && cyber_find(1, 1)->battles == 0);

    char path[1200];
    for (const char *name = "accounts.txt"; name; name = !strcmp(name, "accounts.txt") ? "cyber.bin" : NULL) {
        snprintf(path, sizeof path, "%s/%s", dir, name);
        unlink(path);
    }
    assert(!rmdir(dir));
    puts("Local logins, patrol rewards and instant battles passed");
}
