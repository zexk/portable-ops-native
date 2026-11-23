#ifndef MPO_SOLDIER_TYPES_H
#define MPO_SOLDIER_TYPES_H

#include <stdint.h>
#include <string.h>

/* Same-game mappings from the six n01 disc scripts and their model/sound
 * packs. Only reciprocal matches are used for permanent roster transfers.
 * Values are also stored with pending Online Trade offers. */
typedef enum {
    MPO_RELEASE_UNKNOWN = 0,
    MPO_PO_US, MPO_PO_JP, MPO_PO_EU,
    MPO_POP_US, MPO_POP_JP, MPO_POP_EU,
} mpo_release;

static inline mpo_release mpo_release_from_disc(const char *disc) {
    static const char *const discs[] = {
        "", "ULUS10202", "ULJM05193", "ULES00645", "ULUS10290", "ULJM05261", "ULES01003",
    };
    for (unsigned i = 1; i < sizeof discs / sizeof *discs; ++i)
        if (strcmp(disc, discs[i]) == 0)
            return (mpo_release)i;
    return MPO_RELEASE_UNKNOWN;
}

/* -1 means the receiving edition has no confirmed equivalent. */
static inline int mpo_soldier_type(mpo_release source, mpo_release target, uint32_t type) {
    if (source <= MPO_RELEASE_UNKNOWN || source > MPO_POP_EU ||
        target <= MPO_RELEASE_UNKNOWN || target > MPO_POP_EU)
        return -1;
    const int source_plus = source >= MPO_POP_US, target_plus = target >= MPO_POP_US;
    if (source_plus != target_plus)
        return -1;
    if (!source_plus) {
        if (source == target || (source != MPO_PO_EU && target != MPO_PO_EU))
            return type <= (source == MPO_PO_EU ? 57u : 53u) ? (int)type : -1;
        return type <= 45 && type != 16 ? (int)type : -1;
    }

    const unsigned last[] = {121, 134, 82};
    if (type == 18 || type > last[source - MPO_POP_US]) return -1;
    if (source == target) return (int)type;
    if (type <= 45) {
        /* EU swaps two variants that share packs, resolved by script options. */
        if (source == MPO_POP_EU || target == MPO_POP_EU) {
            if (type == 24) return 26;
            if (type == 26) return 24;
        }
        return (int)type;
    }
    const unsigned first[] = {46, 54, 58};
    const unsigned from = first[source - MPO_POP_US], to = first[target - MPO_POP_US];
    const unsigned count = source == MPO_POP_JP || target == MPO_POP_JP ? 23 : 25;
    return type >= from && type - from < count ? (int)(to + type - from) : -1;
}

#endif
