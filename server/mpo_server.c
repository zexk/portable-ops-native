/* mpo-server: a server for Metal Gear Solid: Portable Ops+ online play
 * (PROTOCOL.md). One file, C99, POSIX sockets or Winsock, no dependencies.
 *
 * Runs the gate (TCP 5731), account (5732) and lobby (5734) servers, STUN
 * (UDP 3478) and the web pages (HTTP, port 80 by default) in one select()
 * loop. --address is what clients are told to connect to; the default is this
 * host's address on the default route. DIR (default server-data) holds
 * accounts.txt and the operator's content: terms.txt, news.txt, faq.txt,
 * ngwords.txt, banner.bin, weapon_params.bin; any of them may be absent,
 * except that the game will not go on line without a weapon_params.bin. With
 * --game (the game's decrypted executable: EBOOT.ELF from an installed port,
 * or PSP_GAME/SYSDIR/BOOT.BIN) one that changes nothing is made from the
 * game's own defaults.
 *
 * accounts.txt has one account per line: id, login name, password, player
 * name, separated by tabs; a deleted account leaves its id alone on its line.
 * Passwords are stored as given: the login proof is an HMAC keyed by the
 * plain password.
 */
#ifdef _WIN32
#define _CRT_RAND_S
#define FD_SETSIZE 256
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
#define strncasecmp _strnicmp
#define strcasecmp _stricmp
#define make_dir(path) _mkdir(path)
#define SHUT_RDWR SD_BOTH
typedef SOCKET sock_t;
typedef int socklen_t;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#define make_dir(path) mkdir(path, 0755)
#define closesocket close
#define INVALID_SOCKET (-1)
typedef int sock_t;
#endif
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../common/host/soldier_types.h"

#define GATE_PORT 5731
#define ACCOUNT_PORT 5732
#define LOBBY_PORT 5734
#define STUN_PORT 3478
/* The bit SaveMGO's plugin sets on the user id in the lobby join (savempo.hpp). */
#define SAVEMPO_MARK 0x10000000u
#define MAX_CLIENTS 200
#define MAX_CLIENTS_PER_ADDRESS 32 /* a household or LAN party behind one address */
#define BUFFER_SIZE (24 + 65535 + 1)
/* The loop serves everyone in turn, so a peer that stops reading, or reads a
 * trickle, may hold it up this long per turn at most. */
#define SEND_TIMEOUT 5
/* A web request must arrive whole within WEB_IDLE seconds of connecting, its
 * headers within WEB_HEAD bytes. A game connection is closed after GAME_IDLE
 * seconds of silence; the game sends a keepalive (0005) about every 50 s. */
#define WEB_IDLE 20
#define WEB_HEAD 8192
#define GAME_IDLE 600

#ifndef MPO_SERVER_EMBEDDED
static const char USAGE[] =
    "usage: mpo-server [--address PUBLIC_IP] [--web-port PORT] [--data DIR] [--game EBOOT]\n"
    "       mpo-server [--data DIR] adduser NAME PASSWORD PLAYER_NAME\n"
    "\n"
    "Runs the gate (TCP 5731), account (5732) and lobby (5734) servers, STUN\n"
    "(UDP 3478) and the web pages. DIR (default server-data) holds accounts.txt\n"
    "and the operator's content: terms.txt, news.txt (blocks separated by blank\n"
    "lines, each \"date | title\" then the body), faq.txt, ngwords.txt,\n"
    "banner.bin and weapon_params.bin, which the game needs to go on line;\n"
    "--game EBOOT makes a neutral one from the game's decrypted executable.\n"
    "Point a client at it with <PREFIX>_ONLINE_SERVER=host[:web port].\n";
#endif

static const uint8_t MASK[4] = {0x5a, 0x70, 0x85, 0xaf};
static const uint8_t MAC_KEY[] = "Z7/biJ46TzGF-8yx";
/* The game's Blowfish key (EBOOT 0x16d998, 56 bytes). */
static const uint8_t CIPHER_KEY[56] = {
    0x53, 0x7e, 0xf9, 0x41, 0xc6, 0x27, 0x3a, 0x8b, 0xdd, 0x0c, 0x65, 0x4c, 0xa5, 0x16,
    0x94, 0xb1, 0x20, 0x72, 0xed, 0x41, 0xb9, 0x48, 0xb6, 0x18, 0x0f, 0x98, 0x43, 0x46,
    0xfc, 0xb7, 0x09, 0x72, 0x65, 0xcb, 0x4a, 0x37, 0x98, 0x5b, 0x1a, 0xc8, 0xdf, 0xed,
    0x51, 0x27, 0x10, 0x3f, 0x77, 0x0e, 0xc0, 0xa9, 0x16, 0x5c, 0xd9, 0x38, 0xe4, 0xf2,
};

/* Set while a game opens the server inside itself (mpo_local_open): a
 * failure returns there instead of ending the program. */
static jmp_buf *die_jump;

static void stop(void) {
    if (die_jump)
        longjmp(*die_jump, 1);
    exit(1);
}

static void die(const char *what) {
    perror(what);
    stop();
}

static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v;
}

static void put_u16(uint8_t *p, uint16_t v) {
    p[0] = v >> 8, p[1] = v;
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24;
}

static uint32_t get_le32(const uint8_t *p) {
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* memcmp for secrets: the time taken does not depend on where they differ. */
static int same_bytes(const void *a, const void *b, size_t n) {
    const volatile uint8_t *x = a, *y = b;
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++)
        d |= x[i] ^ y[i];
    return d == 0;
}

/* Client text for the log: control characters become '?'. */
static const char *printable(const char *text) {
    static char out[256];
    size_t n = 0;
    for (; text[n] && n < sizeof out - 1; n++)
        out[n] = iscntrl((unsigned char)text[n]) ? '?' : text[n];
    out[n] = 0;
    return out;
}

/* An unknown message's payload for the log: its start, as anyone may send one. */
static void print_payload(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n && i < 64; i++)
        printf("%02x", p[i]);
    if (n > 64)
        printf("... (%zu bytes)", n);
    printf("\n");
}

/* A NUL-terminated field of `size` bytes in a zeroed buffer. */
static void put_fixed(uint8_t *dst, const char *text, size_t size) {
    size_t n = strlen(text);
    memcpy(dst, text, n < size - 1 ? n : size - 1);
}

static void random_bytes(uint8_t *out, size_t n) {
#ifdef _WIN32
    for (size_t i = 0; i < n; i++) {
        unsigned v;
        rand_s(&v);
        out[i] = (uint8_t)v;
    }
#else
    static FILE *f; /* kept open: one open per login otherwise */
    if (!f && (f = fopen("/dev/urandom", "rb")))
        setvbuf(f, NULL, _IONBF, 0); /* no random bytes left in a buffer */
    if (!f || fread(out, 1, n, f) != n)
        die("/dev/urandom");
#endif
}

/* --- MD5 (RFC 1321) and HMAC-MD5 ------------------------------------------ */

static const uint32_t MD5_K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
};
static const uint8_t MD5_R[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};

typedef struct {
    uint32_t h[4];
    uint64_t length;
    uint8_t block[64];
} md5_t;

static void md5_block(uint32_t h[4], const uint8_t *p) {
    uint32_t w[16], a = h[0], b = h[1], c = h[2], d = h[3];
    for (int i = 0; i < 16; i++)
        w[i] = get_le32(p + 4 * i);
    for (int i = 0; i < 64; i++) {
        uint32_t f;
        int g;
        if (i < 16)
            f = (b & c) | (~b & d), g = i;
        else if (i < 32)
            f = (d & b) | (~d & c), g = (5 * i + 1) & 15;
        else if (i < 48)
            f = b ^ c ^ d, g = (3 * i + 5) & 15;
        else
            f = c ^ (b | ~d), g = (7 * i) & 15;
        f += a + MD5_K[i] + w[g];
        int r = MD5_R[(i >> 4) * 4 + (i & 3)];
        a = d, d = c, c = b, b += f << r | f >> (32 - r);
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d;
}

static void md5_init(md5_t *m) {
    m->h[0] = 0x67452301, m->h[1] = 0xefcdab89, m->h[2] = 0x98badcfe, m->h[3] = 0x10325476;
    m->length = 0;
}

static void md5_update(md5_t *m, const void *data, size_t n) {
    const uint8_t *p = data;
    while (n--) {
        m->block[m->length++ % 64] = *p++;
        if (m->length % 64 == 0)
            md5_block(m->h, m->block);
    }
}

static void md5_final(md5_t *m, uint8_t out[16]) {
    uint64_t bits = m->length * 8;
    uint8_t byte = 0x80;
    md5_update(m, &byte, 1);
    byte = 0;
    while (m->length % 64 != 56)
        md5_update(m, &byte, 1);
    for (int i = 0; i < 8; i++) {
        byte = (uint8_t)(bits >> (8 * i));
        md5_update(m, &byte, 1);
    }
    for (int i = 0; i < 16; i++)
        out[i] = (uint8_t)(m->h[i / 4] >> (8 * (i % 4)));
}

/* HMAC-MD5 under the game's key over the concatenation a + b + c. */
static void hmac_md5(uint8_t out[16], const void *a, size_t an, const void *b, size_t bn,
                     const void *c, size_t cn) {
    uint8_t pad[64];
    md5_t m;
    memset(pad, 0x36, 64);
    for (int i = 0; i < 16; i++)
        pad[i] ^= MAC_KEY[i];
    md5_init(&m);
    md5_update(&m, pad, 64);
    md5_update(&m, a, an);
    md5_update(&m, b, bn);
    md5_update(&m, c, cn);
    md5_final(&m, out);
    memset(pad, 0x5c, 64);
    for (int i = 0; i < 16; i++)
        pad[i] ^= MAC_KEY[i];
    md5_init(&m);
    md5_update(&m, pad, 64);
    md5_update(&m, out, 16);
    md5_final(&m, out);
}

/* --- Blowfish (Schneier, 1993), ECB, each 8-byte block as two big-endian
 * words. The initial P-array and S-boxes are the fractional hexadecimal
 * digits of pi, computed at startup by Machin's formula. ------------------- */

static uint32_t bf_p[18], bf_s[4][256];

static void big_div(uint32_t *a, int n, uint32_t d) {
    uint64_t rest = 0;
    for (int i = 0; i < n; i++) {
        uint64_t v = rest << 32 | a[i];
        a[i] = (uint32_t)(v / d), rest = v % d;
    }
}

static void big_add(uint32_t *a, const uint32_t *b, int n, int subtract) {
    uint64_t carry = 0;
    for (int i = n - 1; i >= 0; i--) {
        uint64_t v = subtract ? (uint64_t)a[i] - b[i] - carry : (uint64_t)a[i] + b[i] + carry;
        a[i] = (uint32_t)v, carry = subtract ? v >> 63 : v >> 32;
    }
}

/* atan(1/x) as a fixed-point number: word 0 is the integer part. */
static void arctan_inverse(uint32_t *total, int n, uint32_t x) {
    uint32_t *term = calloc(n, 4), *part = malloc(n * 4);
    memset(total, 0, n * 4);
    term[0] = 1;
    big_div(term, n, x);
    for (uint32_t k = 1, subtract = 0;; k += 2, subtract ^= 1) {
        int zero = 1;
        for (int i = 0; i < n && zero; i++)
            zero = !term[i];
        if (zero)
            break;
        memcpy(part, term, n * 4);
        big_div(part, n, k);
        big_add(total, part, n, subtract);
        big_div(term, n, x * x);
    }
    free(term);
    free(part);
}

static void bf_encrypt(uint32_t *l, uint32_t *r);

static void blowfish_init(const uint8_t *key, size_t key_length) {
    enum { WORDS = 18 + 4 * 256, N = WORDS + 3 }; /* integer word, two guard words */
    uint32_t *a = malloc(N * 4), *b = malloc(N * 4);
    arctan_inverse(a, N, 5);
    arctan_inverse(b, N, 239);
    /* pi = 16 atan(1/5) - 4 atan(1/239) */
    for (int i = 0; i < 2; i++)
        big_add(a, a, N, 0);
    big_add(a, b, N, 1);
    big_add(a, a, N, 0);
    big_add(a, a, N, 0);
    memcpy(bf_p, a + 1, sizeof bf_p);
    memcpy(bf_s, a + 1 + 18, sizeof bf_s);
    free(a);
    free(b);
    for (int i = 0; i < 18; i++) {
        uint32_t word = 0;
        for (int j = 0; j < 4; j++)
            word = word << 8 | key[(i * 4 + j) % key_length];
        bf_p[i] ^= word;
    }
    uint32_t l = 0, r = 0;
    for (int i = 0; i < 18; i += 2)
        bf_encrypt(&l, &r), bf_p[i] = l, bf_p[i + 1] = r;
    for (int box = 0; box < 4; box++)
        for (int i = 0; i < 256; i += 2)
            bf_encrypt(&l, &r), bf_s[box][i] = l, bf_s[box][i + 1] = r;
}

static uint32_t bf_f(uint32_t x) {
    return ((bf_s[0][x >> 24] + bf_s[1][x >> 16 & 255]) ^ bf_s[2][x >> 8 & 255]) + bf_s[3][x & 255];
}

static void bf_encrypt(uint32_t *l, uint32_t *r) {
    uint32_t left = *l, right = *r, t;
    for (int i = 0; i < 16; i++)
        left ^= bf_p[i], right ^= bf_f(left), t = left, left = right, right = t;
    *l = right ^ bf_p[17], *r = left ^ bf_p[16];
}

static void bf_decrypt(uint32_t *l, uint32_t *r) {
    uint32_t left = *l, right = *r, t;
    for (int i = 17; i > 1; i--)
        left ^= bf_p[i], right ^= bf_f(left), t = left, left = right, right = t;
    *l = right ^ bf_p[0], *r = left ^ bf_p[1];
}

/* Whole blocks in place; a trailing partial block is left as it is. */
static void blowfish(uint8_t *data, size_t n, int decrypt) {
    for (size_t at = 0; at + 8 <= n; at += 8) {
        uint32_t l = get_u32(data + at), r = get_u32(data + at + 4);
        (decrypt ? bf_decrypt : bf_encrypt)(&l, &r);
        put_u32(data + at, l), put_u32(data + at + 4, r);
    }
}

/* --- Data directory ------------------------------------------------------- */

static char data_dir[1024] = "server-data";
static char address[64];
/* Run inside a game for its own Cyber-Survival (mpo_local_open): any login
 * makes or opens its account, patrol soldiers can be taken prisoner, and a
 * deployment may ask for its battles at once. */
static int local_mode;

/* The whole of DIR/name, NUL-terminated, or NULL. */
static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    size_t capacity = 4096, n = 0, got;
    uint8_t *data = malloc(capacity + 1), *grown;
    while (data && (got = fread(data + n, 1, capacity - n, f)) > 0)
        if ((n += got) == capacity) {
            if (!(grown = realloc(data, (capacity *= 2) + 1)))
                free(data);
            data = grown;
        }
    fclose(f);
    if (!data)
        return NULL;
    data[n] = 0;
    if (size)
        *size = n;
    return data;
}

static uint8_t *content(const char *name, size_t *size) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", data_dir, name);
    return read_file(path, size);
}

static void make_dirs(char *path) {
    for (char *p = path + 1;; p++) {
        if (*p == '/' || *p == '\\' || !*p) {
            char c = *p;
            *p = 0;
            int failed = make_dir(path) && errno != EEXIST;
            if (!(*p = c)) {
                if (failed)
                    die(path);
                break;
            }
        }
    }
}

enum { CYBER_SCORE_BUCKETS = 5 };
enum { MATCH_ALL_RULES = 5, MATCH_BOARDS = 6 };
enum { MATCH_TOTAL, MATCH_WEEK, MATCH_REAL, MATCH_VIRTUAL, MATCH_TERMS };
enum { PLAYER_LISTS = 2, PLAYER_LIST_MAX = 32 };

typedef struct {
    uint32_t period, battles, wins, losses;
} cyber_score;

typedef struct {
    uint32_t uploads, kills, deaths, teammate_kills, seconds, fulton, white_flags, vs_rating;
    uint32_t rounds, wins;
    int32_t game_score;
} match_score;

typedef struct {
    uint32_t week;
    match_score scores[MATCH_TERMS][MATCH_BOARDS];
} match_history;

typedef struct {
    uint32_t id;
    char name[17], password[65], player[17], token[17];
    cyber_score cyber[2][CYBER_SCORE_BUCKETS];
    match_history matches[2];  /* ORIGINAL and + pools */
    uint32_t player_lists[PLAYER_LISTS][PLAYER_LIST_MAX];
    uint32_t save_serial;   /* PO+ save serial last reported (4702) plus one; 0 for none */
    uint32_t data_reloads;  /* reports at or below the one before: an older save put back */
    int deleted;  /* by its owner; kept while connections may point at it */
} user_t;

/* Connections keep user pointers while the web server registers new users. */
static user_t **users;
static int user_count;
static uint32_t next_id = 1;

static void remember_user(const user_t *account) {
    user_t **list = realloc(users, (user_count + 1) * sizeof *users);
    user_t *user = malloc(sizeof *user);
    if (!list || !user)
        die("accounts");
    users = list;
    *user = *account;
    users[user_count++] = user;
    if (user->id >= next_id)
        next_id = user->id + 1;
}

static void load_accounts(void) {
    char path[1200], line[256];
    snprintf(path, sizeof path, "%s/accounts.txt", data_dir);
    FILE *f = fopen(path, "r");
    if (!f && errno == ENOENT)
        return;
    if (!f)
        die(path);
    while (fgets(line, sizeof line, f)) {
        user_t u = {0};
        const int fields = sscanf(line, "%u\t%16[^\t\n]\t%64[^\t\n]\t%16[^\t\r\n]", &u.id, u.name,
                                  u.password, u.player);
        /* A line with only an id is a deleted account: its id stays taken. */
        if (fields >= 1 && u.id >= next_id)
            next_id = u.id + 1;
        if (fields == 4)
            remember_user(&u);
    }
    int failed = ferror(f);
    if (fclose(f) || failed)
        die(path);
}

static user_t *user_by_name(const char *name) {
    for (int i = 0; i < user_count; i++)
        if (!users[i]->deleted && !strcasecmp(users[i]->name, name))
            return users[i];
    return NULL;
}

static int account_field(const char *value, size_t min, size_t max) {
    size_t n = strlen(value);
    if (n < min || n > max || isspace((unsigned char)value[0]))
        return 0;
    for (size_t i = 0; i < n; i++)
        if (iscntrl((unsigned char)value[i]))
            return 0;
    return 1;
}

static FILE *open_private_part(const char *path, char *part, size_t capacity) {
#ifdef _WIN32
    snprintf(part, capacity, "%s.part", path);
    return fopen(part, "wb");
#else
    snprintf(part, capacity, "%s.XXXXXX", path);
    int fd = mkstemp(part);
    FILE *f = fd < 0 ? NULL : fdopen(fd, "wb");
    if (fd >= 0 && !f) {
        close(fd);
        remove(part);
    }
    return f;
#endif
}

static int write_account(FILE *f, const user_t *user) {
    if (user->deleted)
        return fprintf(f, "%u\n", user->id) >= 0;
    return fprintf(f, "%u\t%s\t%s\t%s\n", user->id, user->name, user->password, user->player) >= 0;
}

/* Rewrites accounts.txt with this account's line replaced, or appended for a
 * new account. Every other line, comments included, is kept as it was. */
static int save_account(const user_t *user) {
    char path[1200], part[1210], line[1024];
    snprintf(path, sizeof path, "%s/accounts.txt", data_dir);
    FILE *previous = fopen(path, "rb");
    if (!previous && errno != ENOENT)
        return 0;
    FILE *f = open_private_part(path, part, sizeof part);
    if (!f) {
        if (previous)
            fclose(previous);
        return 0;
    }
    int ok = 1, found = 0;
    char last = '\n';
    /* ponytail: copy the small flat file per change. Move accounts to a
     * database if registration throughput or multiple writers matter. */
    if (previous) {
        while (ok && fgets(line, sizeof line, previous)) {
            unsigned id;
            if (!found && sscanf(line, "%u", &id) == 1 && id == user->id)
                ok = found = write_account(f, user);
            else
                ok = fputs(line, f) >= 0, last = line[strlen(line) - 1];
        }
        if (ferror(previous))
            ok = 0;
        fclose(previous);
    }
    if (ok && !found && last != '\n')
        ok = fputc('\n', f) != EOF;
    if (ok && !found)
        ok = write_account(f, user);
    if (fclose(f))
        ok = 0;
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(part, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
        ok = rename(part, path) == 0;
#endif
    }
    if (!ok)
        remove(part);
    return ok;
}

/* The game's replies to reguser.html, deluser.html and chgpswd.html: a
 * decimal status (ntmenu2 +0x3E46C in PO+ US 1.01). The stage's tables
 * (+0x76204, +0x762E0, +0x76388) turn it into a message id and the engine's
 * range table (0x12B77C) into minifont.fcx text; PO 1.02 has the same
 * tables. Statuses not listed here show "Failed to create account.",
 * "Failed to delete account." or "Failed to change password.". */
enum account_status {
    ACCOUNT_OK = 0,
    ACCOUNT_FAILED = 1,          /* delete and change password */
    REGISTER_BAD_LOGIN = 1,      /* "Your account ID is too short." */
    REGISTER_BAD_PASSWORD = 2,   /* "Your password is too short." */
    REGISTER_BAD_PLAYER = 3,     /* "Your player name is too short." */
    REGISTER_FAILED = 9,         /* "Failed to create account." */
    ACCOUNT_WRONG_PASSWORD = 10, /* "...does not match the account ID." */
    REGISTER_LOGIN_TAKEN = 11,
    REGISTER_PLAYER_TAKEN = 12,
};

static enum account_status register_user(const char *login, const char *password, const char *nickname,
                                         int from_game) {
    if (!account_field(login, from_game ? 3 : 1, from_game ? 15 : 16))
        return REGISTER_BAD_LOGIN;
    if (!account_field(password, 6, from_game ? 15 : 64))
        return REGISTER_BAD_PASSWORD;
    if (!account_field(nickname, from_game ? 3 : 1, from_game ? 15 : 16))
        return REGISTER_BAD_PLAYER;
    if (from_game && !strcasecmp(login, nickname))
        return REGISTER_FAILED;
    if (user_by_name(login))
        return REGISTER_LOGIN_TAKEN;
    if (from_game)
        for (int i = 0; i < user_count; i++)
            if (!users[i]->deleted && !strcasecmp(users[i]->player, nickname))
                return REGISTER_PLAYER_TAKEN;
    /* The game's keyboard sends names in capitals. */
    user_t user = {.id = next_id};
    for (size_t i = 0; login[i]; i++)
        user.name[i] = (char)toupper((unsigned char)login[i]);
    for (size_t i = 0; nickname[i]; i++)
        user.player[i] = (char)toupper((unsigned char)nickname[i]);
    strcpy(user.password, password);
    if (!next_id || !save_account(&user)) {
        fputs("cannot save accounts.txt\n", stderr);
        return REGISTER_FAILED;
    }
    remember_user(&user);
    printf("added %s\n", user.name);
    return ACCOUNT_OK;
}

static user_t *user_by_id(uint32_t id) {
    for (int i = 0; i < user_count; i++)
        if (!users[i]->deleted && users[i]->id == id)
            return users[i];
    return NULL;
}

/* The session token from the account login. A user without one (no login
 * since the server started) matches nothing, not 16 zero bytes. */
static int token_matches(const user_t *user, const uint8_t *token) {
    return user && user->token[0] && same_bytes(user->token, token, 16);
}

/* Failed logins and password checks, and new accounts, per address: past
 * AUTH_LIMIT within AUTH_WINDOW seconds, the address is refused until the
 * window ends. Slows password guessing and account spam. */
#define AUTH_LIMIT 10
#define AUTH_WINDOW 600
static struct {
    char ip[16];
    time_t start;
    unsigned count;
} auth_events[64];

/* The address's counter; a new one, in place of the oldest, only when `add`,
 * so checks alone never push a blocked address out. */
static unsigned *auth_counter(const char *ip, int add) {
    const time_t now = time(NULL);
    size_t oldest = 0;
    for (size_t i = 0; i < sizeof auth_events / sizeof *auth_events; i++) {
        if (!strcmp(auth_events[i].ip, ip)) {
            if (now - auth_events[i].start >= AUTH_WINDOW)
                auth_events[i].start = now, auth_events[i].count = 0;
            return &auth_events[i].count;
        }
        if (auth_events[i].start < auth_events[oldest].start)
            oldest = i;
    }
    if (!add)
        return NULL;
    snprintf(auth_events[oldest].ip, sizeof auth_events[oldest].ip, "%s", ip);
    auth_events[oldest].start = now, auth_events[oldest].count = 0;
    return &auth_events[oldest].count;
}

static int auth_blocked(const char *ip) {
    const unsigned *count = auth_counter(ip, 0);
    return count && *count >= AUTH_LIMIT;
}

static void auth_note(const char *ip) {
    ++*auth_counter(ip, 1);
}

/* Deletes the account, or with a new password changes it. A deleted account
 * keeps its id in accounts.txt, so it is never given out again; its other
 * records are left behind and ignored. */
static enum account_status change_account(const char *login, const char *password, const char *new_password) {
    user_t *user = user_by_name(login);
    if (!user || strlen(user->password) != strlen(password) ||
        !same_bytes(user->password, password, strlen(password)))
        return ACCOUNT_WRONG_PASSWORD;
    if (new_password && !account_field(new_password, 6, 15))
        return ACCOUNT_FAILED;
    user_t before = *user;
    memset(user->token, 0, sizeof user->token); /* sessions end with the old password */
    if (new_password) {
        strcpy(user->password, new_password);
    } else {
        user->deleted = 1;
        memset(user->cyber, 0, sizeof user->cyber);
        memset(user->matches, 0, sizeof user->matches);
        memset(user->player_lists, 0, sizeof user->player_lists);
    }
    if (!save_account(user)) {
        *user = before;
        fputs("cannot save accounts.txt\n", stderr);
        return ACCOUNT_FAILED;
    }
    printf("%s %s\n", new_password ? "new password for" : "deleted", user->name);
    return ACCOUNT_OK;
}

static int replace_file(const char *temporary, const char *path) {
#ifdef _WIN32
    return MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return rename(temporary, path) == 0;
#endif
}

static int write_private_blob(const char *path, const uint8_t *bytes, size_t size) {
    char part[1210];
    FILE *f = open_private_part(path, part, sizeof part);
    if (!f) return 0;
    int ok = fwrite(bytes, 1, size, f) == size;
    if (fclose(f)) ok = 0;
    if (ok) ok = replace_file(part, path);
    if (!ok) remove(part);
    return ok;
}

static int read_blob(const char *path, uint8_t *out, size_t size) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    const int ok = fread(out, 1, size, f) == size && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    return ok;
}

static int player_lists_save(void) {
    char path[1200], part[1210];
    snprintf(path, sizeof path, "%s/player-lists.bin", data_dir);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    if (!f) return 0;
    int ok = fwrite("MPL\1", 4, 1, f) == 1;
    for (int i = 0; i < user_count && ok; i++) {
        const user_t *user = users[i];
        if (!user->player_lists[0][0] && !user->player_lists[1][0]) continue;
        uint8_t row[4 + PLAYER_LISTS * PLAYER_LIST_MAX * 4];
        put_le32(row, user->id);
        for (unsigned list = 0; list < PLAYER_LISTS; list++)
            for (unsigned j = 0; j < PLAYER_LIST_MAX; j++)
                put_le32(row + 4 + 4 * (list * PLAYER_LIST_MAX + j), user->player_lists[list][j]);
        ok = fwrite(row, sizeof row, 1, f) == 1;
    }
    if (fclose(f)) ok = 0;
    if (ok) ok = replace_file(part, path);
    if (!ok) remove(part);
    return ok;
}

/* PO+ sends 4702 with its save serial (link variable 0x2AFC): a new game
 * zeroes it, the lobby raises it by one before each save and sends it once
 * that save is written. A serial at or below the last one received means an
 * older save was put back, which the player record shows as Data Reload. */
static int save_serials_save(void) {
    char path[1200], part[1210];
    snprintf(path, sizeof path, "%s/save-serials.bin", data_dir);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    if (!f) return 0;
    int ok = fwrite("MSS\1", 4, 1, f) == 1;
    for (int i = 0; i < user_count && ok; i++) {
        const user_t *user = users[i];
        if (!user->save_serial) continue;
        uint8_t row[12];
        put_le32(row, user->id);
        put_le32(row + 4, user->save_serial);
        put_le32(row + 8, user->data_reloads);
        ok = fwrite(row, sizeof row, 1, f) == 1;
    }
    if (fclose(f)) ok = 0;
    if (ok) ok = replace_file(part, path);
    if (!ok) remove(part);
    return ok;
}

static void save_serials_load(void) {
    char path[1200];
    snprintf(path, sizeof path, "%s/save-serials.bin", data_dir);
    FILE *f = fopen(path, "rb");
    if (!f && errno == ENOENT) return;
    if (!f) die(path);
    uint8_t header[4], row[12];
    int ok = fread(header, sizeof header, 1, f) == 1 && !memcmp(header, "MSS\1", 4);
    size_t n;
    while (ok && (n = fread(row, 1, sizeof row, f)) != 0) {
        if (n != sizeof row) {
            ok = 0;
            break;
        }
        user_t *user = user_by_id(get_le32(row));
        if (!user) continue;
        user->save_serial = get_le32(row + 4);
        user->data_reloads = get_le32(row + 8);
    }
    if (ferror(f)) ok = 0;
    fclose(f);
    if (!ok) {
        fprintf(stderr, "invalid save serials in %s\n", path);
        stop();
    }
}

static void player_lists_load(void) {
    char path[1200];
    snprintf(path, sizeof path, "%s/player-lists.bin", data_dir);
    FILE *f = fopen(path, "rb");
    if (!f && errno == ENOENT) return;
    if (!f) die(path);
    uint8_t header[4], row[4 + PLAYER_LISTS * PLAYER_LIST_MAX * 4];
    int ok = fread(header, sizeof header, 1, f) == 1 && !memcmp(header, "MPL\1", 4);
    size_t n;
    while (ok && (n = fread(row, 1, sizeof row, f)) != 0) {
        if (n != sizeof row) {
            ok = 0;
            break;
        }
        user_t *user = user_by_id(get_le32(row));
        if (!user) continue;
        for (unsigned list = 0; list < PLAYER_LISTS; list++) {
            unsigned count = 0;
            for (unsigned j = 0; j < PLAYER_LIST_MAX; j++) {
                const uint32_t id = get_le32(row + 4 + 4 * (list * PLAYER_LIST_MAX + j));
                if (id && user_by_id(id)) user->player_lists[list][count++] = id;
            }
        }
    }
    if (ferror(f)) ok = 0;
    fclose(f);
    if (!ok) {
        fprintf(stderr, "invalid player lists in %s\n", path);
        stop();
    }
}

static int match_scores_save(void) {
    char path[1200], part[1210];
    snprintf(path, sizeof path, "%s/match-stats.bin", data_dir);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    if (!f) return 0;
    int ok = fwrite("MPS\5", 4, 1, f) == 1;
    for (int i = 0; i < user_count && ok; i++) {
        const user_t *user = users[i];
        for (unsigned pool = 0; pool < 2 && ok; pool++) {
            const match_history *history = &user->matches[pool];
            for (unsigned term = 0; term < MATCH_TERMS && ok; term++)
                for (unsigned rule = 0; rule < MATCH_BOARDS && ok; rule++) {
                    const match_score *score = &history->scores[term][rule];
                    if (!score->uploads) continue;
                    uint8_t row[53];
                    put_le32(row, user->id);
                    row[4] = (uint8_t)pool, row[5] = (uint8_t)term, row[6] = (uint8_t)rule;
                    put_le32(row + 7, term == MATCH_WEEK ? history->week : 0);
                    put_le32(row + 11, score->uploads);
                    put_le32(row + 15, score->kills);
                    put_le32(row + 19, score->deaths);
                    put_le32(row + 23, score->teammate_kills);
                    put_le32(row + 27, score->seconds);
                    put_le32(row + 31, score->fulton);
                    put_le32(row + 35, score->white_flags);
                    row[39] = (uint8_t)score->vs_rating;
                    row[40] = (uint8_t)(score->vs_rating >> 8);
                    put_le32(row + 41, score->rounds);
                    put_le32(row + 45, score->wins);
                    put_le32(row + 49, (uint32_t)score->game_score);
                    ok = fwrite(row, sizeof row, 1, f) == 1;
                }
        }
    }
    if (fclose(f)) ok = 0;
    if (ok) ok = replace_file(part, path);
    if (!ok) remove(part);
    return ok;
}

static void match_scores_load(void) {
    char path[1200];
    snprintf(path, sizeof path, "%s/match-stats.bin", data_dir);
    FILE *f = fopen(path, "rb");
    if (!f && errno == ENOENT) return;
    if (!f) die(path);
    uint8_t header[4] = {0}, row[53];
    int ok = fread(header, sizeof header, 1, f) == 1 && !memcmp(header, "MPS", 3) &&
             header[3] >= 1 && header[3] <= 5;
    const int legacy = header[3] == 1;
    const size_t row_sizes[] = {25, 31, 39, 41, sizeof row};
    const size_t row_size = ok ? row_sizes[header[3] - 1] : 0;
    const unsigned terms = header[3] >= 5 ? MATCH_TERMS : MATCH_WEEK + 1;
    size_t n;
    while (ok && (n = fread(row, 1, row_size, f)) != 0) {
        if (n != row_size || row[4] > 1 || (!legacy && (row[5] >= terms || row[6] >= MATCH_BOARDS))) {
            ok = 0;
            break;
        }
        user_t *user = user_by_id(get_le32(row));
        if (!user) continue;
        match_history *history = &user->matches[row[4]];
        const unsigned term = legacy ? 0 : row[5], rule = legacy ? MATCH_ALL_RULES : row[6];
        if (term == MATCH_WEEK) history->week = get_le32(row + 7);
        const uint8_t *values = row + (legacy ? 5 : 11);
        match_score *score = &history->scores[term][rule];
        *score = (match_score){
            .uploads = get_le32(values), .kills = get_le32(values + 4), .deaths = get_le32(values + 8),
            .teammate_kills = get_le32(values + 12), .seconds = get_le32(values + 16),
        };
        if (header[3] >= 3) {
            score->fulton = get_le32(values + 20);
            score->white_flags = get_le32(values + 24);
        }
        if (header[3] >= 4) score->vs_rating = row[39] | (uint32_t)row[40] << 8;
        if (header[3] >= 5) {
            score->rounds = get_le32(row + 41);
            score->wins = get_le32(row + 45);
            score->game_score = (int32_t)get_le32(row + 49);
        }
    }
    if (ferror(f)) ok = 0;
    fclose(f);
    if (!ok) {
        fprintf(stderr, "invalid match statistics in %s\n", path);
        stop();
    }
}

/* --- Weapon parameters ------------------------------------------------------ */

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t crc = 0xFFFFFFFF;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = crc >> 1 ^ (0xEDB88320 & -(crc & 1));
    }
    return ~crc;
}

/* The keystream the game decrypts weapon_params.bin's sections with (the
 * online menu stage, set up at 0x8b182dc, applied at 0x8b18308); it is its own
 * inverse. `key` is the file's three header words at 8. */
static void weapon_params_cipher(uint8_t *data, size_t n, const uint8_t *key) {
    uint32_t a = get_le32(key) ^ get_le32(key + 4), c = get_le32(key + 8);
    uint32_t state = a | (a ^ 0x6576) << 16, step = a * c;
    for (size_t at = 0; at + 4 <= n; at += 4) {
        put_le32(data + at, get_le32(data + at) ^ state);
        state = state * 0x02E90EDD + step;
    }
}

/* A weapon_params.bin that leaves the game as it is. The game reads five
 * sections, each {size, CRC-32 of the plain data, offset} from 0x14, after the
 * magic 0x00ed617a, a zero word and a 12-byte key. Four are copied to override
 * buffers with their size, so empty ones override nothing. The fifth is copied
 * over a 0xd0-byte table whatever its size (EBOOT 0xa1cdc), so it carries
 * that table as the executable has it: 0x3f90 into the data segment (US). */
static void make_weapon_params(const char *executable) {
    char path[1200];
    snprintf(path, sizeof path, "%s/weapon_params.bin", data_dir);
    FILE *out = fopen(path, "rb");
    if (out) {
        fclose(out);
        return;
    }
    size_t size;
    uint8_t *exe = read_file(executable, &size);
    if (!exe)
        die(executable);
    uint32_t phoff = size >= 0x20 ? get_le32(exe + 0x1C) : 0;
    uint32_t data = size >= phoff + 40 ? get_le32(exe + phoff + 32 + 4) : 0; /* second header's p_offset */
    if (!phoff || (uint64_t)data + 0x3F90 + 0xD0 > size) {
        fprintf(stderr, "%s: not the game's executable\n", executable);
        stop();
    }
    enum { HEADER = 0x14 + 6 * 12, TABLE = 0xD0 };
    uint8_t file[HEADER + TABLE] = {0};
    put_le32(file, 0x00ED617A);
    memcpy(file + 8, "NEUTRAL", 7);
    for (int i = 0; i < 6; i++)
        put_le32(file + 0x14 + 12 * i + 8, i < 5 ? HEADER : HEADER + TABLE);
    memcpy(file + HEADER, exe + data + 0x3F90, TABLE);
    put_le32(file + 0x14 + 12 * 4, TABLE);
    put_le32(file + 0x14 + 12 * 4 + 4, crc32(file + HEADER, TABLE));
    weapon_params_cipher(file + HEADER, TABLE, file + 8);
    free(exe);
    if (!(out = fopen(path, "wb")) || fwrite(file, 1, sizeof file, out) != sizeof file)
        die(path);
    fclose(out);
    printf("made %s from %s\n", path, executable);
}

/* --- Connections ------------------------------------------------------------ */

enum kind { GATE, ACCOUNT, LOBBY, WEB };
static const char *KIND_NAMES[] = {"gate", "account", "lobby", "web"};

typedef struct {
    sock_t fd;
    enum kind kind;
    char peer[32];
    uint8_t *buffer;
    size_t have;
    uint32_t sequence;
    user_t *user;
    uint8_t challenge[16];
    size_t challenge_length;
    char ip[16];      /* the peer's address: a host's public address in 4321 */
    uint16_t public_port;
    uint8_t lan[18];  /* from 4700: LAN address[16], u16 game port */
    int original;     /* speaks PO's forms: PO, or PO+ in its ORIGINAL modes */
    uint32_t joining;
    time_t seen;      /* last data received */
} client_t;

static client_t clients[MAX_CLIENTS];
static int client_count;

/* A hosted game: the host's 4b10 settings, plain, as the host sent them. */
#define SETTINGS_SIZE 315
#define ORIGINAL_SETTINGS_SIZE 310
#define MAX_GAMES 64
typedef struct {
    uint32_t id;
    sock_t host;  /* the host's lobby connection; the game ends with it */
    user_t *user;
    char ip[16];
    uint16_t public_port;
    uint8_t lan[18];
    int original;  /* created with 4310 (PO's form) rather than 4b10 */
    int native;    /* the host is the native port, which marks the padding */
    uint8_t host_flags; /* its rules: NATIVE_STOCK, or the extras it has on */
    int closed;
    unsigned round_rule, round_index;
    struct {
        uint32_t user;
        sock_t connection;
        int active, reported;
        unsigned played_rules;
    } players[9]; /* Host in slot 0. */
    uint8_t settings[SETTINGS_SIZE];
} game_t;

static game_t games[MAX_GAMES];
static int game_count;
static uint32_t next_game = 1;

static game_t *game_by_id(uint32_t id) {
    for (int i = 0; i < game_count; i++)
        if (games[i].id == id)
            return &games[i];
    return NULL;
}

/* The end of the current client's turn (serve); 0 for none. Every reply goes
 * to the client whose input is being handled. */
static time_t send_deadline;

static void send_all(sock_t fd, const void *data, size_t n) {
    const char *p = data;
    while (n) {
        if (send_deadline && time(NULL) >= send_deadline) {
            shutdown(fd, SHUT_RDWR); /* still reading too slowly */
            return;
        }
#ifdef MSG_NOSIGNAL
        int sent = send(fd, p, (int)n, MSG_NOSIGNAL); /* a game hosting it must not get SIGPIPE */
#else
        int sent = send(fd, p, (int)n, 0);
#endif
        if (sent <= 0) {
            /* Gone, or not reading within SEND_TIMEOUT: end it so the receive
             * side closes it, rather than send to it again. */
            shutdown(fd, SHUT_RDWR);
            return;
        }
        p += sent, n -= sent;
    }
}

static void mask(uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++)
        p[i] ^= MASK[i % 4];
}

static void send_message(client_t *c, uint16_t command, const void *payload, size_t length) {
    static uint8_t m[24 + 65535];
    if (length > 65535)
        length = 65535;
    m[0] = command >> 8, m[1] = command, m[2] = length >> 8, m[3] = length;
    put_u32(m + 4, ++c->sequence);
    if (length)
        memcpy(m + 24, payload, length);
    hmac_md5(m + 8, m, 8, m + 24, length, NULL, 0);
    mask(m, 24 + length);
    send_all(c->fd, m, 24 + length);
}

static void send_u32(client_t *c, uint16_t command, uint32_t value) {
    uint8_t p[4];
    put_u32(p, value);
    send_message(c, command, p, 4);
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s))
        s++;
    for (char *e = s + strlen(s); e > s && isspace((unsigned char)e[-1]);)
        *--e = 0;
    return s;
}

/* --- Gate ------------------------------------------------------------------- */

static int gate(client_t *c, uint16_t command, const uint8_t *payload, size_t length) {
    (void)payload, (void)length;
    if (command == 0x2805 || command == 0x2005) {
        /* 2005, PO's form, is answered by 2002-2004 with 45-byte entries:
         * 2803's without the last u32 (PO+ US parses them at 0x134d64). */
        const int original = command == 0x2005;
        const size_t size = original ? 45 : 49;
        static const struct { const char *name; uint16_t port, kind; } servers[] = {
            {"GATE", GATE_PORT, 1}, {"ACCOUNT", ACCOUNT_PORT, 2}, {"SOLID_SNAKE", LOBBY_PORT, 4}};
        const size_t count = sizeof servers / sizeof *servers;
        uint8_t list[49 * (sizeof servers / sizeof *servers)] = {0};
        send_u32(c, original ? 0x2002 : 0x2802, 0);
        for (size_t i = 0; i < count; i++) {
            /* 49 bytes, unaligned: the address field is 15 bytes. */
            uint8_t *e = list + size * i;
            put_u32(e, i), put_u32(e + 4, i);
            put_fixed(e + 8, servers[i].name, 16);
            put_fixed(e + 24, address, 15);
            e[39] = servers[i].port >> 8, e[40] = (uint8_t)servers[i].port;
            e[42] = 1, e[44] = (uint8_t)servers[i].kind;
        }
        send_message(c, original ? 0x2003 : 0x2803, list, count * size);
        send_u32(c, original ? 0x2004 : 0x2804, 0);
    } else if (command == 0x2008) {
        /* news.txt: blocks separated by blank lines, each "date | title" then the body. */
        char *text = (char *)content("news.txt", NULL), *blocks[64];
        int count = 0;
        for (char *at = text; at && *at && count < 64;) {
            while (*at == '\n' || *at == '\r' || *at == ' ' || *at == '\t')
                at++;
            if (!*at)
                break;
            blocks[count++] = at;
            char *end = strstr(at, "\n\n");
            if (!end)
                break;
            *end = 0, at = end + 2;
        }
        send_u32(c, 0x2009, 0);
        for (int i = 0; i < count; i++) {
            static uint8_t item[65535];
            memset(item, 0, 4 + 1 + 19 + 128);
            char *line = blocks[i], *body = strchr(line, '\n'), *bar;
            if (body)
                *body++ = 0;
            else
                body = "";
            char *title = (bar = strchr(line, '|')) ? (*bar = 0, bar + 1) : "";
            line = trim(line), title = trim(title), body = trim(body);
            put_u32(item, count - i);
            item[4] = 1;
            put_fixed(item + 5, line, 19);
            put_fixed(item + 24, title, 128);
            size_t n = 4 + 1 + 19 + 128;
            for (char *p = body; *p && n < sizeof item - 2; p++) {
                if (*p == '\r')
                    continue;
                if (*p == '\n')
                    item[n++] = '\r';
                item[n++] = *p;
            }
            item[n++] = 0;
            send_message(c, 0x200a, item, n);
        }
        free(text);
        send_u32(c, 0x200b, 0);
    } else {
        return 0;
    }
    return 1;
}

/* --- Account ---------------------------------------------------------------- */

static int account(client_t *c, uint16_t command, const uint8_t *payload, size_t length) {
    if (command == 0x3001) {
        random_bytes(c->challenge, 16);
        c->challenge_length = 16;
        send_message(c, 0x3002, c->challenge, 16);
    } else if (command == 0x3003) {
        uint8_t plain[32] = {0}, expected[16], reply[20] = {0};
        char name[17] = {0};
        memcpy(plain, payload, length < 32 ? length : 32);
        blowfish(plain, 32, 1);
        memcpy(name, plain, 16);
        user_t *user = user_by_name(name);
        /* PO's keyboard enters the password in capitals, as it does the name
         * (seen: a login as "posnake"/"portable1" hashed "POSNAKE"/"PORTABLE1"),
         * so the password in capitals is accepted too. */
        int ok = 0;
        const char *why = "no such account";
        if (local_mode) {
            /* One player on his own computer: the login names his account. */
            if (!user && register_user(name, "LOCALPLAY", name, 0) == ACCOUNT_OK)
                user = user_by_name(name);
            ok = user != NULL;
        } else if (auth_blocked(c->ip)) {
            why = "too many failures from this address";
        } else if (c->challenge_length != 16) {
            why = "no challenge"; /* without one the proof could be replayed */
        } else if (user && length >= 32) {
            char upper[sizeof user->password];
            size_t n = strlen(user->password);
            for (size_t i = 0; i <= n; i++)
                upper[i] = (char)toupper((unsigned char)user->password[i]);
            hmac_md5(expected, name, strlen(name), c->challenge, c->challenge_length, user->password, n);
            ok = same_bytes(expected, plain + 16, 16);
            hmac_md5(expected, name, strlen(name), c->challenge, c->challenge_length, upper, n);
            ok |= same_bytes(expected, plain + 16, 16);
            why = "wrong password";
        }
        c->challenge_length = 0; /* one attempt per challenge */
        if (!ok) {
            /* Not the proof or the challenge: with both, the password can be guessed offline. */
            printf("account %s login refused for '%s' (%s)\n", c->peer, printable(name), why);
            if (!local_mode)
                auth_note(c->ip);
            put_u32(reply, 0xFFFFFFFF);
            send_message(c, 0x3004, reply, sizeof reply);
            return 1;
        }
        uint8_t letters[16];
        random_bytes(letters, 16);
        for (int i = 0; i < 16; i++)
            user->token[i] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"[letters[i] % 52];
        c->user = user;
        printf("account %s login '%s' id %u\n", c->peer, printable(name), user->id);
        memcpy(reply + 4, user->token, 16);
        send_message(c, 0x3004, reply, sizeof reply);
    } else if ((command == 0x3840 || command == 0x3040) && c->user) {
        /* 3041, PO's form, ends after the name (0x136190; 3841 at 0x136350
         * reads a u8 more). */
        uint8_t reply[32] = {0};
        put_u32(reply + 4, c->user->id);
        put_fixed(reply + 8, c->user->player, 16);
        send_message(c, command + 1, reply, command == 0x3040 ? 24 : sizeof reply);
    } else if (command == 0x3042) {
        send_u32(c, 0x3043, 0);
        send_u32(c, 0x3045, 0);
    } else {
        return 0;
    }
    return 1;
}

/* --- Lobby ------------------------------------------------------------------ */

enum { PROFILE_BLOCK_OFFSET = 60, PROFILE_LARGE = 320, PROFILE_SMALL = 32 };

static void profile_block_path(char *path, size_t capacity, uint32_t user, uint16_t command) {
    snprintf(path, capacity, "%s/profile-%u-%04x.bin", data_dir, user, (unsigned)command);
}

static void read_profile_block(uint8_t *out, size_t size, uint32_t user, uint16_t command) {
    char path[1200];
    profile_block_path(path, sizeof path, user, command);
    if (!read_blob(path, out, size)) memset(out, 0, size);
}

/* 4901 includes the two profile blocks. The PLUS form adds 25 bytes
 * before the lists. Lookups of other accounts keep their lists private. */
static void player_record(uint8_t *out, const user_t *user, int original, int full, int own) {
    put_u32(out, user->id);
    put_fixed(out + 4, user->player, 16);
    put_fixed(out + 24, "emblem", 16);
    put_u32(out + 48, user->matches[!original].scores[MATCH_TOTAL][MATCH_ALL_RULES].vs_rating);
    /* PLUS tail (five u32, two u16, u8) after the blocks: its second u16 is
     * Data Reload (4901 byte 434, 4903 byte 86). */
    if (!original)
        put_u16(out + PROFILE_BLOCK_OFFSET + (full ? PROFILE_LARGE + PROFILE_SMALL : 0) + 22,
                (uint16_t)(user->data_reloads < UINT16_MAX ? user->data_reloads : UINT16_MAX));
    if (!own) return;
    uint8_t *lists = out + PROFILE_BLOCK_OFFSET;
    if (full) {
        read_profile_block(lists, PROFILE_LARGE, user->id, 0x4110);
        lists += PROFILE_LARGE;
        read_profile_block(lists, PROFILE_SMALL, user->id, 0x4112);
        lists += PROFILE_SMALL;
    }
    if (!original) lists += 25;
    const unsigned count = original ? 16 : PLAYER_LIST_MAX;
    for (unsigned list = 0; list < PLAYER_LISTS; list++)
        for (unsigned i = 0; i < count; i++)
            put_u32(lists + 4 * (list * count + i), user->player_lists[list][i]);
}

static unsigned player_list_find(const uint32_t *ids, uint32_t id) {
    unsigned at = 0;
    while (at < PLAYER_LIST_MAX && ids[at] && ids[at] != id) at++;
    return at;
}

static int player_blocks(const user_t *user, uint32_t id) {
    const uint32_t *list = user->player_lists[1];
    const unsigned at = player_list_find(list, id);
    return at < PLAYER_LIST_MAX && list[at] == id;
}

static void player_list_edit(client_t *c, uint16_t command, const uint8_t *body, size_t length) {
    const uint16_t response = command + 2;
    if (length != 5 || body[0] >= PLAYER_LISTS) {
        send_u32(c, response, UINT32_MAX);
        return;
    }
    const unsigned list = body[0], limit = c->original ? 16 : PLAYER_LIST_MAX;
    const uint32_t id = get_u32(body + 1) & ~SAVEMPO_MARK;
    const user_t *target = id ? user_by_id(id) : NULL;
    const int add = command == 0x4500;
    if (!id || id == c->user->id || (add && !target)) {
        send_u32(c, response, UINT32_MAX);
        return;
    }
    uint32_t *ids = c->user->player_lists[list];
    const unsigned at = player_list_find(ids, id);
    const int present = at < PLAYER_LIST_MAX && ids[at] == id;
    if (add && at >= limit) {
        send_u32(c, response, (uint32_t)-602);
        return;
    }
    if (add != present) {
        uint32_t previous[PLAYER_LIST_MAX];
        memcpy(previous, ids, sizeof previous);
        if (add) ids[at] = id;
        else {
            memmove(ids + at, ids + at + 1, (PLAYER_LIST_MAX - at - 1) * sizeof *ids);
            ids[PLAYER_LIST_MAX - 1] = 0;
        }
        if (!player_lists_save()) {
            memcpy(ids, previous, sizeof previous);
            send_u32(c, response, UINT32_MAX);
            return;
        }
    }
    uint8_t reply[25] = {0};
    if (add) {
        put_u32(reply + 4, id);
        reply[8] = (uint8_t)list;
        put_fixed(reply + 9, target->player, 16);
    } else {
        reply[4] = (uint8_t)list;
        put_u32(reply + 5, id);
    }
    send_message(c, response, reply, add ? sizeof reply : 9);
}

static void player_list_details(client_t *c, const uint8_t *body, size_t length) {
    if (length != 1 || body[0] >= PLAYER_LISTS) {
        send_u32(c, 0x4581, UINT32_MAX);
        return;
    }
    enum { ENTRY = 58 };
    uint8_t entries[PLAYER_LIST_MAX * ENTRY] = {0};
    size_t bytes = 0;
    const unsigned limit = c->original ? 16 : PLAYER_LIST_MAX;
    for (unsigned i = 0; i < limit; i++) {
        const uint32_t id = c->user->player_lists[body[0]][i];
        if (!id) break;
        const user_t *target = user_by_id(id);
        if (!target) continue;
        uint8_t *out = entries + bytes;
        put_u32(out, id);
        put_fixed(out + 4, target->player, 16);
        out[21] = 1; /* Account exists. Zero removes the entry from the client list. */
        bytes += ENTRY;
    }
    send_u32(c, 0x4581, 0);
    if (bytes) send_message(c, 0x4582, entries, bytes);
    send_u32(c, 0x4583, 0);
}

/* 4b10's settings (EBOOT 0x13c6a4): name[16], comment[128], u8 locked,
 * password[16], u8, then the rules from the settings struct's 0x234 on. */
enum {
    S_NAME = 0, S_COMMENT = 16, S_LOCKED = 144, S_PASSWORD = 145, S_A7 = 161, S_RULES = 162,
    S_CAPACITY = 210, S_RATING_MODE = 223, S_BASE_RATING = 224,
    S_MODE_FLAGS = 304, S_REAL_COMBAT = 0x04, /* Game +0x2F0 bit 18. */
};

/* The native port's host writes NATIVE_MAGIC and its rules after the settings,
 * in the cipher's padding: NATIVE_STOCK for stock rules, else the extras it
 * has on (0x08 crouchwalking, 0x10 field of view, 0x20 detail distance, 0x40
 * mouse camera). A room whose native host allows extras shows " *" after its
 * name and "* Extras allowed" after its comment, where they fit. */
#define NATIVE_MAGIC 0xe9
#define NATIVE_STOCK 0x80

static int game_allows_extras(const game_t *g) { return g->native && !(g->host_flags & NATIVE_STOCK); }

/* 16 bytes; cut at a whole character (Shift JIS in Japan) to fit the mark. */
static void room_name(uint8_t *out, const game_t *g) {
    memcpy(out, g->settings + S_NAME, 16);
    if (!game_allows_extras(g)) return;
    size_t n = 0;
    while (n < 16 && out[n]) {
        const size_t step = (out[n] >= 0x81 && out[n] <= 0x9f) || (out[n] >= 0xe0 && out[n] <= 0xfc) ? 2 : 1;
        if (n + step > 13) break;
        n += step;
    }
    memcpy(out + n, " *", 3);
    memset(out + n + 3, 0, 16 - n - 3);
}

static void room_comment(uint8_t *out, const game_t *g) {
    static const char note[] = "* Extras allowed";
    memcpy(out, g->settings + S_COMMENT, 128);
    const size_t n = strnlen((char *)out, 128), gap = n ? 1 : 0;
    if (game_allows_extras(g) && n + gap + sizeof note <= 128) {
        out[n] = ' ';
        memcpy(out + n + gap, note, sizeof note);
    }
}

static unsigned game_capacity(const game_t *game) {
    const unsigned limit = game->settings[S_CAPACITY];
    const unsigned available = sizeof game->players / sizeof *game->players;
    return limit > 0 && limit <= available ? limit : 7;
}

static unsigned game_population(const game_t *game) {
    unsigned count = 0;
    for (unsigned i = 0; i < sizeof game->players / sizeof *game->players; i++)
        count += game->players[i].active != 0;
    return count;
}

static void room_settings_path(char *path, size_t capacity, uint32_t user, int original) {
    snprintf(path, capacity, "%s/room-settings-%u-%s.bin", data_dir, user, original ? "po" : "plus");
}

static int room_settings_save(const game_t *game) {
    char path[1200];
    room_settings_path(path, sizeof path, game->user->id, game->original);
    const size_t size = game->original ? ORIGINAL_SETTINGS_SIZE : SETTINGS_SIZE;
    return write_private_blob(path, game->settings, size);
}

static int room_settings_load(uint8_t *out, uint32_t user, int original) {
    char path[1200];
    room_settings_path(path, sizeof path, user, original);
    const size_t size = original ? ORIGINAL_SETTINGS_SIZE : SETTINGS_SIZE;
    return read_blob(path, out, size);
}

/* 4b13 (parsed at 0x13d1f8) carries the same rules with fields 4b10 has not:
 * the sizes of the rule fields in order, negative where 4b13 has a field of
 * that size that 4b10 lacks (struct 0x266, 0x26c, 0x272, 0x278, 0x2e8, 0x2ec,
 * 0x2f0, 0x2f8; sent as zero). */
static const signed char DETAIL_RULES[] = {
    32, 1, 1, 1, 4, 4, 4, 1, 1, -1, 4, -4, 2, -2, 4, -4, 2, 1, 4, 75, -2, -4, -1, 2, 1, 2, 2, -4, 5};

/* 4b13: u32 result, u32 game id, then the game's settings and players.
 * 4313, PO's form (0x13cc04), lacks the three u32 after 0xa7 and the last
 * five rule bytes (struct 0x2fc-0x300), as 4310 lacks them from 4b10. */
static size_t game_details(uint8_t *out, const game_t *g) {
    const uint8_t *s = g->settings;
    put_u32(out + 4, g->id);
    room_name(out + 8, g);
    room_comment(out + 24, g);
    out[152] = s[S_LOCKED], out[153] = s[S_A7];
    size_t n = 154 + (g->original ? 0 : 12), from = S_RULES; /* struct 0x304, 0x308, 0x30c: zero */
    for (size_t i = 0; i < sizeof DETAIL_RULES - (g->original ? 1 : 0); i++) {
        int size = DETAIL_RULES[i];
        if (size > 0)
            memcpy(out + n, s + from, size), from += size;
        n += size > 0 ? size : -size;
    }
    /* Players, up to nine, until the payload ends. */
    for (unsigned i = 0; i < sizeof g->players / sizeof *g->players; i++) {
        if (!g->players[i].active) continue;
        const user_t *player = user_by_id(g->players[i].user);
        if (!player) continue;
        put_u32(out + n, player->id);
        put_fixed(out + n + 4, player->player, 16);
        out[n + 20] = i == 0 ? 0xfe : 0;
        put_u32(out + n + 37, 100);
        n += 41;
    }
    return n;
}

/* One 4b02 entry (parsed at 0x13ac24 into 0x44-byte slots): u32 game id,
 * name[16], u8 locked, u8 (struct 0xa7), three u32, four u8, bytes[2]
 * (struct 0x2f1), u8, u32, two u8, u32, u16, u32, u8. Read by the online
 * menu, a stage module; beyond what matches the struct, from SaveMGO's one
 * listed game: the first two u8 are the round's (mode, map) pair, as the
 * struct's 0x234/0x244 (SaveMGO's game was in its second round). */
static void game_entry(uint8_t *out, const game_t *g) {
    const uint8_t *s = g->settings;
    put_u32(out, g->id);
    room_name(out + 4, g);
    out[20] = s[S_LOCKED], out[21] = s[S_A7];
    const unsigned round = S_RULES + 2 * g->round_index;
    out[34] = s[round], out[35] = s[round + 1];
    out[37] = (uint8_t)game_capacity(g);
    memcpy(out + 38, s + S_MODE_FLAGS - 1, 2); /* struct 0x2f1 */
    out[40] = (uint8_t)game_population(g);
    put_u32(out + 41, 100);       /* SaveMGO's value, as its host player's last u32 */
    out[46] = s[S_RATING_MODE];
    memcpy(out + 47, s + S_BASE_RATING, 4);
}

/* 4302, PO's form (0x13a740): 4b02's entry without its three u32 (bytes 22
 * to 33) and its last byte, 45 bytes. */
static size_t game_entry_for(uint8_t *out, const game_t *g) {
    game_entry(out, g);
    if (!g->original)
        return 58;
    memmove(out + 22, out + 34, 58 - 34);
    return 45;
}

static void end_games(sock_t host) {
    for (int i = game_count - 1; i >= 0; i--)
        if (games[i].host == host) {
            printf("lobby game %u ended\n", games[i].id);
            games[i] = games[--game_count];
        }
}

static game_t *game_by_host(sock_t host) {
    for (int i = 0; i < game_count; i++)
        if (games[i].host == host) return &games[i];
    return NULL;
}

static int game_confirm_player(game_t *game, uint32_t user) {
    if (!game || !user || game->user->id == user) return 1;
    for (int i = 0; i < client_count; i++) {
        client_t *peer = &clients[i];
        if (peer->kind != LOBBY || peer->joining != game->id || !peer->user || peer->user->id != user) continue;
        unsigned member = 0, unreported = 0;
        for (unsigned j = 1; j < sizeof game->players / sizeof *game->players; j++) {
            if (game->players[j].user == user) {
                member = j;
                break;
            }
            if (game->players[j].active) continue;
            if (!game->players[j].user || game->players[j].reported) {
                if (!member) member = j;
            } else if (!unreported) unreported = j;
        }
        if (!member) member = unreported;
        peer->joining = 0;
        if (!member || game->closed ||
            (!game->players[member].active && game_population(game) >= game_capacity(game))) return 0;
        if (game->players[member].active) {
            game->players[member].connection = peer->fd;
            return 1;
        }
        game->players[member].user = user;
        game->players[member].connection = peer->fd;
        game->players[member].active = 1;
        game->players[member].reported = 0;
        game->players[member].played_rules = game->round_rule;
        return 1;
    }
    return 1; /* The client's retry or prior cancellation is harmless. */
}

/* A round begins: its rule counts for everyone playing. Round 0 begins with
 * the game; the host sends 4392 only when a later round starts (seen live,
 * PO+ US 1.01: the first 4392 carried index 1). */
static void game_start_round(game_t *game, unsigned index) {
    const unsigned mode = game->settings[S_RULES + 2 * index];
    game->round_index = index;
    game->round_rule = 1u << (mode < MATCH_ALL_RULES ? mode : MATCH_BOARDS);
    for (unsigned i = 0; i < sizeof game->players / sizeof *game->players; i++)
        if (game->players[i].active && !game->players[i].reported)
            game->players[i].played_rules |= game->round_rule;
}

static void game_remove_player(game_t *game, uint32_t user) {
    if (!game) return;
    for (unsigned i = 1; i < sizeof game->players / sizeof *game->players; i++)
        if (game->players[i].user == user) game->players[i].active = 0;
}

static uint32_t match_add(uint32_t old, uint32_t delta) {
    return delta > UINT32_MAX - old ? UINT32_MAX : old + delta;
}

/* Monday at midnight in JST, shared by both types of weekly leaderboard. */
static uint32_t jst_week(uint64_t now) {
    return (uint32_t)(((now + 9 * 60 * 60) / 86400 + 3) / 7);
}

static void match_add_score(match_score *score, const match_score *delta) {
    score->uploads = match_add(score->uploads, delta->uploads);
    score->kills = match_add(score->kills, delta->kills);
    score->deaths = match_add(score->deaths, delta->deaths);
    score->teammate_kills = match_add(score->teammate_kills, delta->teammate_kills);
    score->seconds = match_add(score->seconds, delta->seconds);
    score->fulton = match_add(score->fulton, delta->fulton);
    score->white_flags = match_add(score->white_flags, delta->white_flags);
    score->vs_rating = delta->vs_rating;
    score->rounds = match_add(score->rounds, delta->rounds);
    score->wins = match_add(score->wins, delta->wins);
    const int64_t total_score = (int64_t)score->game_score + delta->game_score;
    score->game_score = total_score > INT32_MAX ? INT32_MAX : total_score < INT32_MIN ? INT32_MIN : (int32_t)total_score;
}

static int match_upload(game_t *game, int original, const uint8_t *payload, size_t length) {
    if (!game || game->original != original || length != (original ? 0x80u : 0x84u)) return 0;
    const uint32_t id = get_u32(payload) & ~SAVEMPO_MARK;
    user_t *user = user_by_id(id);
    if (!user) return 0;
    unsigned member = 0;
    while (member < sizeof game->players / sizeof *game->players && game->players[member].user != id) member++;
    if (member == sizeof game->players / sizeof *game->players) return 0;
    if (game->players[member].reported) return 1;

    const uint32_t kills = get_u32(payload + 4), deaths = get_u32(payload + 8);
    const uint32_t teamkills = get_u32(payload + 0x28);
    const uint32_t seconds = get_u32(payload + (original ? 0x74 : 0x78));
    const uint32_t fulton = original ? 0 : get_u32(payload + 0x70);
    const uint32_t white_flags = original ? 0 : get_u32(payload + 0x6c);
    const uint32_t rating = get_u32(payload + (original ? 0x7c : 0x80));
    if (kills > UINT16_MAX || deaths > UINT16_MAX || teamkills > UINT16_MAX ||
        fulton > UINT8_MAX || white_flags > UINT8_MAX || rating > UINT16_MAX) return 0;
    match_history *history = &user->matches[!original];
    const match_history before = *history;
    const match_score delta = {
        .uploads = 1, .kills = kills, .deaths = deaths, .teammate_kills = teamkills,
        .seconds = seconds, .fulton = fulton, .white_flags = white_flags, .vs_rating = rating,
        .rounds = get_u32(payload + 0x30), .wins = get_u32(payload + 0x58),
        .game_score = (int32_t)get_u32(payload + 0x1c),
    };
    if (delta.rounds > UINT16_MAX || delta.wins > UINT16_MAX ||
        delta.game_score < -UINT16_MAX || delta.game_score > UINT16_MAX) return 0;
    const uint32_t week = jst_week((uint64_t)time(NULL));
    if (history->week != week) {
        history->week = week;
        memset(history->scores[MATCH_WEEK], 0, sizeof history->scores[MATCH_WEEK]);
    }
    const unsigned played = game->players[member].played_rules;
    for (unsigned term = MATCH_TOTAL; term <= MATCH_WEEK; term++)
        match_add_score(&history->scores[term][MATCH_ALL_RULES], &delta);
    for (unsigned rule = 0; rule < MATCH_ALL_RULES; rule++) {
        if (played != (1u << rule)) continue;
        match_add_score(&history->scores[MATCH_TOTAL][rule], &delta);
        match_add_score(&history->scores[MATCH_WEEK][rule], &delta);
        if (!original) {
            const unsigned combat = game->settings[S_MODE_FLAGS] & S_REAL_COMBAT ? MATCH_REAL : MATCH_VIRTUAL;
            match_add_score(&history->scores[combat][rule], &delta);
        }
        break;
    }
    if (!match_scores_save()) {
        *history = before;
        fputs("lobby cannot save match statistics\n", stderr);
        return 0;
    }
    game->players[member].reported = 1;
    return 1;
}

static void player_stats_page(uint8_t *out, const user_t *user, int original, uint32_t page) {
    put_u32(out, page);
    if (!user || page == 1) return;
    const unsigned term = original ? MATCH_TOTAL : page == 0 ? MATCH_REAL : MATCH_VIRTUAL;
    const unsigned stride = original ? 0x80 : 0x84;
    const match_score *scores = user->matches[!original].scores[term];
    for (unsigned rule = 0; rule < MATCH_ALL_RULES; rule++) {
        const match_score *s = &scores[rule];
        uint8_t *record = out + 4 + rule * stride;
        put_u32(record, s->kills);
        put_u32(record + 4, s->deaths);
        put_u32(record + 0x18, (uint32_t)s->game_score);
        put_u32(record + 0x24, s->teammate_kills);
        put_u32(record + 0x2c, s->rounds);
        put_u32(record + 0x54, s->wins);
        put_u32(record + (original ? 0x70 : 0x74), s->seconds);
        if (!original) {
            put_u32(record + 0x68, s->white_flags);
            put_u32(record + 0x6c, s->fulton);
            if (page == 0) put_u32(record + 0x78, s->seconds);
        }
    }
}

/* Both page families follow either request, as in captured replies. */
static void send_pages(client_t *c, uint8_t *buffer, const user_t *detail) {
    /* PO's forms (4104, 4105) have two pages, and the request ends with the
     * last one. */
    const uint16_t base = c->original ? 0x4100 : 0x4900;
    for (uint32_t page = 0; page < (c->original ? 2u : 3u); page++) {
        memset(buffer, 0, 700);
        player_stats_page(buffer, c->user, c->original, page);
        send_message(c, base + 4, buffer, 700);
        memset(buffer, 0, 700);
        player_stats_page(buffer + 4, detail, c->original, page);
        send_message(c, base + 5, buffer, 700);
    }
}

static int lobby(client_t *c, uint16_t command, const uint8_t *payload, size_t length) {
    static uint8_t reply[1024];
    memset(reply, 0, sizeof reply);
    if (command == 0x3003) {
        uint8_t plain[24] = {0};
        memcpy(plain, payload, length < 24 ? length : 24);
        blowfish(plain, 24, 1);
        uint32_t user_id = get_u32(plain) & ~SAVEMPO_MARK;
        user_t *user = user_by_id(user_id);
        if (!token_matches(user, plain + 4)) {
            printf("lobby %s join refused for id %u\n", c->peer, user_id);
            put_u32(reply, 0xFFFFFFFF);
            send_message(c, 0x3004, reply, 256);
            return 1;
        }
        c->user = user;
        memcpy(reply + 4, user->token, 16);
        put_fixed(reply + 20, "RECORDING", 16);
        send_message(c, 0x3004, reply, 256);
        return 1;
    } else if (!c->user) {
        return 0;
    }
    /* Select the pool from versioned commands. Both clients send 4110 and
     * 4112, despite their proximity to the ORIGINAL player commands. */
    if (command == 0x4100 || command == 0x4102 || (command >= 0x4300 && command <= 0x4312))
        c->original = 1;
    else if (command == 0x4900 || command == 0x4902 || (command >= 0x4b00 && command <= 0x4b12))
        c->original = 0;
    if (command == 0x4900 || command == 0x4100) {
        player_record(reply, c->user, c->original, 1, 1);
        send_message(c, command + 1, reply, 1024);
        send_pages(c, reply, c->user);
    } else if (command == 0x4110 || command == 0x4112) {
        const size_t expected = command == 0x4110 ? PROFILE_LARGE : PROFILE_SMALL;
        int saved = 0;
        if (length == expected) {
            char path[1200];
            profile_block_path(path, sizeof path, c->user->id, command);
            saved = write_private_blob(path, payload, expected);
            if (!saved) fprintf(stderr, "lobby %s: cannot save profile block %04x\n", c->peer, (unsigned)command);
        }
        send_u32(c, command + 1, saved ? 0 : UINT32_MAX);
    } else if (command == 0x4700) {
        /* u16 public port, LAN address[16], u16 LAN port, u16 NAT flags */
        if (length >= 20) {
            c->public_port = (uint16_t)(payload[0] << 8 | payload[1]);
            memcpy(c->lan, payload + 2, 18);
            c->lan[15] = 0;
            game_t *game = game_by_host(c->fd);
            if (game) {
                game->public_port = c->public_port;
                memcpy(game->lan, c->lan, sizeof game->lan);
            }
        }
        send_u32(c, 0x4701, 0);
    } else if (command == 0x4702) {
        if (c->user && length >= 2) {
            const uint32_t serial = (uint32_t)payload[0] << 8 | payload[1];
            user_t *user = c->user;
            if (user->save_serial && serial < user->save_serial) user->data_reloads++;
            user->save_serial = serial + 1;
            if (!save_serials_save()) fprintf(stderr, "save-serials.bin: cannot write\n");
        }
        send_u32(c, 0x4703, 0);
    } else if (command == 0x4b00 || command == 0x4300) {
        /* u32 result, then games (one 4b02 each here; the client reads
         * entries until a message ends), then u32 result. */
        send_u32(c, command + 1, 0);
        for (int i = 0; i < game_count; i++) {
            if (games[i].closed || games[i].original != c->original)
                continue;
            send_message(c, command + 2, reply, game_entry_for(reply, &games[i]));
            memset(reply, 0, 58);
        }
        send_u32(c, command + 3, 0);
    } else if (command == 0x4b10 || command == 0x4310) {
        /* Create a game: Blowfish(settings), 315 bytes padded to 320; 4310,
         * PO's form, 310 padded to 312. 4b11 or 4311 is u32 result. */
        const size_t padded = command == 0x4310 ? 312 : 320;
        if (length < padded || (game_count == MAX_GAMES && !game_by_host(c->fd))) {
            send_u32(c, command + 1, 0xFFFFFFFF);
            return 1;
        }
        end_games(c->fd);
        game_t *g = &games[game_count++];
        uint8_t plain[320] = {0};
        memcpy(plain, payload, padded);
        blowfish(plain, padded, 1);
        memset(g, 0, sizeof *g);
        g->id = next_game++, g->host = c->fd, g->user = c->user;
        g->original = command == 0x4310;
        g->players[0].user = c->user->id;
        g->players[0].connection = c->fd;
        g->players[0].active = 1;
        memcpy(g->ip, c->ip, 16), memcpy(g->lan, c->lan, 18);
        g->public_port = c->public_port;
        const size_t used = g->original ? ORIGINAL_SETTINGS_SIZE : SETTINGS_SIZE;
        memcpy(g->settings, plain, used);
        g->native = plain[used] == NATIVE_MAGIC;
        g->host_flags = g->native ? plain[used + 1] : 0;
        game_start_round(g, 0);
        if (!room_settings_save(g))
            fprintf(stderr, "lobby %s: cannot save room settings\n", c->peer);
        char room[17] = {0};
        memcpy(room, plain, 16);
        printf("lobby %s %s game %u '%s' by %s%s\n", c->peer, g->original ? "ORIGINAL" : "+", g->id,
               printable(room), c->user->player,
               !g->native ? "" : g->host_flags & NATIVE_STOCK ? ", native, stock rules" : ", native, extras allowed");
        send_u32(c, command + 1, 0);
    } else if (command == 0x4b12 || command == 0x4312) {
        game_t *g = length >= 4 ? game_by_id(get_u32(payload)) : NULL;
        if (g && !g->closed && g->original == c->original)
            send_message(c, command + 1, reply, game_details(reply, g));
        else
            send_u32(c, command + 1, 1);
    } else if (command == 0x4320) {
        /* Join: Blowfish(u32 game id, password[16]); 4321 is u32 result, the
         * host's public address[16] and port, LAN address[16] and port. */
        c->joining = 0;
        uint8_t plain[24] = {0};
        memcpy(plain, payload, length < 24 ? length : 24);
        blowfish(plain, 24, 1);
        game_t *g = game_by_id(get_u32(plain));
        if (!g || g->closed || g->original != c->original || game_population(g) >= game_capacity(g) ||
            player_blocks(g->user, c->user->id) ||
            player_blocks(c->user, g->user->id) || (g->settings[S_LOCKED] == 1 &&
                   strncmp((char *)plain + 4, (char *)g->settings + S_PASSWORD, 16))) {
            printf("lobby %s join of game %u refused\n", c->peer, get_u32(plain));
            send_u32(c, 0x4321, 1);
            return 1;
        }
        const uint32_t rating = c->user->matches[!c->original].scores[MATCH_TOTAL][MATCH_ALL_RULES].vs_rating;
        const uint32_t base_rating = get_u32(g->settings + S_BASE_RATING);
        const unsigned rating_mode = g->settings[S_RATING_MODE];
        if ((rating_mode == 1 && rating < base_rating) || (rating_mode == 2 && rating > base_rating)) {
            send_u32(c, 0x4321, 1);
            return 1;
        }
        printf("lobby %s joins game %u\n", c->peer, g->id);
        c->joining = g->id;
        /* The joiner tries only the first endpoint. Substitute the LAN
         * endpoint for clients sharing the host's public address. */
        const unsigned lan_port = g->lan[16] << 8 | g->lan[17];
        const int on_lan = !strcmp(g->ip, c->ip) && g->lan[0] && lan_port;
        const unsigned port = on_lan || !g->public_port ? lan_port : g->public_port;
        memcpy(reply + 4, on_lan ? (const char *)g->lan : g->ip, 16);
        reply[20] = port >> 8, reply[21] = (uint8_t)port;
        memcpy(reply + 22, g->lan, 18);
        send_message(c, 0x4321, reply, 40);
    } else if (command == 0x4322) {
        c->joining = 0;
        send_u32(c, command + 1, 0);
    } else if (command == 0x4340 || command == 0x4342 || command == 0x4344 || command == 0x4346) {
        /* The host, about a player: 4340 u32 user id when one joins (0x13dd98),
         * 4344 u32 user id and u8 (0x13e210). The reply, u32 result and u32
         * user id, must name the player: the host matches it against its
         * pending requests (0x13de8c, 0x13e320) before answering the joiner. */
        if (length >= 4) {
            memcpy(reply + 4, payload, 4);
            const uint32_t user = get_u32(payload) & ~SAVEMPO_MARK;
            game_t *game = game_by_host(c->fd);
            if (command == 0x4340)
                put_u32(reply, game_confirm_player(game, user) ? 0 : 1);
            if (command == 0x4342 || command == 0x4346) game_remove_player(game, user);
        } else put_u32(reply, 1);
        send_message(c, command + 1, reply, 8);
    } else if (command == 0x4380) {
        game_t *game = game_by_host(c->fd);
        if (game) game->closed = 1; /* Late match uploads still belong to this game. */
        send_u32(c, 0x4381, 0);
    } else if (command == 0x4390 || command == 0x4b90) {
        const int ok = match_upload(game_by_host(c->fd), command == 0x4390, payload, length);
        send_u32(c, command + 1, ok ? 0 : UINT32_MAX);
    } else if (command == 0x4392) {
        game_t *game = game_by_host(c->fd);
        if (game && length == 1 && payload[0] < 16)
            game_start_round(game, payload[0]);
        send_u32(c, command + 1, 0);
    } else if (command == 0x4316 || command == 0x4398) {
        /* Hosting began; the host's periodic u32 and (user id, value) pairs. */
        send_u32(c, command + 1, 0);
    } else if (command == 0x4500 || command == 0x4510) {
        player_list_edit(c, command, payload, length);
    } else if (command == 0x4580) {
        player_list_details(c, payload, length);
    } else if (command == 0x4902 || command == 0x4102) {
        user_t *user = length >= 4 ? user_by_id(get_u32(payload)) : NULL;
        if (user)
            player_record(reply + 4, user, c->original, 0, user == c->user);
        send_message(c, command + 1, reply, 512);
        send_pages(c, reply, user);
    } else if (command == 0x43b0 || command == 0x43b2 || command == 0x43b4) {
        send_u32(c, command + 1, 0);
    } else if (command == 0x43a0) {
        send_u32(c, 0x43a1, length == 8 ? 0 : UINT32_MAX);
    } else if (command == 0x4400) {
        /* Match chat already goes peer to peer. The reporting copy has no reply. */
        return 1;
    } else if (command == 0x4b04 || command == 0x4304) {
        /* Result plus the create payload, padded to a Blowfish block. The
         * stock menu keeps its defaults when it receives -506. */
        size_t size = 320;
        if (!room_settings_load(reply + 4, c->user->id, command == 0x4304)) {
            memset(reply, 0, 8);
            put_u32(reply, (uint32_t)-506);
            size = 8;
        }
        blowfish(reply, size, 0);
        send_message(c, command + 1, reply, size);
    } else if (command == 0x4b06 || command == 0x4306) {
        /* More saved settings (0x13be6c), unencrypted: none yet. */
        send_message(c, command + 1, reply, 0xd8);
    } else if (command >= 0x4000 && command < 0x5000 && command % 2 == 0) {
        /* Not understood yet: answer "ok" with nothing, and say so. */
        printf("lobby %s auto-reply %04x to %04x ", c->peer, command + 1, command);
        print_payload(payload, length);
        send_message(c, command + 1, reply, 0x100);
    } else {
        return 0;
    }
    return 1;
}

static int (*const HANDLERS[])(client_t *, uint16_t, const uint8_t *, size_t) = {gate, account, lobby};

/* Handles the complete messages in the buffer; 0 closes the connection. */
static int game_input(client_t *c) {
    while (c->have >= 24) {
        uint8_t *m = c->buffer, head[4];
        memcpy(head, m, 4);
        mask(head, 4);
        size_t length = head[2] << 8 | head[3];
        if (c->have < 24 + length)
            break;
        mask(m, 24 + length);
        uint16_t command = m[0] << 8 | m[1];
        uint8_t mac[16];
        hmac_md5(mac, m, 8, m + 24, length, NULL, 0);
        if (memcmp(mac, m + 8, 16)) {
            printf("%s %s bad MAC on %04x\n", KIND_NAMES[c->kind], c->peer, command);
            return 0;
        }
        if (command == 0x0003)
            return 0;
        if (command == 0x0005) {
            send_message(c, 0x0005, NULL, 0);
        } else if (!HANDLERS[c->kind](c, command, m + 24, length)) {
            printf("%s %s unhandled %04x ", KIND_NAMES[c->kind], c->peer, command);
            print_payload(m + 24, length);
        }
        memmove(m, m + 24 + length, c->have -= 24 + length);
    }
    return 1;
}

/* --- Web -------------------------------------------------------------------- */

static void web_reply(client_t *c, const char *status, const void *body, size_t n, const char *type) {
    char head[256];
    int h = snprintf(head, sizeof head,
                     "HTTP/1.0 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
                     status, type, (unsigned long)n);
    send_all(c->fd, head, h);
    send_all(c->fd, body, n);
}

static int starts(const char *text, const char *prefix) {
    return !strncmp(text, prefix, strlen(prefix));
}

/* --- Online trade (PO+): trd_up.html, trd_dl.html ---------------------------
 * A request is data=URL-escaped base64 of XOR(mask, HMAC-MD5(body) + body);
 * a reply is XOR(mask, s8 status, HMAC-MD5(payload), payload)
 * (encyclopedia: network.md, Requests and Online trade).
 *
 * An offer carries the player's identity (u32 user id, name[16], token[16])
 * and 0x2300 bytes, the four soldier records offered at 0x20 (0xe8 each,
 * zero where none). The result answers eight 0xf9-byte entries: u8 state,
 * 16 bytes (a name), a soldier record. The first four give back the records
 * offered: state 3 trades one away, anything else keeps it. The last four
 * are received: state 3 adds one to the roster. Received entry i pairs with
 * offered entry i (trade +0x7110 and engine 0x376e0, PO+ US 1.01).
 *
 * Pairing: a player collecting his result is paired with the oldest other
 * offer still waiting that names neither side's partner wrongly and trades
 * at least one slot, slot for slot; a slot trades when each soldier meets
 * the other offer's conditions. His partner's result is fixed at the same
 * moment. With no partner yet the answer is -26, "Trade in progress...
 * Please wait.", and the offer keeps waiting, as the game expects: after
 * -26 it leaves the soldiers on offer. After TRADE_EXPIRY the team comes
 * back untraded. Statuses and messages from the trade
 * stage's table at 0x7afb0 (PO+ US 1.01, message base resource 264): -25 a
 * team already sent, -24 no team on the server, -26 trade in progress. Offers, and results not yet collected, are kept in
 * DIR/trades.bin, so a restart loses none. */
#define TRADE_RECORD 0xe8
#define TRADE_ENTRY (1 + 16 + TRADE_RECORD)
#define MAX_TRADES 64
#define TRADE_SETTLED 1u
#define TRADE_RELEASE_SHIFT 8u
typedef struct {
    uint32_t id, user;
    char name[16];
    uint8_t records[4][TRADE_RECORD];
    uint32_t state; /* Legacy values 0 and 1 carry no release. Keep the on-disk layout. */
    uint8_t result[8 * TRADE_ENTRY];
    /* The offer's conditions, its first 0x20 bytes (trade +0x837C, PO+ US
     * 1.01; the menu's options at +0x81680): +4 the partner's player name,
     * +0x14 u32 LIFE, +0x18 u32 Stamina, +0x1C u8 soldier type, +0x1D u8
     * Sense, +0x1E u8 skill, +0x1F u8 career. Zero is NO SETTING. */
    uint8_t terms[0x20];
    uint32_t offered; /* Unix time; an offer without a partner comes back after TRADE_EXPIRY */
} trade_t;
#define TRADES_MAGIC "MPT\2"
#define TRADE_EXPIRY (7u * 24u * 3600u) /* this server's choice; the game has no way to cancel */
static trade_t trades[MAX_TRADES];
static int trade_count;
static uint32_t next_trade = 1;

static size_t url_unescape(char *s) {
    char *out = s;
    for (char *in = s; *in; in++) {
        if (*in == '%' && isxdigit((unsigned char)in[1]) && isxdigit((unsigned char)in[2])) {
            char hex[3] = {in[1], in[2], 0};
            *out++ = (char)strtol(hex, NULL, 16), in += 2;
        } else {
            *out++ = *in == '+' ? ' ' : *in;
        }
    }
    *out = 0;
    return (size_t)(out - s);
}

/* reguser.html, deluser.html and chgpswd.html: the form's fields in, a
 * decimal status out (enum account_status). */
static void account_request(client_t *c, const char *page, char *form, size_t length) {
    static const char *const keys[] = {"name", "passwd", "pname", "version", "pswdnew"};
    char *values[sizeof keys / sizeof *keys] = {0};
    const int registering = !strcmp(page, "reguser.html"), deleting = !strcmp(page, "deluser.html");
    enum account_status result = registering ? REGISTER_FAILED : ACCOUNT_FAILED;
    if (length > 256 || strlen(form) != length)
        goto reply;
    while (form) {
        char *next = strchr(form, '&');
        if (next)
            *next++ = 0;
        char *value = strchr(form, '=');
        if (!value)
            goto reply;
        *value++ = 0;
        size_t i = 0;
        while (i < sizeof keys / sizeof *keys && strcmp(form, keys[i]))
            i++;
        if (i == sizeof keys / sizeof *keys || values[i])
            goto reply;
        size_t decoded = url_unescape(value);
        if (strlen(value) != decoded)
            goto reply;
        values[i] = value;
        form = next;
    }
    if (!values[0] || !values[1] || (!local_mode && auth_blocked(c->ip)))
        goto reply;
    if (registering && values[2] && values[3] && !values[4] &&
        (!strcmp(values[3], "10") || !strcmp(values[3], "15"))) {
        result = register_user(values[0], values[1], values[2], 1);
        if (result == ACCOUNT_OK && !local_mode)
            auth_note(c->ip);
    } else if (!registering && !values[2] && !values[3] && (values[4] == NULL) == deleting) {
        result = change_account(values[0], values[1], values[4]);
        if (result == ACCOUNT_WRONG_PASSWORD && !local_mode)
            auth_note(c->ip);
    }
reply:;
    char status[16];
    snprintf(status, sizeof status, "%d\n", (int)result);
    web_reply(c, "200 OK", status, strlen(status), "text/plain");
}

static size_t base64_decode(const char *in, uint8_t *out, size_t room) {
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t bits = 0;
    int have = 0;
    size_t n = 0;
    for (; *in && *in != '='; in++) {
        const char *at = strchr(A, *in);
        if (!at || !*in)
            continue;
        bits = bits << 6 | (uint32_t)(at - A), have += 6;
        if (have >= 8 && n < room)
            out[n++] = (uint8_t)(bits >> (have -= 8));
    }
    return n;
}

/* The body of a request, checked against its HMAC; its length, 0 if bad. */
static size_t signed_web_body(char *form, uint8_t *body, size_t room) {
    char *data = strstr(form, "data=");
    if (!data)
        return 0;
    data += 5;
    data[strcspn(data, "&")] = 0;
    url_unescape(data);
    size_t n = base64_decode(data, body, room);
    mask(body, n);
    uint8_t mac[16];
    if (n < 16)
        return 0;
    hmac_md5(mac, body + 16, n - 16, NULL, 0, NULL, 0);
    if (memcmp(mac, body, 16))
        return 0;
    memmove(body, body + 16, n - 16);
    return n - 16;
}

static void signed_web_reply(client_t *c, uint8_t *reply, size_t signed_size, size_t wire_size) {
    hmac_md5(reply + 1, reply + 17, signed_size - 17, NULL, 0, NULL, 0);
    mask(reply, signed_size);
    web_reply(c, "200 OK", reply, wire_size, "application/octet-stream");
}

static void web_binary_reply(client_t *c, int8_t status, const uint8_t *payload, size_t n) {
    static uint8_t reply[17 + 8 * TRADE_ENTRY];
    reply[0] = (uint8_t)status;
    if (n) memcpy(reply + 17, payload, n);
    signed_web_reply(c, reply, 17 + n, 17 + n);
}

static trade_t *trade_by_user(uint32_t user) {
    for (int i = 0; i < trade_count; i++)
        if (trades[i].user == user)
            return &trades[i];
    return NULL;
}

static int empty_record(const uint8_t *r) {
    for (int i = 0; i < TRADE_RECORD; i++)
        if (r[i])
            return 0;
    return 1;
}

static mpo_release trade_release(const trade_t *trade) {
    return (mpo_release)(trade->state >> TRADE_RELEASE_SHIFT);
}

/* The trade menu's soldier type categories (1 to 21 without 11), read off
 * the type names in cyberval2's script (JP numbering): a category is the
 * types named after it, local soldiers the regional ones, other soldiers
 * the rest. Inferred; the game holds no table. 0 when the type is unknown. */
static unsigned soldier_category(mpo_release release, uint32_t type) {
    static const uint8_t named[][3] = {
        {20, 23, 1}, {58, 63, 2}, {24, 26, 3}, {36, 38, 4}, {30, 32, 5}, {33, 35, 6}, {27, 29, 7},
        {39, 41, 8}, {42, 42, 9}, {70, 76, 10}, {43, 43, 12}, {64, 66, 13}, {44, 44, 14},
        {45, 45, 15}, {54, 54, 16}, {55, 55, 17}, {56, 56, 18}, {57, 57, 19},
    };
    static const uint8_t local[3][2] = {{71, 121}, {77, 123}, {46, 57}}; /* PO+ US, JP, EU */
    if (release >= MPO_POP_US && release <= MPO_POP_EU && type >= local[release - MPO_POP_US][0] &&
        type <= local[release - MPO_POP_US][1])
        return 20;
    const int jp = release ? mpo_soldier_type(release, MPO_POP_JP, type) : type <= 45 ? (int)type : -1;
    if (jp < 0) return release ? 21 : 0;
    for (size_t i = 0; i < sizeof named / sizeof *named; i++)
        if (jp >= named[i][0] && jp <= named[i][1]) return named[i][2];
    return 21;
}

/* Whether a soldier record meets an offer's conditions: maximum LIFE
 * (+0x28), maximum Stamina (+0x30, shown divided by 100), soldier type
 * (+4, in the record's release), Sense (+0x34), a skill (+0x40, eleven
 * levels 0 to 5, S being 5) and a career bit (+0x3C). */
static int meets_terms(const uint8_t *record, mpo_release release, const uint8_t *terms) {
    const uint32_t life = get_le32(terms + 0x14), stamina = get_le32(terms + 0x18);
    const unsigned type = terms[0x1c], sense = terms[0x1d], skill = terms[0x1e], career = terms[0x1f];
    return (!life || get_le32(record + 0x28) >= life) && (!stamina || get_le32(record + 0x30) / 100 >= stamina) &&
           (!type || soldier_category(release, get_le32(record + 4)) == type) &&
           (!sense || get_le32(record + 0x34) >= sense) && (!skill || (skill <= 11 && record[0x40 + skill - 1] >= 5)) &&
           (!career || (career <= 21 && get_le32(record + 0x3c) >> (career - 1) & 1));
}

/* A named partner must be the other side's player. */
static int partner_allowed(const trade_t *a, const trade_t *b) {
    const char *named = (const char *)a->terms + 4;
    return !named[0] || !strncasecmp(named, b->name, 16);
}

/* Eligibility is symmetric. Both customers keep their unit if its counterpart
 * cannot be represented or either side's conditions turn it down. Legacy
 * clients still trade with each other. */
static int received_type(const trade_t *a, const trade_t *b, unsigned slot) {
    if (!b || empty_record(a->records[slot]) || empty_record(b->records[slot]) ||
        !meets_terms(b->records[slot], trade_release(b), a->terms) ||
        !meets_terms(a->records[slot], trade_release(a), b->terms))
        return -1;
    const mpo_release target = trade_release(a), source = trade_release(b);
    if (source == target) return 0; /* The record is copied byte for byte. */
    const uint32_t own = get_le32(a->records[slot] + 4), other = get_le32(b->records[slot] + 4);
    if (mpo_soldier_type(target, source, own) < 0) return -1;
    return mpo_soldier_type(source, target, other);
}

/* Fixes a's result against b's offer (b may be NULL: nothing traded). */
static void trade_settle(trade_t *a, const trade_t *b) {
    memset(a->result, 0, sizeof a->result);
    for (int i = 0; i < 4; i++) {
        uint8_t *own = a->result + i * TRADE_ENTRY, *got = a->result + (4 + i) * TRADE_ENTRY;
        const int type = received_type(a, b, (unsigned)i);
        const int swap = type >= 0;
        own[0] = swap ? 3 : 1;
        memcpy(own + 1, b ? b->name : a->name, 16);
        memcpy(own + 17, a->records[i], TRADE_RECORD);
        if (swap) {
            got[0] = 3;
            memcpy(got + 1, b->name, 16);
            memcpy(got + 17, b->records[i], TRADE_RECORD);
            if (trade_release(a) != trade_release(b))
                put_le32(got + 17 + 4, (uint32_t)type);
        }
    }
    a->state |= TRADE_SETTLED;
}

static void trades_save(void) {
    char path[1200], part[1210];
    snprintf(path, sizeof path, "%s/trades.bin", data_dir);
    FILE *f = open_private_part(path, part, sizeof part);
    if (!f) {
        printf("web trades: cannot save %s\n", path);
        return;
    }
    int ok = fwrite(TRADES_MAGIC, 4, 1, f) == 1 && fwrite(&next_trade, sizeof next_trade, 1, f) == 1 &&
             fwrite(trades, sizeof *trades, (size_t)trade_count, f) == (size_t)trade_count;
    if (fclose(f)) ok = 0;
    if (ok) ok = replace_file(part, path); /* the old file stays whole until then */
    if (!ok) {
        remove(part);
        printf("web trades: cannot save %s\n", path);
    }
}

static void trades_load(void) {
    char path[1200];
    snprintf(path, sizeof path, "%s/trades.bin", data_dir);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    char magic[4];
    /* Files from before offers kept their conditions are not read. */
    if (fread(magic, 4, 1, f) == 1 && !memcmp(magic, TRADES_MAGIC, 4) && fread(&next_trade, sizeof next_trade, 1, f) == 1)
        trade_count = (int)fread(trades, sizeof *trades, MAX_TRADES, f);
    fclose(f);
}

static void trade_remove(trade_t *t) {
    *t = trades[--trade_count];
    trades_save();
}

/* 1 when the request was a trade one and has been answered. */
static int trade_request(client_t *c, const char *name, char *form, mpo_release release) {
    static uint8_t body[0x4000];
    const int up = !strcmp(name, "trd_up.html"), down = !strcmp(name, "trd_dl.html");
    if (!up && !down)
        return 0;
    size_t n = signed_web_body(form, body, sizeof body);
    uint32_t user_id = n >= 4 ? get_le32(body) & ~SAVEMPO_MARK : 0;
    user_t *user = user_by_id(user_id);
    const uint8_t *token = body + (up ? 4 + 16 : 4);
    if (n < (up ? 0x24 + 0x20 + 4 * TRADE_RECORD : 4 + 16 + 4) || !token_matches(user, token)) {
        printf("web trade %s refused (%zu bytes)\n", name, n);
        web_binary_reply(c, -1, NULL, 0);
        return 1;
    }
    if (up) {
        if (trade_by_user(user_id) || trade_count == MAX_TRADES) {
            web_binary_reply(c, -25, NULL, 0); /* "A team has already been sent to the server." */
            return 1;
        }
        trade_t *t = &trades[trade_count++];
        memset(t, 0, sizeof *t);
        t->id = next_trade++, t->user = user_id;
        t->state = (uint32_t)release << TRADE_RELEASE_SHIFT;
        put_fixed((uint8_t *)t->name, user->player, 16);
        memcpy(t->terms, body + 0x24, sizeof t->terms);
        memcpy(t->records, body + 0x24 + 0x20, sizeof t->records);
        t->offered = (uint32_t)time(NULL);
        uint8_t reply[4];
        put_le32(reply, t->id);
        printf("web trade offer %u by %s\n", t->id, user->player);
        trades_save();
        web_binary_reply(c, 0, reply, 4);
        return 1;
    }
    trade_t *t = trade_by_user(user_id);
    if (!t || t->id != get_le32(body + 4 + 16)) {
        web_binary_reply(c, -24, NULL, 0); /* "You have no teams on the server." */
        return 1;
    }
    if (trade_release(t) != MPO_RELEASE_UNKNOWN && trade_release(t) != release) {
        web_binary_reply(c, -1, NULL, 0);
        return 1;
    }
    if (!(t->state & TRADE_SETTLED)) {
        /* Upgraded clients can still have an older offer queued. A request
         * authenticated for the same account and trade ID can label it. */
        if (trade_release(t) == MPO_RELEASE_UNKNOWN && release != MPO_RELEASE_UNKNOWN) {
            t->state |= (uint32_t)release << TRADE_RELEASE_SHIFT;
            trades_save();
        }
        trade_t *partner = NULL;
        for (int i = 0; i < trade_count; i++) {
            trade_t *other = &trades[i];
            if (other == t || (other->state & TRADE_SETTLED) ||
                (trade_release(other) == MPO_RELEASE_UNKNOWN) != (trade_release(t) == MPO_RELEASE_UNKNOWN) ||
                !partner_allowed(t, other) || !partner_allowed(other, t) || (partner && other->id > partner->id))
                continue;
            /* Pair only offers that exchange at least one soldier. */
            for (unsigned slot = 0; slot < 4; slot++)
                if (received_type(t, other, slot) >= 0) {
                    partner = other;
                    break;
                }
        }
        if (partner) {
            trade_settle(partner, t);
            trade_settle(t, partner);
            printf("web trade %u (%s) with %u (%s)\n", t->id, user->player, partner->id, partner->name);
        } else if ((uint32_t)time(NULL) - t->offered >= TRADE_EXPIRY) {
            trade_settle(t, NULL);
            printf("web trade %u (%s): no partner in time, team returned\n", t->id, user->player);
        } else {
            printf("web trade %u (%s): no partner yet\n", t->id, user->player);
            web_binary_reply(c, -26, NULL, 0); /* "Trade in progress... Please wait." */
            return 1;
        }
    }
    web_binary_reply(c, 0, t->result, sizeof t->result);
    trade_remove(t);
    return 1;
}

/* --- Cyber-Survival ------------------------------------------------------- */

enum {
    CYBER_TEAM_AT = 0x36,
    CYBER_PO_TEAM_AT = 0x35,
    CYBER_PO_SENT_SLOT = 0x48,
    CYBER_SENT_SLOT = 0x188,
    CYBER_POP_RECORD_AT = 0x48,
    CYBER_SENT_SIZE = CYBER_TEAM_AT + 4 * CYBER_SENT_SLOT,
    CYBER_TEAM_REPLY_AT = 0x64,
    CYBER_RETURNED_SLOT = 0x199,
    CYBER_PO_TEAM_REPLY_AT = 0x44,
    CYBER_PO_SIGNED_SIZE = 0x30c,
    CYBER_SIGNED_SIZE = 0xd2c,
    CYBER_REPLY_SIZE = 0xd44,
    CYBER_REPORT_MAX = 2048,
    CYBER_BATTLES = 4,
    CYBER_RANK_MAX = 50,
    CYBER_RETREAT_UNABLE = 1,
    CYBER_RETREAT_HALF_LIFE = 2,
    CYBER_RETREAT_THREE_LOSSES = 8,
    CYBER_MAX_REPLY = CYBER_REPLY_SIZE + CYBER_BATTLES * (CYBER_REPORT_MAX + 23),
    MAX_CYBER_TEAMS = 256,
};

typedef struct {
    uint32_t time;
    uint16_t length;
    char text[CYBER_REPORT_MAX];
} cyber_report;

typedef struct {
    uint32_t id, user;
    uint32_t next_window;
    uint8_t plus, withdrawn;
    uint8_t retreat[2];
    uint8_t battles, wins, losses, lost;
    uint8_t release, captured, capture_wins, prisoner_count;
    uint8_t team[4 * CYBER_SENT_SLOT];
    uint8_t prisoners[4][CYBER_SENT_SLOT];
    cyber_report reports[CYBER_BATTLES];
} cyber_deployment;

static cyber_deployment deployments[MAX_CYBER_TEAMS];
static unsigned deployment_count;
static uint32_t next_deployment = 1;
static const uint8_t CYBER_FILE_MAGIC[4] = {'C', 'Y', 'B', 4};
enum { CYBER_PERIOD = 6 * 60 * 60 };

static uint32_t cyber_window(uint32_t now, int plus) {
    const uint32_t phase = plus ? 5 * 60 * 60 : 0;
    return now < phase ? 0 : now - (now - phase) % CYBER_PERIOD;
}

static uint32_t cyber_now(void) {
    const time_t now = time(NULL);
    return now > 0 && (uint64_t)now <= UINT32_MAX - CYBER_PERIOD ? (uint32_t)now : 0;
}

/* Ranking periods use the same calendar as the battle schedule (JST). */
static uint32_t cyber_period(uint32_t now, unsigned kind) {
    const uint64_t local = (uint64_t)now + 9 * 60 * 60;
    if (kind == 1) return jst_week(now);
    const time_t seconds = (time_t)local;
    const struct tm *date = gmtime(&seconds);
    return date ? (uint32_t)date->tm_year * 12 + (uint32_t)date->tm_mon : 0;
}

static unsigned cyber_bucket(unsigned kind, uint32_t period) {
    return kind ? 2 * kind - 1 + period % 2 : 0;
}

static void cyber_record_score(cyber_score scores[CYBER_SCORE_BUCKETS], uint32_t time,
                               unsigned win, unsigned loss) {
    for (unsigned kind = 0; kind <= 2; kind++) {
        const uint32_t period = kind ? cyber_period(time, kind) : 0;
        cyber_score *score = &scores[cyber_bucket(kind, period)];
        if (period < score->period) continue;
        if (score->period != period) *score = (cyber_score){.period = period};
        score->battles++, score->wins += win, score->losses += loss;
    }
}

/* Store the issued IDs and the original wire records together. Persist a
 * deployment before acknowledging it. A repeated withdrawal can return the
 * same result until the player sends a new team. */
static int cyber_save(void) {
    char path[1200], part[1210];
    snprintf(path, sizeof path, "%s/cyber.bin", data_dir);
    snprintf(part, sizeof part, "%s.part", path);
    FILE *f = fopen(part, "wb");
    if (!f) return 0;
    uint8_t header[12];
    memcpy(header, CYBER_FILE_MAGIC, 4);
    put_le32(header + 4, next_deployment);
    put_le32(header + 8, deployment_count);
    int ok = fwrite(header, sizeof header, 1, f) == 1;
    for (unsigned i = 0; i < deployment_count && ok; i++) {
        const cyber_deployment *d = &deployments[i];
        uint8_t fields[12];
        put_le32(fields, d->id);
        put_le32(fields + 4, d->user);
        fields[8] = d->plus, fields[9] = d->withdrawn;
        memcpy(fields + 10, d->retreat, 2);
        ok = fwrite(fields, sizeof fields, 1, f) == 1 && fwrite(d->team, sizeof d->team, 1, f) == 1;
        uint8_t summary[8] = {0};
        put_le32(summary, d->next_window);
        summary[4] = d->battles, summary[5] = d->wins, summary[6] = d->losses, summary[7] = d->lost;
        ok = ok && fwrite(summary, sizeof summary, 1, f) == 1;
        const uint8_t rewards[] = {d->release, d->captured, d->capture_wins, d->prisoner_count};
        const size_t stride = d->plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
        ok = ok && fwrite(rewards, sizeof rewards, 1, f) == 1;
        for (unsigned j = 0; j < d->prisoner_count && ok; j++)
            ok = fwrite(d->prisoners[j], stride, 1, f) == 1;
        for (unsigned j = 0; j < d->battles && ok; j++) {
            const cyber_report *report = &d->reports[j];
            uint8_t fields[6];
            put_le32(fields, report->time);
            fields[4] = report->length, fields[5] = report->length >> 8;
            ok = fwrite(fields, sizeof fields, 1, f) == 1 &&
                 fwrite(report->text, 1, report->length, f) == report->length;
        }
    }
    for (int i = 0; i < user_count && ok; i++) {
        const user_t *user = users[i];
        for (unsigned plus = 0; plus < 2 && ok; plus++) {
            if (!user->cyber[plus][0].battles) continue;
            uint8_t data[5 + 16 * CYBER_SCORE_BUCKETS];
            put_le32(data, user->id);
            data[4] = (uint8_t)plus;
            for (unsigned j = 0; j < CYBER_SCORE_BUCKETS; j++) {
                const cyber_score *score = &user->cyber[plus][j];
                uint8_t *out = data + 5 + 16 * j;
                put_le32(out, score->period);
                put_le32(out + 4, score->battles);
                put_le32(out + 8, score->wins);
                put_le32(out + 12, score->losses);
            }
            ok = fwrite(data, sizeof data, 1, f) == 1;
        }
    }
    if (fclose(f)) ok = 0;
    if (ok) ok = replace_file(part, path);
    if (!ok) remove(part);
    return ok;
}

static void cyber_load(void) {
    char path[1200];
    snprintf(path, sizeof path, "%s/cyber.bin", data_dir);
    FILE *f = fopen(path, "rb");
    if (!f && errno == ENOENT) return;
    if (!f) die(path);
    uint8_t header[12];
    int ok = fread(header, sizeof header, 1, f) == 1 && !memcmp(header, CYBER_FILE_MAGIC, 3) &&
             header[3] >= 1 && header[3] <= CYBER_FILE_MAGIC[3];
    for (int i = 0; i < user_count; i++) memset(users[i]->cyber, 0, sizeof users[i]->cyber);
    if (ok) {
        deployment_count = get_le32(header + 8);
        next_deployment = get_le32(header + 4);
        ok = deployment_count <= MAX_CYBER_TEAMS && next_deployment != 0;
    }
    for (unsigned i = 0; ok && i < deployment_count; i++) {
        cyber_deployment *d = &deployments[i];
        memset(d, 0, sizeof *d);
        uint8_t fields[12];
        ok = fread(fields, sizeof fields, 1, f) == 1 && fread(d->team, sizeof d->team, 1, f) == 1;
        if (ok) {
            d->id = get_le32(fields), d->user = get_le32(fields + 4);
            d->plus = fields[8], d->withdrawn = fields[9];
            memcpy(d->retreat, fields + 10, 2);
            ok = d->id > 0 && d->id < next_deployment && d->user > 0 && d->plus <= 1 && d->withdrawn <= 1;
        }
        if (ok && header[3] == 1) {
            d->next_window = cyber_window(cyber_now(), d->plus) + CYBER_PERIOD;
            continue;
        }
        uint8_t summary[8];
        ok = ok && fread(summary, sizeof summary, 1, f) == 1;
        if (ok) {
            d->next_window = get_le32(summary);
            d->battles = summary[4], d->wins = summary[5], d->losses = summary[6], d->lost = summary[7];
            ok = d->battles <= CYBER_BATTLES && d->wins + d->losses <= d->battles && d->lost < 16;
        }
        if (ok && header[3] >= 4) {
            uint8_t rewards[4];
            ok = fread(rewards, sizeof rewards, 1, f) == 1;
            if (ok) {
                d->release = rewards[0], d->captured = rewards[1];
                d->capture_wins = rewards[2], d->prisoner_count = rewards[3];
                ok = d->release <= MPO_POP_EU && (!d->release || (d->release >= MPO_POP_US) == d->plus) &&
                     (d->captured & ~d->lost) == 0 && d->capture_wins <= d->wins && d->prisoner_count <= 4;
            }
            const size_t stride = d->plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
            for (unsigned j = 0; j < d->prisoner_count && ok; j++)
                ok = fread(d->prisoners[j], stride, 1, f) == 1;
        }
        for (unsigned j = 0; ok && j < d->battles; j++) {
            uint8_t fields[6];
            cyber_report *report = &d->reports[j];
            ok = fread(fields, sizeof fields, 1, f) == 1;
            if (ok) {
                report->time = get_le32(fields);
                report->length = fields[4] | (uint16_t)fields[5] << 8;
                ok = report->length > 0 && report->length < sizeof report->text &&
                     fread(report->text, 1, report->length, f) == report->length;
            }
        }
        if (ok && header[3] == 2) {
            user_t *user = user_by_id(d->user);
            for (unsigned j = 0; user && j < d->battles; j++) {
                const cyber_report *report = &d->reports[j];
                cyber_record_score(user->cyber[d->plus], report->time,
                                   strstr(report->text, "\n[Result]\nVictory\n") != NULL,
                                   strstr(report->text, "\n[Result]\nDefeat\n") != NULL);
            }
        }
    }
    if (ok && header[3] >= 3) {
        uint8_t data[5 + 16 * CYBER_SCORE_BUCKETS];
        size_t n;
        while (ok && (n = fread(data, 1, sizeof data, f)) != 0) {
            if (n != sizeof data || data[4] > 1) {
                ok = 0;
                break;
            }
            user_t *user = user_by_id(get_le32(data));
            if (!user) continue;
            for (unsigned j = 0; j < CYBER_SCORE_BUCKETS; j++) {
                const uint8_t *in = data + 5 + 16 * j;
                cyber_score *score = &user->cyber[data[4]][j];
                *score = (cyber_score){get_le32(in), get_le32(in + 4), get_le32(in + 8), get_le32(in + 12)};
                ok = ok && (uint64_t)score->wins + score->losses <= score->battles;
            }
        }
    }
    if (fgetc(f) != EOF || ferror(f)) ok = 0;
    fclose(f);
    if (!ok) {
        fprintf(stderr, "invalid Cyber-Survival data in %s\n", path);
        stop();
    }
}

static cyber_deployment *cyber_find(uint32_t user, int plus) {
    for (unsigned i = 0; i < deployment_count; i++)
        if (deployments[i].user == user && deployments[i].plus == plus)
            return &deployments[i];
    return NULL;
}

static void cyber_log(cyber_report *report, const char *format, ...) {
    if (!report) return;
    const size_t room = sizeof report->text - report->length;
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(report->text + report->length, room, format, args);
    va_end(args);
    if (n >= 0 && (size_t)n < room) report->length += (uint16_t)n;
    else report->text[report->length] = 0;
}

static unsigned cyber_u16(const uint8_t *at) {
    return at[0] | (unsigned)at[1] << 8;
}

static unsigned cyber_roll(uint32_t *random, unsigned limit) {
    *random = *random * 1664525u + 1013904223u;
    return (*random >> 8) % limit;
}

static unsigned cyber_limit(unsigned value, unsigned max) {
    return value < max ? value : max;
}

static unsigned cyber_po_stat(const uint8_t *at) {
    const unsigned wire = cyber_limit(cyber_u16(at), 1000);
    return wire > 500 ? wire - 500 : 0;
}

/* PO+ projects its roster record into a canonical 0xA8-byte CRC input. */
static uint32_t cyber_soldier_crc(const uint8_t *record) {
    static const uint8_t fields[][3] = {
        {0x00, 0x88, 0x48}, {0x48, 0x00, 4}, {0x4c, 0x28, 4}, {0x50, 0x30, 4},
        {0x5c, 0x34, 4}, {0x60, 0x04, 4}, {0x64, 0x3c, 4}, {0x68, 0x5c, 2},
        {0x6c, 0x4c, 8}, {0x74, 0x40, 12}, {0x80, 0xd0, 11}, {0x8c, 0x74, 4},
        {0x90, 0xdc, 2}, {0x94, 0x78, 4}, {0x98, 0xde, 2}, {0x9a, 0x5e, 2},
        {0x9c, 0x60, 4}, {0xa0, 0x86, 2}, {0xa2, 0xdb, 1}, {0xa3, 0x23, 1},
    };
    uint8_t bytes[0xa8] = {0};
    for (size_t i = 0; i < sizeof fields / sizeof *fields; i++)
        memcpy(bytes + fields[i][0], record + fields[i][1], fields[i][2]);
    put_le32(bytes + 0x54, get_le32(record + 8) & 0xc05);
    put_le32(bytes + 0x58, get_le32(record + 12) & 0x1901);
    return crc32(bytes, sizeof bytes);
}

static int cyber_prisoner_kind(int plus, mpo_release release, unsigned kind) {
    if (!kind) return 0;
    /* PO's archetypes 9 to 26 and 39 are its unique characters (cyberval2 +0x409F8). */
    if (!plus) return !(kind >= 9 && kind <= 26) && kind != 39;
    if (kind < 20) return 0;
    const unsigned first = release == MPO_POP_JP ? 67 : release == MPO_POP_EU ? 71 : 59;
    const unsigned last = release == MPO_POP_JP ? 134 : release == MPO_POP_EU ? 82 : 121;
    return kind <= last && (kind < first || kind >= first + 3);
}

static int cyber_can_capture(const cyber_deployment *team) {
    const size_t stride = team->plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
    for (unsigned i = 0; i < 4; i++) {
        const unsigned kind = team->team[stride * i + 1];
        if (kind && !cyber_prisoner_kind(team->plus, (mpo_release)team->release, kind)) return 0;
    }
    return 1;
}

static int cyber_capture(cyber_deployment *winner, const cyber_deployment *loser, const uint8_t *slot) {
    const int plus = winner->plus;
    const mpo_release source = (mpo_release)loser->release, target = (mpo_release)winner->release;
    if (!loser->id || winner->prisoner_count >= 4 || !cyber_prisoner_kind(plus, source, slot[1])) return 0;
    const unsigned type = plus ? slot[1] - 1u : cyber_u16(slot + 24);
    /* Older clients omit their edition. Keep only same-ID types supported
     * by all three releases in that game. */
    int converted = -1;
    if (source && target)
        converted = mpo_soldier_type(source, target, type);
    else if (plus ? type >= 19 && type <= 45 && type != 24 && type != 26 : type >= 20 && type <= 45)
        converted = (int)type;
    if (converted < 0 || (plus && !cyber_prisoner_kind(plus, target, (unsigned)converted + 1))) return 0;

    const uint8_t *record = slot + CYBER_POP_RECORD_AT;
    if (plus && (get_le32(record + 4) != type || get_le32(record + 0x80) != cyber_soldier_crc(record)))
        return 0;
    uint8_t *prisoner = winner->prisoners[winner->prisoner_count++];
    memcpy(prisoner, slot, plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT);
    prisoner[0] = 3;
    prisoner[24] = (uint8_t)(converted + plus);
    memset(prisoner + 0x2c, 0, 12);  /* Equipment and ammunition stay behind. */
    if (plus) {
        prisoner[1] = (uint8_t)(converted + 1);
        uint8_t *recruit = prisoner + CYBER_POP_RECORD_AT;
        put_le32(recruit + 4, (uint32_t)converted);
        memset(recruit + 0x4c, 0, 8);
        put_le32(recruit + 0x80, cyber_soldier_crc(recruit));
    }
    return 1;
}

/* PO's stage replaces equipment IDs with a Cyber-Survival enumeration.
 * PO+ keeps the IDs, putting its item class in the high bit. */
static unsigned cyber_equipment(int plus, unsigned wire) {
    static const uint8_t po_equipment[] = {
        [1] = 3, [2] = 4, [3] = 5, [4] = 6, [5] = 7, [6] = 17,
        [7] = 8, [8] = 9, [9] = 10, [10] = 11, [11] = 12,
        [12] = 14, [13] = 15, [14] = 13, [15] = 16,
        [16] = 18, [17] = 19, [20] = 1, [21] = 2, [22] = 21, [23] = 32,
        [24] = 22, [25] = 23, [26] = 24, [27] = 26, [28] = 28, [29] = 29,
        [30] = 0x86, [31] = 0x87, [32] = 0x88, [33] = 0x89, [34] = 0x8b,
        [35] = 31, [36] = 30, [37] = 0x8a, [38] = 0x94,
        [39] = 0x81, [40] = 0x82, [41] = 0x83, [42] = 0x84,
        [43] = 0x85,
    };
    if (plus || !wire) return wire;
    if (wire < sizeof po_equipment && po_equipment[wire]) return po_equipment[wire];
    return 0xff;
}

static void cyber_report_name(char name[16], const char *source) {
    for (unsigned i = 0; i < 15; i++) {
        const unsigned char ch = (unsigned char)source[i];
        if (!ch) {
            memset(name + i, ' ', 15 - i);
            break;
        }
        name[i] = ch >= ' ' && ch < 127 && ch != '!' && ch != '/' ? (char)ch : '?';
    }
    name[15] = 0;
}

typedef struct {
    unsigned life, max_life, attempts, hits;
    uint8_t equipment[4], ammo[4];
    int default_loadout, type, actions, hit;
    unsigned kind, attack, busy;
    const uint8_t *record;
    char name[16];
} cyber_fighter;

typedef struct {
    const char *name;
    uint8_t range, attempts, power, plus_power;
    uint8_t stamina, area, weight, magazine[2];
} cyber_weapon;

enum { CYBER_SPLASH = 1, CYBER_BLAST = 2 };

enum {
    CYBER_PENTAZEMIN = 1u << 5,
    CYBER_BINOCULARS = 1u << 6,
    CYBER_THERMAL = 1u << 7,
    CYBER_NIGHT_VISION = 1u << 8,
    CYBER_DETECTOR = 1u << 9,
    CYBER_ARMOR = 1u << 10,
    CYBER_BOX = 1u << 11,
    CYBER_STEALTH = 1u << 20,
    CYBER_SHIELD = 1u << 30,
};

typedef struct {
    unsigned smoke, stun, chaff;
    struct { unsigned equipment, trap, distraction; } soldier[4];
} cyber_support;

static const char *const cyber_support_names[] = {
    [1] = "first aid kit (S)", [2] = "first aid kit (L)",
    [3] = "ration (S)", [4] = "ration (L)", [5] = "Pentazemin",
    [6] = "binoculars", [7] = "thermal goggles", [8] = "night vision goggles",
    [9] = "mine detector", [10] = "body armor", [11] = "cardboard box",
    [20] = "stealth camouflage", [22] = "stun grenade", [23] = "chaff grenade",
    [24] = "smoke grenade", [26] = "TNT", [28] = "Claymore",
    [29] = "magazine", [30] = "shield", [31] = "GA-KO",
};

/* The IDs are from the US clients. Range and action counts follow the
 * in-game explanation. Power is starting balance from player reports. */
static const cyber_weapon cyber_weapons[] = {
    [0]  = {"Close combat", 1, 2, 8, 8, 1, 0, 0, {0, 0}},
    [1]  = {"Survival knife", 1, 2, 3, 3, 0, 0, 1, {0, 0}},
    [2]  = {"Spetsnaz knife", 1, 2, 3, 3, 0, 0, 1, {0, 0}},
    [3]  = {"Mk22", 2, 2, 6, 10, 1, 0, 2, {8, 8}},
    [4]  = {"M1911A1", 2, 2, 6, 16, 0, 0, 2, {8, 7}},
    [5]  = {"SAA", 2, 2, 7, 18, 0, 0, 2, {6, 6}},
    [6]  = {"SCORPION", 3, 4, 4, 10, 0, 0, 3, {20, 30}},
    [7]  = {"UZI", 3, 5, 5, 10, 0, 0, 5, {32, 32}},
    [8]  = {"M16A1", 4, 4, 8, 8, 0, 0, 4, {20, 20}},
    [9]  = {"XM177E2", 4, 5, 9, 9, 0, 0, 5, {20, 20}},
    [10] = {"AK-47", 4, 5, 8, 8, 0, 0, 5, {30, 30}},
    [11] = {"M37", 2, 5, 13, 13, 0, CYBER_SPLASH, 5, {4, 4}},
    [12] = {"M870", 2, 6, 14, 14, 0, CYBER_SPLASH, 6, {6, 7}},
    [13] = {"M63", 4, 6, 12, 12, 0, 0, 6, {20, 100}},
    [14] = {"SVD", 5, 8, 25, 25, 0, 0, 8, {10, 10}},
    [15] = {"Mosin-Nagant", 5, 8, 25, 25, 1, 0, 8, {10, 1}},
    [16] = {"RPG-7", 5, 1, 30, 30, 0, CYBER_BLAST, 7, {1, 1}},
    [17] = {"M10", 3, 4, 4, 10, 0, 0, 4, {32, 30}},
    [18] = {"Laser", 3, 5, 20, 20, 0, 0, 35, {0, 8}},
    [19] = {"Machete", 5, 2, 5, 5, 0, 0, 2, {0, 0}},
    [21] = {"Grenade", 2, 1, 20, 20, 0, CYBER_BLAST, 3, {6, 0}},
    [32] = {"Bowie knife", 1, 2, 3, 3, 0, 0, 2, {0, 0}},
    [33] = {"FAMAS", 4, 4, 8, 8, 0, 0, 4, {30, 30}},
    [34] = {"M4A1", 4, 4, 8, 8, 0, 0, 4, {30, 30}},
    [35] = {"AKS-74u", 4, 4, 8, 8, 0, 0, 4, {30, 30}},
    [36] = {"M4 SOPMOD", 4, 4, 8, 8, 0, 0, 4, {30, 30}},
    [37] = {"P90", 3, 5, 5, 9, 0, 0, 4, {50, 50}},
    [38] = {"Survival knife", 1, 2, 3, 3, 0, 0, 1, {0, 0}},
    [39] = {"HF blade", 1, 4, 5, 5, 0, 0, 3, {0, 0}},
    [40] = {"Ninja sword", 1, 4, 5, 5, 0, 0, 3, {0, 0}},
    [41] = {"Mk23", 2, 2, 6, 16, 0, 0, 2, {12, 12}},
};

typedef struct {
    const cyber_weapon *weapon;
    uint8_t slot, targets, item;
} cyber_action;

/* The Commander's careers (record +0x3C, block +0x38 in both games): bit n is
 * career n + 1 of PO+'s Set Trade Conditions menu (ntmenu2) and of PO's career
 * names, the same 17 first. Effects as players describe them (unverified).
 * Percentages scale what the team deals, takes or gets from support items;
 * reload is a cost in turns added to the one a reload takes. */
typedef struct {
    int evasion, commander_evasion, hit, actions, reload, slow_reload, men_actions;
    unsigned attack, gun_attack, melee, grenade, defense, stamina_defense, heal, ration, support;
    unsigned smoke, stealth, trap, gun_actions, grenade_range, life_cut, retreat, team;
    int void_magazines, void_explosives, gambler, raiden, trap_dodge, handgun_reload, jonathan, steady;
} cyber_mods;

enum {
    CAREER_ARMS_SPECIALIST, CAREER_ELITE_ENGINEER, CAREER_ENGINEER, CAREER_CHEMIST, CAREER_DOCTOR,
    CAREER_NUTRITIONIST, CAREER_SURVEYOR, CAREER_SPY, CAREER_ARMS_DEALER, CAREER_POLITICIAN,
    CAREER_ATHLETE, CAREER_QUARTERBACK, CAREER_ARTIST, CAREER_SCOUT, CAREER_RESCUER, CAREER_GAMBLER,
    CAREER_DELIVERYMAN, CAREER_BAIT, CAREER_STUNTMAN, CAREER_HEADHUNTER, CAREER_ACUPUNCTURIST,
};

/* PO's client sends these six as career codes 1 to 6 (cyberval2 +0x3EDB4 in
 * all three releases), so they are the careers its Cyber-Survival knew. */
#define CYBER_PO_CAREERS (1u << CAREER_SPY | 1u << CAREER_QUARTERBACK | 1u << CAREER_ARTIST | \
                          1u << CAREER_SCOUT | 1u << CAREER_GAMBLER | 1u << CAREER_CHEMIST)

static cyber_mods cyber_commander(uint32_t careers) {
    cyber_mods m = {.attack = 100, .gun_attack = 100, .melee = 100, .grenade = 100, .defense = 100,
                    .stamina_defense = 100, .heal = 100, .ration = 100, .support = 100, .smoke = 100,
                    .stealth = 100, .trap = 100};
#define has(career) (careers >> (career) & 1)
    if (has(CAREER_ARMS_SPECIALIST)) m.gun_attack += 20;           /* guns +20% */
    if (has(CAREER_ELITE_ENGINEER)) m.support += 20;               /* support items +20% */
    if (has(CAREER_ENGINEER)) m.reload -= 1;                       /* reload cost -1 */
    if (has(CAREER_CHEMIST)) m.heal += 20, m.ration += 20;         /* rations and healing +20% */
    if (has(CAREER_DOCTOR)) m.heal += 30;                          /* healing +30% */
    if (has(CAREER_NUTRITIONIST)) m.ration += 30;                  /* rations +30% */
    if (has(CAREER_SURVEYOR)) m.trap_dodge = 1;                    /* traps voided half the time */
    if (has(CAREER_SPY)) m.life_cut = 10;                          /* opposing LIFE -10% at the start */
    if (has(CAREER_ARMS_DEALER)) m.gun_actions += 2;               /* +2 actions with guns */
    if (has(CAREER_ATHLETE)) m.actions += 2;                       /* +2 actions */
    if (has(CAREER_QUARTERBACK)) m.grenade_range += 1;             /* grenade range +1 */
    if (has(CAREER_ARTIST)) m.void_magazines = 1;                  /* opposing magazines void */
    if (has(CAREER_SCOUT)) m.evasion += 5;                         /* evasion +5 */
    if (has(CAREER_RESCUER)) m.stamina_defense -= 10;              /* Stamina damage -10% */
    if (has(CAREER_GAMBLER)) m.gambler = 1;                        /* half the time double damage, both ways */
    if (has(CAREER_DELIVERYMAN)) m.support += 10;                  /* support items +10% */
    if (has(CAREER_BAIT)) m.evasion += 5, m.commander_evasion -= 10; /* evasion +5, Commander -10 */
    if (has(CAREER_STUNTMAN)) m.stamina_defense -= 5, m.actions += 1; /* Stamina damage -5%, +1 action */
    if (has(CAREER_HEADHUNTER)) m.evasion += 5, m.attack += 5;     /* evasion +5, attack +5% */
    if (has(CAREER_ACUPUNCTURIST)) m.defense -= 10;                /* defense +10% */
#undef has
    return m;
}

/* Soldier kinds by PO+ JP type number: cyberval2's "SOLDIER TYPE:" names,
 * one list in JP's numbering in all three PO+ releases. PO's types 0 to 45
 * are the same characters. Hats, masks and revealing outfits are not kinds
 * the names tell. */
enum {
    KIND_OTHER, KIND_UNIQUE, KIND_SOVIET, KIND_FOX, KIND_SCIENTIST, KIND_MAINTENANCE,
    KIND_HIGH_RANK, KIND_OFFICIAL, KIND_HIGH_TECH, KIND_TENGU, KIND_GENOME,
};

static unsigned cyber_kind(int type) {
    if (type < 0) return KIND_OTHER;
    if (type < 20 || (type >= 67 && type <= 69)) return KIND_UNIQUE; /* 19 GAKO, 67-69 Raiden to Old Snake */
    if (type <= 23 || (type >= 58 && type <= 63)) return KIND_SOVIET; /* USSR male and female soldiers */
    if (type <= 26) return KIND_FOX;
    if (type >= 30 && type <= 35) return KIND_SCIENTIST;
    if (type >= 36 && type <= 38) return KIND_MAINTENANCE;
    if (type >= 39 && type <= 41) return KIND_HIGH_RANK;
    if (type == 42) return KIND_OFFICIAL;
    if (type == 55) return KIND_HIGH_TECH;
    if (type == 56) return KIND_TENGU;
    return type >= 70 && type <= 76 ? KIND_GENOME : KIND_OTHER;
}

/* EVA, Para-Medic, Ursula to Venus; female officers, female scientists, USSR
 * and Ocelot unit female soldiers. */
static int cyber_female(int type) {
    return type == 2 || type == 3 || (type >= 9 && type <= 12) || (type >= 27 && type <= 29) ||
           (type >= 33 && type <= 35) || (type >= 58 && type <= 66);
}

static int cyber_noncombatant(unsigned kind) {
    return kind == KIND_SCIENTIST || kind == KIND_MAINTENANCE || kind == KIND_OFFICIAL;
}

/* The slot's type in PO+ JP numbering, or -1. */
static int cyber_type(const cyber_deployment *d, const uint8_t *slot) {
    const unsigned type = d->plus ? slot[1] - 1u : cyber_u16(slot + 24);
    if (d->plus && d->release) return mpo_soldier_type((mpo_release)d->release, MPO_POP_JP, type);
    return type <= 45 ? (int)type : -1;
}

/* A team all of one kind, the Commander's kind or unique character, and his
 * careers, as players describe them (unverified; encyclopedia: network.md). */
static void cyber_rules(cyber_fighter fighter[2][4], const unsigned commander[2], const uint32_t careers[2],
                        int plus, cyber_mods mods[2]) {
    for (unsigned side = 0; side < 2; side++) {
        cyber_mods *m = &mods[side];
        *m = cyber_commander(careers[side]);
        unsigned team = ~0u, women = 1, sexes = 0, noncombatants = 1;
        for (unsigned i = 0; i < 4; i++) {
            const cyber_fighter *f = &fighter[side][i];
            if (!f->record) continue;
            team = team == ~0u || team == f->kind ? f->kind : KIND_OTHER;
            women &= cyber_female(f->type);
            sexes |= 1u << cyber_female(f->type);
            noncombatants &= cyber_noncombatant(f->kind);
        }
        m->team = team;
        if (team == KIND_SOVIET) m->hit += 5;
        if (team == KIND_FOX) m->hit += 5, m->evasion += 5;
        if (team == KIND_SCIENTIST) m->void_explosives = 1, m->heal += sexes == 3 ? 10 : 0;
        if (team == KIND_MAINTENANCE) m->slow_reload += 3;
        if (women) m->men_actions = -2;
        if (noncombatants) m->retreat = team == KIND_OFFICIAL ? 50 : 75;

        const cyber_fighter *lead = &fighter[side][commander[side]];
        switch (lead->kind) {
        case KIND_SCIENTIST: if (!cyber_female(lead->type)) m->trap += 50; break;
        case KIND_MAINTENANCE: m->reload -= 2; break;
        case KIND_OFFICIAL: m->actions -= plus ? 1 : 2; break;
        case KIND_HIGH_TECH: m->defense -= 10; break;
        case KIND_TENGU: m->evasion += 5; break;
        case KIND_GENOME: m->steady = 1; break;
        }
        switch (lead->type) {
        case 0: case 18: m->evasion += 10; break;                       /* Naked Snake */
        case 1: m->melee += 50; break;                                  /* Null */
        case 2: case 9: case 10: case 11: case 12: m->men_actions = -2; break; /* EVA, Ursula, Elisa, Teliko, Venus */
        case 3: m->heal += 20; break;                                   /* Para-Medic */
        case 4: m->handgun_reload = 1; break;                           /* Ocelot */
        case 5: m->evasion += 5; break;                                 /* Zero */
        case 6: m->void_magazines = 1; break;                           /* Raikov */
        case 8: m->smoke += 50; break;                                  /* Python */
        case 13: m->grenade += 50; break;                               /* Cunningham */
        case 15: m->stealth += 20; break;                               /* Sokolov */
        case 16: m->support += 50; break;                               /* Campbell */
        case 17: m->jonathan = 1; break;                                /* voids opposing attacks in turn 1 */
        case 67: m->raiden = 1; break;                                  /* melee x1.5 half the time */
        case 68: m->evasion += 10, m->hit -= 10; break;                 /* Johnny */
        case 69: m->attack += 20; break;                                /* Old Snake */
        }
    }
    for (unsigned side = 0; side < 2; side++) {
        const cyber_fighter *lead = &fighter[side][commander[side]];
        const int female_lead = cyber_female(lead->type) && (lead->kind == KIND_SOVIET || lead->kind == KIND_SCIENTIST);
        for (unsigned i = 0; i < 4; i++) {
            cyber_fighter *f = &fighter[side][i];
            if (!f->record) continue;
            const int man = !cyber_female(f->type);
            f->attack = 100;
            if (man) f->actions += mods[!side].men_actions + (female_lead ? 2 : 0);
            if (f->kind == KIND_FOX && lead->kind == KIND_FOX) f->attack += 20;
            if (f->kind == KIND_FOX && lead->type == 7) f->actions += 2;     /* Gene */
            if (f->kind == KIND_SOVIET && lead->kind == KIND_HIGH_RANK) f->hit += 20;
            if (f->kind == KIND_MAINTENANCE && lead->type == 14)             /* Sigint, LIFE +20% */
                f->life = f->max_life = f->max_life * 6 / 5;
            if (cyber_noncombatant(f->kind) && careers[side] >> CAREER_POLITICIAN & 1) f->actions -= 1;
        }
    }
}

static void cyber_apply_support(cyber_support *own, cyber_support *opponent, cyber_fighter team[4],
                                const cyber_fighter enemies[4], unsigned slot, unsigned item,
                                unsigned *stamina, unsigned max_stamina, int plus, uint32_t *random,
                                const cyber_mods *user, const cyber_mods *target) {
    const unsigned strength = slot == 2 ? 2 : 1;
    const unsigned amount = strength * (item % 2 ? 10 : 20) * user->support / 100;
    switch (item) {
    case 1:
    case 2: {
        cyber_fighter *ally = &team[slot];
        for (unsigned j = 0; j < 4; j++)
            if (team[j].life && team[j].life * ally->max_life < ally->life * team[j].max_life)
                ally = &team[j];
        ally->life = cyber_limit(ally->life + amount * user->heal / 100, ally->max_life);
        break;
    }
    case 3:
    case 4:
        *stamina = cyber_limit(*stamina + amount * user->ration / 100, max_stamina);
        break;
    case 22:
        opponent->stun += 10 * strength * user->support / 100;
        break;
    case 23:
        opponent->chaff = 1;
        break;
    case 24:
        own->smoke += 10 * strength * user->support / 100 * user->smoke / 100;
        break;
    case 26:
    case 28:
        own->soldier[slot].trap = strength * (item == 26 ? 10 : 20) * user->support / 100 * user->trap / 100;
        break;
    case 29:
        if (target->void_magazines) break;
        /* fall through */
    case 31: {
        unsigned targets[4], count = 0;
        for (unsigned j = 0; j < 4; j++)
            if (enemies[j].life) targets[count++] = j;
        if (item == 29 && count) targets[0] = targets[cyber_roll(random, count)], count = 1;
        for (unsigned j = 0; j < count; j++)
            opponent->soldier[targets[j]].distraction += strength * (plus ? 1 + cyber_roll(random, 3) : 3);
        break;
    }
    default:
        own->soldier[slot].equipment |= 1u << item;
        break;
    }
}

/* ponytail: one equipment action per soldier per turn. Reloads consume
 * that action. Support values and the original timing need battle traces. */
static void cyber_battle(cyber_deployment *a, cyber_deployment *b, uint32_t window) {
    cyber_deployment *team[2] = {a, b};
    cyber_fighter fighter[2][4] = {0};
    unsigned sense[2] = {0}, stamina[2] = {0}, max_stamina[2] = {0}, commander[2] = {0};
    uint32_t careers[2] = {0};
    cyber_report *reports[2] = {&a->reports[a->battles], &b->reports[b->battles]};
    uint32_t random = (a->id * 0x9e3779b9u) ^ b->id ^ window;
    char names[2][16];
    for (unsigned side = 0; side < 2; side++) {
        const user_t *u = user_by_id(team[side]->user);
        cyber_report_name(names[side], u ? u->player : team[side]->id ? "Unknown" : "[BOT] Patrol");
        const int plus = team[side]->plus;
        const size_t stride = plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
        for (unsigned i = 0; i < 4; i++) {
            const uint8_t *slot = team[side]->team + stride * i;
            if (!slot[1] || (team[side]->lost & (1u << i))) continue;
            cyber_fighter *f = &fighter[side][i];
            f->record = slot;
            const uint8_t *loadout = slot + 0x2c;
            f->default_loadout = plus && !(loadout[0] | loadout[1] | loadout[2] | loadout[3]);
            for (unsigned j = 0; j < 4; j++) {
                const unsigned equipment = f->default_loadout ? 5 : cyber_equipment(plus, loadout[j]);
                f->equipment[j] = (uint8_t)equipment;
                if (equipment < sizeof cyber_weapons / sizeof *cyber_weapons)
                    f->ammo[j] = cyber_weapons[equipment].magazine[plus];
            }
            f->max_life = plus ? cyber_limit(cyber_u16(slot + 18), 500) :
                                10 + cyber_po_stat(slot + 18) * 240 / 500;
            f->life = f->max_life ? f->max_life : 1;
            f->max_life = f->life;
            f->type = cyber_type(team[side], slot);
            f->kind = cyber_kind(f->type);
            cyber_report_name(f->name, (const char *)slot + 2);
            if (i == 3 || stamina[side] == 0) {
                commander[side] = i;
                careers[side] = get_le32(slot + 0x38) & (plus ? ~0u : CYBER_PO_CAREERS);
                sense[side] = cyber_limit(cyber_u16(slot + 22), 100);
                const unsigned max = plus ? cyber_limit(cyber_u16(slot + 20), 10000) * 10 :
                                            10000 + cyber_po_stat(slot + 20) * 90;
                stamina[side] = 1 + max / 100;
                max_stamina[side] = stamina[side];
            }
        }
    }
    cyber_mods mods[2];
    cyber_rules(fighter, commander, careers, a->plus, mods);
    for (unsigned side = 0; side < 2; side++)
        for (unsigned i = 0; i < 4 && mods[!side].life_cut; i++) {
            cyber_fighter *f = &fighter[side][i];
            if (f->life > 1) f->life -= cyber_limit(f->max_life * mods[!side].life_cut / 100, f->life - 1);
        }
    /* Senior officers win outright against an all-Soviet team; non-combatants
     * retreat, a loss, once the team has taken mods.retreat percent damage. */
    unsigned retreated[2] = {0};
    for (unsigned side = 0; side < 2; side++)
        retreated[!side] = mods[side].team == KIND_HIGH_RANK && mods[!side].team == KIND_SOVIET;
    for (unsigned side = 0; side < 2; side++) {
        *reports[side] = (cyber_report){.time = window};
        cyber_log(reports[side], "// %s vs %s\n[Attack Phase]\n", names[side], names[!side]);
        for (unsigned loser = 0; loser < 2; loser++)
            if (retreated[loser]) cyber_log(reports[side], "%s stands down\n", names[loser]);
    }
    const unsigned position[4] = {0, 0, 2, 1};
    unsigned detailed = 0, events = 0, support_events = 0;
    cyber_support effects[2] = {0};
    for (unsigned round = 0; round < 12 && stamina[0] && stamina[1] && !retreated[0] && !retreated[1]; round++) {
        cyber_action actions[2][4] = {0};
        unsigned order[8], count = 0, exertion[2] = {2, 2}, row[2][4];
        for (unsigned side = 0; side < 2; side++) {
            const int front = fighter[side][0].life || fighter[side][1].life;
            const int middle = fighter[side][3].life != 0;
            for (unsigned i = 0; i < 4; i++)
                row[side][i] = position[i] - (position[i] >= 1 && !front) - (position[i] >= 2 && !middle);
        }
        for (unsigned turn = 0; turn < 2; turn++) {
            const unsigned side = turn ^ (round & 1);
            for (unsigned i = 0; i < 4; i++) {
                cyber_fighter *f = &fighter[side][i];
                if (!f->life) continue;
                exertion[side]++;
                if (f->busy) {  /* still reloading */
                    f->busy--;
                    continue;
                }
                /* Left, upper, right, lower inventory positions. The client
                 * puts the four equipment bytes on the wire in reverse order. */
                const unsigned choice = cyber_roll(&random, 100);
                const unsigned slot = f->default_loadout ? 0 : choice < 40 ? 3 : choice < 70 ? 2 : choice < 90 ? 1 : 0;
                const unsigned equipment = f->equipment[slot];
                cyber_action *action = &actions[side][i];
                if (equipment & 0x80) {
                    const unsigned item = equipment & 0x7f;
                    if (item <= 20) action->item = (uint8_t)item;
                    continue;
                }
                if (equipment >= 22 && equipment <= 31) {
                    action->item = (uint8_t)equipment;
                    continue;
                }
                if (equipment >= sizeof cyber_weapons / sizeof *cyber_weapons || !cyber_weapons[equipment].name)
                    continue;
                const cyber_weapon *weapon = &cyber_weapons[equipment];
                const unsigned range = weapon->range + (equipment == 21 ? mods[side].grenade_range : 0);
                unsigned targets[4], reachable = 0;
                for (unsigned j = 0; j < 4; j++)
                    if (fighter[!side][j].life && 1 + row[side][i] + row[!side][j] <= range)
                        targets[reachable++] = j;
                if (!reachable) continue;
                action->weapon = weapon;
                action->slot = (uint8_t)slot;
                if (!weapon->area) targets[0] = targets[cyber_roll(&random, reachable)], reachable = 1;
                for (unsigned j = 0; j < reachable; j++) action->targets |= (uint8_t)(1u << targets[j]);
                unsigned at = count++;
                while (at) {
                    const unsigned previous = order[at - 1];
                    if (actions[previous / 4][previous % 4].weapon->weight <= weapon->weight) break;
                    order[at--] = previous;
                }
                order[at] = side * 4 + i;
            }
        }
        for (unsigned n = 0; n < count; n++) {
            const unsigned side = order[n] / 4, i = order[n] % 4;
            cyber_fighter *f = &fighter[side][i];
            const cyber_action *action = &actions[side][i];
            if (!f->life || !stamina[side] || !action->targets) continue;
            unsigned targets = action->targets;
            for (unsigned j = 0; j < 4; j++)
                if (!fighter[!side][j].life) targets &= ~(1u << j);
            if (!targets) continue;
            const cyber_weapon *weapon = action->weapon;
            if ((!round && mods[!side].jonathan) || (weapon->area == CYBER_BLAST && mods[!side].void_explosives))
                continue;
            const unsigned magazine = weapon->magazine[team[side]->plus];
            uint8_t *ammo = &f->ammo[action->slot];
            exertion[side] += weapon->weight / 4;
            if (magazine && !*ammo) {
                *ammo = (uint8_t)magazine;
                if (events++ < 8)
                    for (unsigned viewer = 0; viewer < 2; viewer++)
                        cyber_log(reports[viewer], "%s reloads %s\n", f->name, weapon->name);
                const unsigned id = (unsigned)(weapon - cyber_weapons);
                const int handgun = id == 3 || id == 4 || id == 5 || id == 41;
                const int cost = handgun && mods[side].handgun_reload ? 1 : 1 + mods[side].reload + mods[!side].slow_reload;
                if (cost > 0) {
                    f->busy = (unsigned)cost - 1;
                    continue;
                }
            }
            const int gun = magazine && weapon->area != CYBER_BLAST;
            const int melee = !weapon->magazine[0] && !weapon->magazine[1];
            const int count_actions = (int)weapon->attempts + mods[side].actions + f->actions +
                                      (gun ? (int)mods[side].gun_actions : 0);
            unsigned attempts = count_actions > 0 ? (unsigned)count_actions : 0;
            if (magazine) attempts = cyber_limit(attempts, *ammo);
            attempts -= cyber_limit(attempts, effects[side].soldier[i].distraction);
            if (!attempts) continue;
            unsigned *gear = &effects[side].soldier[i].equipment;
            for (unsigned j = 0; j < 4; j++) {
                unsigned *trap = &effects[!side].soldier[j].trap;
                if (!(targets & (1u << j)) || !*trap) continue;
                if (*gear & CYBER_DETECTOR) *gear &= ~CYBER_DETECTOR;
                else if (!mods[side].void_explosives && (!mods[side].trap_dodge || cyber_roll(&random, 2)))
                    f->life -= cyber_limit(f->life, *trap);
                *trap = 0;
                if (!f->life) break;
            }
            if (!f->life) continue;
            if (magazine) *ammo -= (uint8_t)attempts;
            const unsigned power = team[side]->plus ? weapon->plus_power : weapon->power;
            const int base_chance = 50 + (int)sense[side] / 5 - (int)sense[!side] / 5 - (int)effects[side].stun;
            for (unsigned j = 0; j < 4; j++) {
                cyber_fighter *enemy = &fighter[!side][j];
                if (!(targets & (1u << j))) continue;
                const unsigned defense = effects[!side].soldier[j].equipment;
                int chance = base_chance + mods[side].hit + f->hit - mods[!side].evasion -
                             (j == commander[!side] ? mods[!side].commander_evasion : 0);
                if (*gear & CYBER_BINOCULARS) chance += 40;
                if (!(*gear & CYBER_NIGHT_VISION)) chance -= (int)effects[!side].smoke;
                if ((defense & CYBER_BOX) && !(*gear & CYBER_THERMAL)) chance -= 40;
                if ((defense & CYBER_STEALTH) && !effects[!side].chaff) chance -= 50 * (int)mods[!side].stealth / 100;
                if ((*gear & CYBER_PENTAZEMIN) && (weapon == &cyber_weapons[14] || weapon == &cyber_weapons[15]))
                    chance = team[side]->plus ? 100 : chance * 2;
                const unsigned accuracy = chance > 0 ? cyber_limit((unsigned)chance, 100) : 0;
                unsigned hits = 0;
                for (unsigned shot = 0; shot < attempts; shot++) {
                    if ((defense & CYBER_SHIELD) && cyber_roll(&random, 100) < (team[!side]->plus ? 35u : 25u))
                        continue;
                    hits += cyber_roll(&random, 100) < accuracy;
                }
                unsigned dealt = hits * power * ((defense & CYBER_ARMOR) && !weapon->stamina ? 3u : 4u) / 4;
                dealt = dealt * mods[side].attack / 100 * f->attack / 100 * (gun ? mods[side].gun_attack : 100) / 100;
                if (melee) dealt = dealt * mods[side].melee / 100;
                if (melee && mods[side].raiden && cyber_roll(&random, 2)) dealt = dealt * 3 / 2;
                if (weapon == &cyber_weapons[21]) dealt = dealt * mods[side].grenade / 100;
                dealt = dealt * (weapon->stamina ? mods[!side].stamina_defense : mods[!side].defense) / 100;
                if ((mods[side].gambler || mods[!side].gambler) && cyber_roll(&random, 2)) dealt *= 2;
                f->attempts += attempts;
                f->hits += hits;
                if (weapon->stamina) stamina[!side] -= cyber_limit(stamina[!side], dealt);
                else enemy->life -= cyber_limit(enemy->life, dealt);
                if (detailed++ < 8) {
                    const unsigned maximum = weapon->stamina ? max_stamina[!side] : enemy->max_life;
                    const unsigned percent = cyber_limit(dealt * 100 / maximum, 100);
                    for (unsigned viewer = 0; viewer < 2; viewer++)
                        cyber_log(reports[viewer], "%s vs %s, %s: %u attack%s, %u hit%s, %u%% %s\n",
                                  f->name, enemy->name, weapon->name, attempts, attempts == 1 ? "" : "s",
                                  hits, hits == 1 ? "" : "s", percent,
                                  weapon->stamina ? "Stamina" : "LIFE");
                }
                cyber_action *response = &actions[!side][j];
                if (hits && enemy->life && stamina[!side] && !mods[!side].steady && (response->targets & (1u << i)) &&
                    weapon->area != CYBER_BLAST && response->weapon->area != CYBER_BLAST &&
                    weapon->weight < response->weapon->weight) {
                    response->targets = 0;
                    if (events++ < 8)
                        for (unsigned viewer = 0; viewer < 2; viewer++)
                            cyber_log(reports[viewer], "%s interrupted %s\n", f->name, enemy->name);
                }
            }
        }
        unsigned alive[2] = {0};
        cyber_support next[2] = {0};
        for (unsigned side = 0; side < 2; side++)
            for (unsigned i = 0; i < 4; i++) next[side].soldier[i].trap = effects[side].soldier[i].trap;
        for (unsigned side = 0; side < 2; side++) {
            for (unsigned i = 0; i < 4; i++) {
                cyber_fighter *f = &fighter[side][i];
                if (!f->life) continue;
                alive[side]++;
                const unsigned item = actions[side][i].item;
                if (!stamina[side] || item >= sizeof cyber_support_names / sizeof *cyber_support_names ||
                    !cyber_support_names[item]) continue;
                if (support_events++ < 5)
                    for (unsigned viewer = 0; viewer < 2; viewer++)
                        cyber_log(reports[viewer], "%s used %s\n", f->name, cyber_support_names[item]);
                cyber_apply_support(&next[side], &next[!side], fighter[side], fighter[!side], i, item,
                                    &stamina[side], max_stamina[side], team[side]->plus, &random,
                                    &mods[side], &mods[!side]);
            }
            stamina[side] -= cyber_limit(stamina[side], exertion[side]);
        }
        memcpy(effects, next, sizeof effects);
        if (alive[0] == 0 || alive[1] == 0) break;
        for (unsigned side = 0; side < 2; side++) {
            unsigned life = 0, maximum = 0;
            for (unsigned i = 0; i < 4; i++) life += fighter[side][i].life, maximum += fighter[side][i].max_life;
            if (!mods[side].retreat || (maximum - life) * 100 < maximum * mods[side].retreat) continue;
            retreated[side] = 1;
            for (unsigned viewer = 0; viewer < 2; viewer++) cyber_log(reports[viewer], "%s retreats\n", names[side]);
        }
    }
    /* Score remaining LIFE and endurance relative to each team's start. */
    unsigned score[2] = {0};
    for (unsigned side = 0; side < 2; side++) {
        unsigned life = 0, maximum = 0;
        for (unsigned i = 0; i < 4; i++) {
            const cyber_fighter *f = &fighter[side][i];
            life += f->life;
            maximum += f->max_life;
        }
        if (life && maximum && !retreated[side])
            score[side] = 1000 * life / maximum + 100 * stamina[side] / max_stamina[side];
    }
    for (unsigned side = 0; side < 2; side++) {
        cyber_deployment *d = team[side];
        cyber_deployment *opponent = team[!side];
        const int win = score[side] > score[!side], loss = score[side] < score[!side];
        const int capture = loss && cyber_can_capture(opponent);
        const unsigned prisoners_before = opponent->prisoner_count;
        d->battles++, d->wins += win, d->losses += loss;
        int retreat = d->retreat[0] == CYBER_RETREAT_THREE_LOSSES && d->losses >= 3;
        cyber_log(reports[side], "\n[Result]\n%s\n", win ? "Victory" : loss ? "Defeat" : "Draw");
        for (unsigned i = 0; i < 4; i++) {
            const cyber_fighter *f = &fighter[side][i];
            if (!f->record) continue;
            if (loss && !f->life) {
                d->lost |= (uint8_t)(1u << i);
                if (capture && cyber_capture(opponent, d, f->record))
                    d->captured |= (uint8_t)(1u << i);
            }
            if ((d->retreat[0] == CYBER_RETREAT_UNABLE && !f->life) ||
                (d->retreat[0] == CYBER_RETREAT_HALF_LIFE && f->life * 2 <= f->max_life))
                retreat = 1;
            cyber_log(reports[side], "%s: %u attacks, %u hits, %u/%u LIFE\n",
                      f->name, f->attempts, f->hits, f->life, f->max_life);
        }
        opponent->capture_wins += opponent->prisoner_count > prisoners_before;
        d->next_window = retreat ? UINT32_MAX : window + CYBER_PERIOD;
    }
}

static int cyber_has_survivors(const cyber_deployment *d) {
    const size_t stride = d->plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
    for (unsigned i = 0; i < 4; i++)
        if (d->team[i * stride + 1] && !(d->lost & (1u << i))) return 1;
    return 0;
}

static int cyber_waiting(const cyber_deployment *d, uint32_t window) {
    return !d->withdrawn && window && d->next_window <= window && d->battles < CYBER_BATTLES &&
           (d->retreat[0] != CYBER_RETREAT_THREE_LOSSES || d->losses < 3) && cyber_has_survivors(d);
}

/* Give an unmatched team a patrol opponent with the same active rows.
 * The patrol's stats and equipment are local balance, independent of SaveMPO. */
static void cyber_patrol(cyber_deployment *player, uint32_t window) {
    const int plus = player->plus;
    const size_t stride = plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
    /* Locally the patrol has an id, one per battle: battles fought in one
     * window differ, and PO's patrol soldiers can be taken prisoner (the
     * game makes them anew). A PO+ prisoner would be a copy of a record,
     * which the game deletes as the same soldier; PO+ wins bring volunteers. */
    cyber_deployment patrol = {.id = local_mode ? UINT32_MAX - player->battles : 0, .plus = (uint8_t)plus,
                               .release = player->release};
    static const char *const names[] = {"Forward One", "Forward Two", "Medic", "Patrol Leader"};
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *own = player->team + stride * i;
        if (!own[1] || (player->lost & (1u << i))) continue;
        uint8_t *slot = patrol.team + stride * i;
        slot[1] = plus ? 21 : 1;
        slot[24] = plus ? 21 : 20;
        memcpy(slot + 2, names[i], strlen(names[i]));
        const unsigned life = plus ? cyber_limit(cyber_u16(own + 18), 500) : 500 + cyber_po_stat(own + 18);
        const unsigned stamina = plus ? cyber_limit(cyber_u16(own + 20), 10000) : 500 + cyber_po_stat(own + 20);
        const unsigned base = plus ? 0 : 500;
        const unsigned patrol_life = base + 1 + (life - base) * 4 / 5;
        const unsigned patrol_stamina = base + (stamina - base) * 4 / 5;
        slot[18] = (uint8_t)patrol_life, slot[19] = (uint8_t)(patrol_life >> 8);
        slot[20] = (uint8_t)patrol_stamina, slot[21] = (uint8_t)(patrol_stamina >> 8);
        slot[22] = (uint8_t)cyber_limit(cyber_u16(own + 22), 45);
        slot[0x2c] = plus ? 5 : 3; /* SAA */
        slot[0x2d] = i == 2 ? (plus ? 0x81 : 39) : slot[0x2c];
        slot[0x2e] = slot[0x2f] = plus ? 6 : 4; /* SCORPION */
    }
    cyber_battle(player, &patrol, window);
}

static void cyber_tick(uint32_t now) {
    static cyber_deployment previous[MAX_CYBER_TEAMS];
    cyber_score previous_scores[MAX_CYBER_TEAMS][CYBER_SCORE_BUCKETS];
    int changed = 0;
    for (unsigned i = 0; i < deployment_count; i++) {
        cyber_deployment *a = &deployments[i];
        const uint32_t window = cyber_window(now, a->plus);
        if (!cyber_waiting(a, window)) continue;
        if (!changed) memcpy(previous, deployments, deployment_count * sizeof *deployments);
        cyber_deployment *opponent = NULL;
        for (unsigned j = i + 1; j < deployment_count; j++) {
            cyber_deployment *b = &deployments[j];
            if (a->plus != b->plus || !cyber_waiting(b, window)) continue;
            opponent = b;
            break;
        }
        if (opponent) cyber_battle(a, opponent, window);
        else cyber_patrol(a, window);
        changed = 1;
    }
    if (!changed) return;
    for (unsigned i = 0; i < deployment_count; i++) {
        const cyber_deployment *d = &deployments[i], *before = &previous[i];
        user_t *user = user_by_id(d->user);
        if (!user || d->battles == before->battles) continue;
        memcpy(previous_scores[i], user->cyber[d->plus], sizeof previous_scores[i]);
        cyber_record_score(user->cyber[d->plus], d->reports[d->battles - 1].time,
                           d->wins - before->wins, d->losses - before->losses);
    }
    if (!cyber_save()) {
        for (unsigned i = 0; i < deployment_count; i++) {
            const cyber_deployment *d = &deployments[i];
            user_t *user = user_by_id(d->user);
            if (user && d->battles != previous[i].battles)
                memcpy(user->cyber[d->plus], previous_scores[i], sizeof previous_scores[i]);
        }
        memcpy(deployments, previous, deployment_count * sizeof *deployments);
        fputs("web Cyber-Survival: cannot save battle results\n", stderr);
    }
}

static void cyber_deploy(client_t *c, uint32_t user, int plus, mpo_release release, const uint8_t *body, int instant) {
    const size_t stride = plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
    const size_t team_at = plus ? CYBER_TEAM_AT : CYBER_PO_TEAM_AT;
    const size_t retreat_size = plus ? 2 : 1;
    unsigned occupied = 0;
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *slot = body + team_at + i * stride;
        if (slot[0] != 0) {
            web_binary_reply(c, -1, NULL, 0);
            return;
        }
        occupied += slot[1] != 0;
    }
    if (occupied == 0) {
        web_binary_reply(c, -1, NULL, 0);
        return;
    }
    cyber_deployment *d = cyber_find(user, plus);
    if (d && !d->withdrawn) {
        /* Retrying a lost upload response returns the same deployment ID. */
        if ((d->release && release && d->release != release) ||
            memcmp(d->team, body + team_at, 4 * stride) || memcmp(d->retreat, body + 36, retreat_size)) {
            web_binary_reply(c, -1, NULL, 0);
            return;
        }
    } else {
        if (!d && deployment_count == MAX_CYBER_TEAMS)
            for (unsigned i = 0; i < deployment_count; i++)
                if (deployments[i].withdrawn && (!d || deployments[i].id < d->id))
                    d = &deployments[i];
        if ((!d && deployment_count == MAX_CYBER_TEAMS) || next_deployment == UINT32_MAX) {
            web_binary_reply(c, -4, NULL, 0);
            return;
        }
        const int add = d == NULL;
        if (add) d = &deployments[deployment_count++];
        const cyber_deployment previous = *d;
        *d = (cyber_deployment){.id = next_deployment++, .user = user, .plus = (uint8_t)plus, .release = (uint8_t)release};
        d->next_window = cyber_window(cyber_now(), plus) + CYBER_PERIOD;
        memcpy(d->retreat, body + 36, retreat_size);
        memcpy(d->team, body + team_at, 4 * stride);
        if (!cyber_save()) {
            *d = previous;
            deployment_count -= add;
            next_deployment--;
            web_binary_reply(c, -4, NULL, 0);
            return;
        }
    }
    /* Instant: the team fights all its battles now, against patrols. */
    for (unsigned k = 0; instant && k < CYBER_BATTLES && d->next_window != UINT32_MAX; k++) {
        d->next_window = 0;
        cyber_tick(cyber_now());
    }
    uint8_t answer[4];
    put_le32(answer, d->id);
    web_binary_reply(c, 0, answer, sizeof answer);
}

/* One stored DEFLATE block inside a gzip member. Reports are short, so
 * this keeps the server build dependency-free and fits either game's part. */
static size_t cyber_report_gzip(uint8_t *out, const cyber_report *report) {
    static const uint8_t header[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 255};
    const uint16_t size = report->length;
    memcpy(out, header, sizeof header);
    out[10] = 1;
    out[11] = size, out[12] = size >> 8;
    out[13] = (uint8_t)~out[11], out[14] = (uint8_t)~out[12];
    memcpy(out + 15, report->text, size);
    put_le32(out + 15 + size, crc32((const uint8_t *)report->text, size));
    put_le32(out + 19 + size, size);
    return 23 + size;
}

static void cyber_return_slot(uint8_t *out, const uint8_t *in, unsigned slot, size_t stride) {
    out[0] = (uint8_t)slot;
    memcpy(out + 1, in, 18);
    /* The returned slot inserts 16 bytes after the first name. */
    memcpy(out + 35, in + 18, stride - 18);
}

static void cyber_withdraw(client_t *c, uint32_t user, int plus, mpo_release release, uint32_t id) {
    cyber_deployment *d = cyber_find(user, plus);
    if (!d || d->id != id || (d->release && release && d->release != release)) {
        web_binary_reply(c, -1, NULL, 0);
        return;
    }
    if (!d->withdrawn) {
        d->withdrawn = 1;
        if (!cyber_save()) {
            d->withdrawn = 0;
            web_binary_reply(c, -4, NULL, 0);
            return;
        }
    }
    uint8_t reply[CYBER_MAX_REPLY] = {0};
    reply[0x31] = d->battles, reply[0x32] = d->wins, reply[0x33] = d->losses;
    const size_t stride = plus ? CYBER_SENT_SLOT : CYBER_PO_SENT_SLOT;
    const size_t returned_stride = stride + 17;
    const size_t first = plus ? CYBER_TEAM_REPLY_AT : CYBER_PO_TEAM_REPLY_AT;
    const size_t signed_size = plus ? CYBER_SIGNED_SIZE : CYBER_PO_SIGNED_SIZE;
    for (unsigned i = 0; i < 4; i++) {
        const uint8_t *in = d->team + i * stride;
        uint8_t *out = reply + first + i * returned_stride;
        cyber_return_slot(out, in, i, stride);
        if (d->lost & (1u << i)) out[1] = (d->captured & (1u << i)) ? 2 : 1;
    }
    if (cyber_has_survivors(d)) {
        for (unsigned i = 0; i < d->prisoner_count; i++)
            cyber_return_slot(reply + first + (4 + i) * returned_stride, d->prisoners[i], i, stride);
        if (plus)
            for (unsigned i = 0; i < (unsigned)(d->wins - d->capture_wins); i++)
                put_le32(reply + 0x44 + 4 * i, 0x100u | cyber_limit(d->wins - 1, 3));
    }
    size_t end = signed_size + 24;
    for (unsigned i = 0; i < d->battles; i++) {
        const cyber_report *report = &d->reports[i];
        const size_t length = cyber_report_gzip(reply + end, report);
        uint8_t *entry = reply + signed_size + 6 * i;
        entry[0] = (uint8_t)length, entry[1] = (uint8_t)(length >> 8);
        put_le32(entry + 2, report->time);
        end += length;
    }
    signed_web_reply(c, reply, signed_size, end);
}

typedef struct {
    const user_t *user;
    const cyber_score *score;
} cyber_rank;

static int cyber_rank_precedes(cyber_rank a, cyber_rank b) {
    const int64_t left = (int64_t)a.score->wins - a.score->losses;
    const int64_t right = (int64_t)b.score->wins - b.score->losses;
    if (left != right) return left > right;
    return a.user->id < b.user->id;
}

static void cyber_rankings(client_t *c, int plus, const uint8_t *body, uint32_t now) {
    const unsigned kind = body[0], last = body[1];
    if (kind > 2 || last > 1 || (!kind && last) || get_le32(body + 2)) {
        web_binary_reply(c, -1, NULL, 0);
        return;
    }
    const uint32_t period = kind ? cyber_period(now, kind) - last : 0;
    const unsigned bucket = cyber_bucket(kind, period);
    const unsigned limit = cyber_limit(get_le32(body + 6), CYBER_RANK_MAX);
    cyber_rank top[CYBER_RANK_MAX];
    unsigned count = 0;
    for (int i = 0; limit && i < user_count; i++) {
        const user_t *user = users[i];
        const cyber_score *score = &user->cyber[plus][bucket];
        if (!score->battles || score->period != period) continue;
        const cyber_rank entry = {user, score};
        unsigned at = count;
        while (at && cyber_rank_precedes(entry, top[at - 1])) at--;
        if (at == limit) continue;
        if (count < limit) count++;
        memmove(top + at + 1, top + at, (count - at - 1) * sizeof *top);
        top[at] = entry;
    }
    uint8_t reply[17 + 12 + 32 * CYBER_RANK_MAX] = {0};
    put_le32(reply + 17, count);
    for (unsigned i = 0; i < count; i++) {
        uint8_t *out = reply + 29 + 32 * i;
        put_le32(out, i + 1);
        memcpy(out + 4, top[i].user->player, 16);
        put_le32(out + 20, top[i].score->battles);
        put_le32(out + 24, top[i].score->wins);
        put_le32(out + 28, top[i].score->losses);
    }
    const size_t size = 29 + 32 * count;
    signed_web_reply(c, reply, size, size);
}

static int cyber_request(client_t *c, const char *path, const char *name, char *form, mpo_release release,
                         int instant) {
    const int up = !strcmp(name, "cyb_up.html"), down = !strcmp(name, "cyb_dl.html");
    const int rank = !strcmp(name, "cyb_get_rank.html");
    if (!up && !down && !rank) return 0;
    const int plus = strstr(path, "/cyberval_15/") != NULL;
    if (!plus && !strstr(path, "/cyberval/")) return 0;
    uint8_t body[CYBER_SENT_SIZE + 17];
    const size_t n = signed_web_body(form, body, sizeof body);
    const size_t expected = up ? (plus ? CYBER_SENT_SIZE : CYBER_PO_TEAM_AT + 4 * CYBER_PO_SENT_SLOT) : rank ? 30 : 24;
    user_t *user = n == expected ? user_by_id(get_le32(body + (rank ? 10 : 0)) & ~SAVEMPO_MARK) : NULL;
    const size_t token_at = up ? 4 : rank ? 14 : 8;
    if (!token_matches(user, body + token_at) ||
        (release != MPO_RELEASE_UNKNOWN && (release >= MPO_POP_US) != plus)) {
        web_binary_reply(c, -1, NULL, 0);
        return 1;
    }
    if (up) cyber_deploy(c, user->id, plus, release, body, instant);
    else if (down) cyber_withdraw(c, user->id, plus, release, get_le32(body + 4));
    else cyber_rankings(c, plus, body, cyber_now());
    return 1;
}

static mpo_release web_release(const char *query) {
    while (query && *query) {
        const size_t length = strcspn(query, "&");
        if (length == 14 && !strncmp(query, "disc=", 5)) {
            char disc[10];
            memcpy(disc, query + 5, 9);
            disc[9] = 0;
            return mpo_release_from_disc(disc);
        }
        query = query[length] ? query + length + 1 : NULL;
    }
    return MPO_RELEASE_UNKNOWN;
}

static uint32_t match_form_number(const char *form, const char *key, uint32_t fallback) {
    const size_t key_size = strlen(key);
    while (*form) {
        const size_t length = strcspn(form, "&");
        if (length > key_size + 1 && form[key_size] == '=' && !strncmp(form, key, key_size)) {
            uint32_t n = 0;
            for (size_t i = key_size + 1; i < length; i++) {
                if (form[i] < '0' || form[i] > '9') return fallback;
                const unsigned digit = (unsigned)(form[i] - '0');
                if (n > (UINT32_MAX - digit) / 10) return fallback;
                n = n * 10 + digit;
            }
            return n;
        }
        form += length + (form[length] != 0);
    }
    return fallback;
}

typedef struct {
    const user_t *user;
    const match_score *match;
    int32_t key;
} match_rank;

static int match_rank_order(const void *left, const void *right) {
    const match_rank *a = left, *b = right;
    if (a->key != b->key) return a->key > b->key ? -1 : 1;
    if (a->match->kills != b->match->kills) return a->match->kills > b->match->kills ? -1 : 1;
    if (a->match->deaths != b->match->deaths) return a->match->deaths < b->match->deaths ? -1 : 1;
    return (a->user->id > b->user->id) - (a->user->id < b->user->id);
}

static void match_rankings(client_t *c, int plus, const char *form, uint32_t now) {
    const unsigned term = match_form_number(form, "term", 0);
    const unsigned rule = match_form_number(form, "rule", MATCH_ALL_RULES);
    const int by_rating = match_form_number(form, "skey", 0) == 1;
    const unsigned limit = cyber_limit(match_form_number(form, "records", 100), 100);
    const uint32_t pid = match_form_number(form, "pid", 0) & ~SAVEMPO_MARK;
    const uint32_t week = jst_week(now);
    match_rank *ranks = user_count ? malloc((size_t)user_count * sizeof *ranks) : NULL;
    if (user_count && !ranks) {
        web_reply(c, "503 Service Unavailable", "", 0, "text/plain");
        return;
    }
    unsigned total = 0;
    for (int i = 0; term <= MATCH_WEEK && rule < MATCH_BOARDS && i < user_count; i++) {
        const user_t *user = users[i];
        const match_history *history = &user->matches[plus];
        const match_score *match = &history->scores[term][rule];
        if (!match->uploads || (term == MATCH_WEEK && history->week != week)) continue;
        ranks[total++] = (match_rank){user, match, by_rating ? (int32_t)match->vs_rating : match->game_score};
    }
    if (total > 1) qsort(ranks, total, sizeof *ranks, match_rank_order);
    unsigned from = cyber_limit(match_form_number(form, "from", 0), total);
    for (unsigned i = 0; pid && i < total; i++) {
        if (ranks[i].user->id != pid) continue;
        from = i > limit / 2 ? i - limit / 2 : 0;
        from = cyber_limit(from, total > limit ? total - limit : 0);
        break;
    }
    const unsigned shown = cyber_limit(total - from, limit);
    char text[16 * 1024];
    size_t n = (size_t)snprintf(text, sizeof text, "%u/%u\n%u\n", shown, total, now);
    for (unsigned i = from; i < from + shown; i++) {
        const match_rank *rank = &ranks[i];
        const match_score *m = rank->match;
        char name[16] = {0};
        for (size_t j = 0; j < sizeof name - 1 && rank->user->player[j]; j++) {
            const unsigned char ch = (unsigned char)rank->user->player[j];
            name[j] = ch >= 32 && ch != 127 ? (char)ch : '?';
        }
        const int wrote = plus ?
            snprintf(text + n, sizeof text - n, "%u,%u,%s,%u,%u,%u,%u,%" PRId32 ",0,%u,%u,0\n",
                     i + 1, rank->user->id, name, m->kills, m->deaths, m->white_flags, m->fulton,
                     m->game_score, m->vs_rating, rank->user->data_reloads) :
            snprintf(text + n, sizeof text - n, "%u,%u,%s,%u,%u,0,%" PRId32 ",0,%u\n",
                     i + 1, rank->user->id, name, m->kills, m->deaths, m->game_score, m->vs_rating);
        if (wrote < 0 || (size_t)wrote >= sizeof text - n) break;
        n += (size_t)wrote;
    }
    free(ranks);
    web_reply(c, "200 OK", text, n, "text/plain");
}

/* Answers once the request is complete; 0 closes the connection. */
static int web_input(client_t *c) {
    char *request = (char *)c->buffer, *end = strstr(request, "\r\n\r\n");
    if (!end)
        return c->have < WEB_HEAD; /* each piece rescans the headers */
    size_t body_at = end + 4 - request, body_length = 0;
    for (char *line = strstr(request, "\r\n"); line && line < end; line = strstr(line + 2, "\r\n"))
        if (!strncasecmp(line + 2, "Content-Length:", 15))
            body_length = strtoul(line + 17, NULL, 10);
    if (body_length > BUFFER_SIZE - 1 - body_at)
        return 0;
    if (c->have < body_at + body_length)
        return 1;
    char method[8] = "", path[1024] = "";
    sscanf(request, "%7s %1023s", method, path);
    char *query = strchr(path, '?');
    if (query) *query++ = 0;
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    uint8_t *data = NULL;
    size_t size = 0;
    const char *binary = "application/octet-stream";
    if (!strcmp(method, "POST")) {
        const mpo_release release = web_release(query);
        request[body_at + body_length] = 0;
        if (!strcmp(name, "reguser.html") || !strcmp(name, "deluser.html") || !strcmp(name, "chgpswd.html")) {
            account_request(c, name, request + body_at, body_length);
        } else if (!strcmp(name, "mg3getrank.html") || !strcmp(name, "mg3getrank15.html")) {
            match_rankings(c, !strcmp(name, "mg3getrank15.html"), request + body_at, (uint32_t)time(NULL));
        } else if (!cyber_request(c, path, name, request + body_at, release,
                                  local_mode && query && strstr(query, "instant=1")) &&
                   !trade_request(c, name, request + body_at, release >= MPO_POP_US ? release : MPO_RELEASE_UNKNOWN)) {
            printf("web POST %s\n", printable(path));
            web_reply(c, "404 Not Found", "", 0, binary);
        }
    } else if (!strcmp(method, "GET") && starts(name, "policy")) {
        if ((data = content("terms.txt", &size)))
            web_reply(c, "200 OK", data, size, "text/plain");
        else
            web_reply(c, "200 OK", "Play fair.\n", 11, "text/plain");
    } else if (!strcmp(method, "GET") && !strcmp(name, "list_ngword_utf8_lf.bin")) {
        /* Observed empty form: u32 count (little-endian), u32 24 (header size),
         * 16 zero bytes, then the words, one per line. */
        char *words = (char *)content("ngwords.txt", &size);
        uint8_t *list = calloc(24 + size + 1, 1);
        if (!list) {
            free(words);
            return 0;
        }
        size_t n = 24;
        uint32_t count = 0;
        for (char *w = words ? strtok(words, " \t\r\n") : NULL; w; w = strtok(NULL, " \t\r\n")) {
            size_t len = strlen(w);
            memcpy(list + n, w, len);
            list[n + len] = '\n';
            n += len + 1, count++;
        }
        put_le32(list, count), put_le32(list + 4, 24);
        web_reply(c, "200 OK", list, n, binary);
        free(words);
        free(list);
    } else if (!strcmp(method, "GET") && ((!strcmp(name, "weapon_params.bin") && (data = content("weapon_params.bin", &size))) ||
                                          (starts(name, "lobby") && (data = content("banner.bin", &size))))) {
        web_reply(c, "200 OK", data, size, binary);
    } else if (!strcmp(method, "GET") && starts(name, "online_faq") && (data = content("faq.txt", &size))) {
        web_reply(c, "200 OK", data, size, "text/plain");
    } else {
        printf("web not found %s", printable(method));
        printf(" %s\n", printable(path)); /* printable's buffer is shared */
        web_reply(c, "404 Not Found", "", 0, binary);
    }
    free(data);
    return 0;
}

/* --- STUN (RFC 5389 binding requests only) ------------------------------------ */

static void stun(sock_t fd) {
    uint8_t in[512], out[20 + 24];
    struct sockaddr_in from;
    socklen_t from_length = sizeof from;
    int n = recvfrom(fd, (char *)in, sizeof in, 0, (struct sockaddr *)&from, &from_length);
    if (n < 20 || in[0] != 0 || in[1] != 1 || from.sin_family != AF_INET)
        return;
    uint32_t ip = ntohl(from.sin_addr.s_addr), cookie = 0x2112A442;
    uint16_t port = ntohs(from.sin_port), xport = port ^ (cookie >> 16);
    memset(out, 0, sizeof out);
    out[1] = 0x01, out[0] = 0x01, out[3] = 24;
    memcpy(out + 4, in + 4, 16);
    uint8_t *a = out + 20;
    a[1] = 0x01, a[3] = 8, a[5] = 1, a[6] = port >> 8, a[7] = (uint8_t)port, put_u32(a + 8, ip);
    a += 12;
    a[1] = 0x20, a[3] = 8, a[5] = 1, a[6] = xport >> 8, a[7] = (uint8_t)xport, put_u32(a + 8, ip ^ cookie);
    sendto(fd, (const char *)out, sizeof out, 0, (struct sockaddr *)&from, from_length);
}

/* --- Main ------------------------------------------------------------------- */

static sock_t listen_on(int type, uint16_t port) {
    struct sockaddr_in at = {0};
    at.sin_family = AF_INET, at.sin_port = htons(port);
    at.sin_addr.s_addr = htonl(local_mode ? INADDR_LOOPBACK : INADDR_ANY);
    sock_t fd = socket(AF_INET, type, 0);
#ifndef _WIN32
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
    if (fd == INVALID_SOCKET || bind(fd, (struct sockaddr *)&at, sizeof at) ||
        (type == SOCK_STREAM && listen(fd, 16))) {
        fprintf(stderr, "port %u: ", port);
        die("bind");
    }
    return fd;
}

#ifndef MPO_SERVER_EMBEDDED
static void default_address(void) {
    struct sockaddr_in probe = {0}, local;
    socklen_t length = sizeof local;
    probe.sin_family = AF_INET, probe.sin_port = htons(9), probe.sin_addr.s_addr = htonl(0xC0000201);
    sock_t fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (connect(fd, (struct sockaddr *)&probe, sizeof probe) ||
        getsockname(fd, (struct sockaddr *)&local, &length))
        die("finding this host's address (use --address)");
    snprintf(address, sizeof address, "%s", inet_ntoa(local.sin_addr));
    closesocket(fd);
}
#endif

static void close_client(int i) {
    printf("%s %s closed\n", KIND_NAMES[clients[i].kind], clients[i].peer);
    end_games(clients[i].fd);
    if (clients[i].kind == LOBBY)
        for (int j = 0; j < game_count; j++)
            for (unsigned k = 1; k < sizeof games[j].players / sizeof *games[j].players; k++)
                if (games[j].players[k].connection == clients[i].fd)
                    games[j].players[k].active = 0;
    closesocket(clients[i].fd);
    free(clients[i].buffer);
    clients[i] = clients[--client_count];
}

static void serve(const sock_t listeners[4], sock_t udp);

#ifndef MPO_SERVER_EMBEDDED
int main(int argc, char **argv) {
    const char *game = NULL, *positional[4];
    int web_port = 80, positionals = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (int i = 1; i < argc; i++) {
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--data") && value)
            snprintf(data_dir, sizeof data_dir, "%s", value), i++;
        else if (!strcmp(argv[i], "--game") && value)
            game = value, i++;
        else if (!strcmp(argv[i], "--address") && value)
            snprintf(address, sizeof address, "%s", value), i++;
        else if (!strcmp(argv[i], "--web-port") && value)
            web_port = atoi(value), i++;
        else if (argv[i][0] != '-' && positionals < 4)
            positional[positionals++] = argv[i];
        else
            return fputs(USAGE, stderr), 2;
    }
    if (positionals && !(positionals == 4 && !strcmp(positional[0], "adduser")))
        return fputs(USAGE, stderr), 2;
    make_dirs(data_dir);
    load_accounts();
    player_lists_load();
    save_serials_load();
    match_scores_load();
    trades_load();
    if (positionals) {
        switch (register_user(positional[1], positional[2], positional[3], 0)) {
        case ACCOUNT_OK: return 0;
        case REGISTER_BAD_LOGIN:
        case REGISTER_BAD_PASSWORD:
        case REGISTER_BAD_PLAYER:
            fputs("names are 1 to 16 characters, passwords 6 to 64, without leading spaces or control characters\n",
                  stderr);
            break;
        case REGISTER_LOGIN_TAKEN: fprintf(stderr, "exists %s\n", positional[1]); break;
        default: break;  /* reported by register_user */
        }
        return 1;
    }
    cyber_load();
    if (game)
        make_weapon_params(game);
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa))
        die("WSAStartup");
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    blowfish_init(CIPHER_KEY, sizeof CIPHER_KEY);
    if (!address[0])
        default_address();
    sock_t listeners[4] = {listen_on(SOCK_STREAM, GATE_PORT), listen_on(SOCK_STREAM, ACCOUNT_PORT),
                           listen_on(SOCK_STREAM, LOBBY_PORT), listen_on(SOCK_STREAM, (uint16_t)web_port)};
    sock_t udp = listen_on(SOCK_DGRAM, STUN_PORT);
    printf("serving as %s: gate %d, account %d, lobby %d, STUN %d, web %d; %d accounts\n", address,
           GATE_PORT, ACCOUNT_PORT, LOBBY_PORT, STUN_PORT, web_port, user_count);
    serve(listeners, udp);
    return 1;
}
#endif

static void serve(const sock_t listeners[4], sock_t udp) {
    for (;;) {
        fd_set ready;
        FD_ZERO(&ready);
        sock_t top = udp;
        FD_SET(udp, &ready);
        for (int i = 0; i < 4; i++) {
            FD_SET(listeners[i], &ready);
            top = listeners[i] > top ? listeners[i] : top;
        }
        for (int i = 0; i < client_count; i++) {
            FD_SET(clients[i].fd, &ready);
            top = clients[i].fd > top ? clients[i].fd : top;
        }
        struct timeval timeout = {5, 0}; /* also how often idle connections are looked at */
        if (select((int)top + 1, &ready, NULL, NULL, &timeout) < 0) {
#ifndef _WIN32
            if (errno == EINTR)
                continue;
#endif
            if (local_mode)
                return; /* inside a game: stop serving, never end the game */
            die("select");
        }
        const time_t now = time(NULL);
        cyber_tick(cyber_now());
        if (FD_ISSET(udp, &ready))
            stun(udp);
        for (int k = 0; k < 4; k++) {
            if (!FD_ISSET(listeners[k], &ready))
                continue;
            struct sockaddr_in from;
            socklen_t length = sizeof from;
            sock_t fd = accept(listeners[k], (struct sockaddr *)&from, &length);
            if (fd == INVALID_SOCKET)
                continue;
            const char *ip = inet_ntoa(from.sin_addr);
            int same = 0;
            for (int i = 0; i < client_count; i++)
                same += !strcmp(clients[i].ip, ip);
            uint8_t *buffer = NULL;
            if (client_count == MAX_CLIENTS || same >= MAX_CLIENTS_PER_ADDRESS ||
#ifndef _WIN32
                fd >= FD_SETSIZE ||  /* FD_SET past the set is undefined */
#endif
                !(buffer = malloc(BUFFER_SIZE))) {
                closesocket(fd);
                continue;
            }
#ifdef _WIN32
            DWORD send_timeout = SEND_TIMEOUT * 1000;
#else
            struct timeval send_timeout = {SEND_TIMEOUT, 0};
#endif
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&send_timeout, sizeof send_timeout);
            client_t *c = &clients[client_count++];
            memset(c, 0, sizeof *c);
            c->fd = fd, c->kind = (enum kind)k, c->buffer = buffer, c->seen = now;
            snprintf(c->peer, sizeof c->peer, "%s:%u", ip, ntohs(from.sin_port));
            snprintf(c->ip, sizeof c->ip, "%s", ip);
            if (k != WEB)
                printf("%s %s connected\n", KIND_NAMES[k], c->peer);
        }
        for (int i = client_count - 1; i >= 0; i--) {
            client_t *c = &clients[i];
            int n = 0;
            if (FD_ISSET(c->fd, &ready)) {
                n = recv(c->fd, (char *)c->buffer + c->have, (int)(BUFFER_SIZE - 1 - c->have), 0);
                if (n > 0) {
                    c->have += n;
                    c->buffer[c->have] = 0;
                    if (c->kind != WEB) c->seen = now; /* a web request has WEB_IDLE in all */
                } else if (n == 0) {
                    n = -1; /* closed by the peer */
                }
            }
            if (n >= 0 && now - c->seen >= (c->kind == WEB ? WEB_IDLE : GAME_IDLE))
                n = -1; /* silent, or trickling, too long */
            else if (n == 0)
                continue;
            send_deadline = time(NULL) + SEND_TIMEOUT;
            if (n < 0 || !(c->kind == WEB ? web_input(c) : game_input(c)) || c->have == BUFFER_SIZE - 1) {
                if (c->kind == WEB) {
                    closesocket(c->fd);
                    free(c->buffer);
                    clients[i] = clients[--client_count];
                } else {
                    close_client(i);
                }
            }
        }
    }
}

#ifdef MPO_SERVER_EMBEDDED
/* A game's own Cyber-Survival: the server inside the game, on this computer
 * only (127.0.0.1), with its data in DIR and its weapon table made from the
 * game's executable GAME. mpo_local_open answers 0 and the web port, or -1
 * when it cannot start (a port in use, unreadable data); mpo_local_serve then
 * serves on the calling thread and does not return. */
static sock_t local_sockets[5] = {INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET};

int mpo_local_open(const char *dir, const char *game, unsigned short *web_port) {
    jmp_buf failed;
    if (setjmp(failed)) {
        die_jump = NULL;
        for (int i = 0; i < 5; i++)
            if (local_sockets[i] != INVALID_SOCKET)
                closesocket(local_sockets[i]), local_sockets[i] = INVALID_SOCKET;
        return -1;
    }
    die_jump = &failed;
    local_mode = 1;
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    snprintf(address, sizeof address, "127.0.0.1");
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa))
        die("WSAStartup");
#endif
    make_dirs(data_dir);
    load_accounts();
    player_lists_load();
    save_serials_load();
    match_scores_load();
    trades_load();
    cyber_load();
    make_weapon_params(game);
    blowfish_init(CIPHER_KEY, sizeof CIPHER_KEY);
    const uint16_t ports[4] = {GATE_PORT, ACCOUNT_PORT, LOBBY_PORT, 0};
    for (int i = 0; i < 4; i++)
        local_sockets[i] = listen_on(SOCK_STREAM, ports[i]);
    local_sockets[4] = listen_on(SOCK_DGRAM, STUN_PORT);
    struct sockaddr_in at;
    socklen_t length = sizeof at;
    if (getsockname(local_sockets[3], (struct sockaddr *)&at, &length))
        die("getsockname");
    *web_port = ntohs(at.sin_port);
    die_jump = NULL;
    printf("local server: %s, web %u, %d accounts\n", data_dir, (unsigned)*web_port, user_count);
    return 0;
}

void mpo_local_serve(void) {
    serve(local_sockets, local_sockets[4]);
}
#endif
