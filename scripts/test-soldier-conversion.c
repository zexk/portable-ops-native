/* cc -std=gnu99 -O2 scripts/test-soldier-conversion.c -o out/test-soldier-conversion
 * out/test-soldier-conversion */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main

#include <assert.h>
#include <stddef.h>

static void offer(trade_t *trade, unsigned slot, uint32_t type) {
    memset(trade->records[slot], 0x23, TRADE_RECORD);
    put_le32(trade->records[slot] + 4, type);
}

/* A soldier with LIFE 250, Stamina 50000 (shown 500), Sense 60, handgun
 * at S and career bit 4 (DOCTOR). */
static void soldier(trade_t *trade, unsigned slot, uint32_t type) {
    uint8_t *r = trade->records[slot];
    memset(r, 0, TRADE_RECORD);
    put_le32(r + 4, type), put_le32(r + 0x28, 250), put_le32(r + 0x30, 50000), put_le32(r + 0x34, 60);
    put_le32(r + 0x3c, 1u << 4), r[0x40] = 5, r[0x10] = 'A';
}

static void terms(trade_t *trade, const char *partner, uint32_t life, uint32_t stamina, uint8_t sense,
                  uint8_t skill, uint8_t career) {
    memset(trade->terms, 0, sizeof trade->terms);
    strncpy((char *)trade->terms + 4, partner, 16);
    put_le32(trade->terms + 0x14, life), put_le32(trade->terms + 0x18, stamina);
    trade->terms[0x1d] = sense, trade->terms[0x1e] = skill, trade->terms[0x1f] = career;
}

static void test_conditions(void) {
    trade_t a = {.name = "SNAKE"}, b = {.name = "OCELOT"};
    soldier(&a, 0, 20), soldier(&b, 0, 20);
    terms(&a, "", 200, 500, 60, 1, 5);
    assert(received_type(&a, &b, 0) >= 0 && received_type(&b, &a, 0) >= 0);
    terms(&a, "", 300, 0, 0, 0, 0);
    assert(received_type(&a, &b, 0) < 0 && received_type(&b, &a, 0) < 0);
    terms(&a, "", 0, 600, 0, 0, 0);
    assert(received_type(&a, &b, 0) < 0);
    terms(&a, "", 0, 0, 70, 0, 0);
    assert(received_type(&a, &b, 0) < 0);
    terms(&a, "", 0, 0, 0, 2, 0);
    assert(received_type(&a, &b, 0) < 0);
    terms(&a, "", 0, 0, 0, 0, 4);
    assert(received_type(&a, &b, 0) < 0);
    terms(&a, "", 0, 0, 0, 12, 0);
    assert(received_type(&a, &b, 0) < 0);
    terms(&a, "", 0, 0, 0, 0, 0);
    a.terms[0x1c] = 1; /* USSR male soldiers, types 20 to 23 */
    assert(received_type(&a, &b, 0) >= 0);
    a.terms[0x1c] = 14; /* KGB */
    assert(received_type(&a, &b, 0) < 0);
    assert(soldier_category(MPO_POP_US, 47) == 17 && soldier_category(MPO_POP_JP, 55) == 17); /* high-tech */
    assert(soldier_category(MPO_POP_EU, 50) == 20 && soldier_category(MPO_POP_US, 76) == 20); /* local */
    assert(soldier_category(MPO_POP_JP, 128) == 21 && soldier_category(MPO_RELEASE_UNKNOWN, 47) == 0);
    terms(&a, "ocelot", 0, 0, 0, 0, 0);
    assert(partner_allowed(&a, &b) && partner_allowed(&b, &a));
    terms(&a, "MILLER", 0, 0, 0, 0, 0);
    assert(!partner_allowed(&a, &b) && partner_allowed(&b, &a));

    /* Collecting: a strict offer waits, then comes back untraded. */
    char dir[] = "/tmp/mpo-trade-XXXXXX";
    assert(mkdtemp(dir));
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    user_t snake = {.id = 1, .name = "SNAKE", .player = "SNAKE", .token = "0123456789abcdef"};
    user_t ocelot = {.id = 2, .name = "OCELOT", .player = "OCELOT", .token = "fedcba9876543210"};
    remember_user(&snake), remember_user(&ocelot);
    trade_count = 2;
    trades[0] = (trade_t){.id = 1, .user = 1, .name = "SNAKE", .offered = (uint32_t)time(NULL)};
    trades[1] = (trade_t){.id = 2, .user = 2, .name = "OCELOT", .offered = (uint32_t)time(NULL)};
    soldier(&trades[0], 0, 20), soldier(&trades[1], 0, 20);
    terms(&trades[0], "", 400, 0, 0, 0, 0);
    trades_save();
    trade_count = 0, next_trade = 0;
    trades_load();
    assert(trade_count == 2 && next_trade == 1 && trades[0].terms[0x14] == 400 % 256);
    int fds[2];
    uint8_t body[4 + 16 + 4];
    put_le32(body, 1), memcpy(body + 4, snake.token, 16), put_le32(body + 20, 1);
    for (int round = 0; round < 2; round++) {
        assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
        client_t c = {.fd = fds[0], .kind = WEB};
        uint8_t signed_body[16 + sizeof body];
        memcpy(signed_body + 16, body, sizeof body);
        hmac_md5(signed_body, body, sizeof body, NULL, 0, NULL, 0);
        mask(signed_body, sizeof signed_body);
        /* Base64 without padding, '+' and '/' percent-encoded as in a form. */
        static const char *const A[64] = {
            "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P",
            "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "a", "b", "c", "d", "e", "f",
            "g", "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v",
            "w", "x", "y", "z", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "%2B", "%2F"};
        char form[256] = "data=";
        for (size_t i = 0; i < sizeof signed_body; i += 3) {
            const size_t left = sizeof signed_body - i;
            const uint32_t v = (uint32_t)signed_body[i] << 16 | (left > 1 ? signed_body[i + 1] << 8 : 0) |
                               (left > 2 ? signed_body[i + 2] : 0);
            for (size_t k = 0; k < (left > 2 ? 4u : left + 1); k++)
                strcat(form, A[v >> (18 - 6 * k) & 63]);
        }
        assert(trade_request(&c, "trd_dl.html", form, MPO_RELEASE_UNKNOWN));
        close(fds[0]);
        uint8_t reply[17 + 8 * TRADE_ENTRY];
        const ssize_t got = recv(fds[1], reply, sizeof reply, 0);
        close(fds[1]);
        assert(got > 0);
        if (round == 0) {
            /* Ocelot's LIFE 250 is below Snake's 400: no partner yet. */
            assert(trade_count == 2 && !(trades[0].state & TRADE_SETTLED));
            trades[0].offered -= TRADE_EXPIRY;
        } else {
            assert(trade_count == 1 && trades[0].id == 2 && !(trades[0].state & TRADE_SETTLED));
        }
    }
    char path[1200];
    snprintf(path, sizeof path, "%s/trades.bin", dir);
    assert(!unlink(path) && !rmdir(dir));
    trade_count = 0;
}

int main(void) {
    assert(sizeof(trade_t) == 2984 && offsetof(trade_t, state) == 952 && offsetof(trade_t, terms) == 2948);
    test_conditions();
    assert(web_release("disc=ULJM05261") == MPO_POP_JP);
    assert(web_release("a=1&disc=ULES01003&b=2") == MPO_POP_EU);
    assert(web_release("disc=ULES00645") == MPO_PO_EU);
    assert(web_release("old=1") == MPO_RELEASE_UNKNOWN);

    assert(mpo_soldier_type(MPO_PO_US, MPO_PO_JP, 52) == 52);
    assert(mpo_soldier_type(MPO_PO_EU, MPO_PO_US, 16) == -1);
    assert(mpo_soldier_type(MPO_PO_US, MPO_POP_US, 1) == -1);
    for (mpo_release from = MPO_PO_US; from <= MPO_POP_EU; ++from) {
        for (mpo_release to = MPO_PO_US; to <= MPO_POP_EU; ++to) {
            for (uint32_t type = 0; type < 256; ++type) {
                const int converted = mpo_soldier_type(from, to, type);
                if (converted >= 0)
                    assert(mpo_soldier_type(to, from, (uint32_t)converted) == (int)type);
            }
        }
    }

    trade_t japan = {.state = MPO_POP_JP << TRADE_RELEASE_SHIFT};
    trade_t europe = {.state = MPO_POP_EU << TRADE_RELEASE_SHIFT};
    offer(&japan, 0, 54);
    offer(&europe, 0, 24);
    offer(&japan, 1, 46); /* JP-only retailer character. */
    offer(&europe, 1, 20);
    offer(&japan, 2, 26); /* Empty counterpart. */

    trade_settle(&japan, &europe);
    trade_settle(&europe, &japan);
    assert(trade_release(&japan) == MPO_POP_JP);
    assert(trade_release(&europe) == MPO_POP_EU);
    assert(japan.state & TRADE_SETTLED);
    assert(europe.state & TRADE_SETTLED);
    assert(japan.result[0] == 3 && europe.result[0] == 3);
    assert(!memcmp(japan.result + 17, japan.records[0], TRADE_RECORD));
    assert(!memcmp(europe.result + 17, europe.records[0], TRADE_RECORD));
    const uint8_t *to_japan = japan.result + 4 * TRADE_ENTRY + 17;
    const uint8_t *to_europe = europe.result + 4 * TRADE_ENTRY + 17;
    assert(get_le32(to_japan + 4) == 26);
    assert(get_le32(to_europe + 4) == 58);
    assert(!memcmp(to_japan, europe.records[0], 4));
    assert(!memcmp(to_japan + 8, europe.records[0] + 8, TRADE_RECORD - 8));
    assert(japan.result[TRADE_ENTRY] == 1 && europe.result[TRADE_ENTRY] == 1);
    assert(japan.result[5 * TRADE_ENTRY] == 0 && europe.result[5 * TRADE_ENTRY] == 0);
    assert(japan.result[2 * TRADE_ENTRY] == 1 && japan.result[6 * TRADE_ENTRY] == 0);

    japan.state = 0;
    europe.state = 0;
    trade_settle(&japan, &europe);
    assert(japan.state == 1 && japan.result[0] == 3);
    assert(!memcmp(to_japan, europe.records[0], TRADE_RECORD));
    puts("Regional maps, both trades, unmatched slots and legacy offers passed");
}
