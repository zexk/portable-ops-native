/* cc -std=c99 -O2 scripts/test-soldier-conversion.c -o out/test-soldier-conversion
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

int main(void) {
    assert(sizeof(trade_t) == 2948 && offsetof(trade_t, state) == 952);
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
