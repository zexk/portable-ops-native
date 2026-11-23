/* cc -std=gnu99 -O2 scripts/test-account-registration.c -o out/test-account-registration */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main
#include <assert.h>

static void post(const char *body, const char *expected) {
    int fds[2];
    uint8_t request[BUFFER_SIZE];
    char response[256] = "";
    int n = snprintf((char *)request, sizeof request,
                     "POST /us/mpo/reguser/reguser.html HTTP/1.0\r\nContent-Length: %zu\r\n\r\n%s",
                     strlen(body), body);
    assert(n > 0 && (size_t)n < sizeof request);
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    client_t c = {.fd = fds[0], .kind = WEB, .buffer = request, .have = (size_t)n - 1};
    assert(web_input(&c) == 1);
    c.have++;
    assert(web_input(&c) == 0);
    close(fds[0]);
    assert(recv(fds[1], response, sizeof response - 1, MSG_WAITALL) > 0);
    close(fds[1]);
    assert(!strncmp(response, "HTTP/1.0 200 OK\r\n", 17));
    const char *reply = strstr(response, "\r\n\r\n");
    assert(reply && !strcmp(reply + 4, expected));
}

static void authenticate(client_t *c, const char *name, const char *password, uint32_t id) {
    uint8_t proof[32] = {0};
    put_fixed(proof, name, 16);
    hmac_md5(proof + 16, name, strlen(name), c->challenge, c->challenge_length,
             password, strlen(password));
    blowfish(proof, sizeof proof, 0);
    assert(account(c, 0x3003, proof, sizeof proof));
    assert(c->user && c->user->id == id);
}

int main(void) {
    char dir[] = "/tmp/mpo-registration-XXXXXX", path[1200];
    assert(mkdtemp(dir));
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    snprintf(path, sizeof path, "%s/accounts.txt", dir);
    FILE *f = fopen(path, "wb");
    assert(f);
    const char original[] = "# Existing accounts\n7\tLEGACY\tEXISTING\tVETERAN";
    assert(fputs(original, f) >= 0 && !fclose(f));
    load_accounts();
    blowfish_init(CIPHER_KEY, sizeof CIPHER_KEY);

    int fds[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
    client_t c = {.fd = fds[0], .kind = ACCOUNT, .challenge_length = 16};
    authenticate(&c, "LEGACY", "EXISTING", 7);
    user_t *legacy = c.user;
    char token[17];
    strcpy(token, legacy->token);
    post("name=rookie&passwd=test%2Bpass&pname=Fox+Hound&version=10", "0\n");
    post("version=15&pname=Ocelot&name=ADAMS&passwd=PORTABLE", "0\n");
    assert(c.user == user_by_id(7) && !strcmp(legacy->token, token));
    authenticate(&c, "ROOKIE", "test+pass", 8);
    assert(!strcmp(c.user->player, "FOX HOUND"));

    post("name=Rookie&passwd=PORTABLE&pname=Other&version=15", "1\n");
    post("name=Other&passwd=PORTABLE&pname=fox%20hound&version=15", "3\n");
    post("name=Other&passwd=PORTABLE&pname=Other&version=15", "1\n");
    post("name=Other&passwd=PORTABLE%00EXTRA&pname=Alias&version=15", "1\n");
    post("name=Other&passwd=PORTABLE%0AEXTRA&pname=Alias&version=15", "1\n");
    post("name=+Other&passwd=PORTABLE&pname=Alias&version=15", "1\n");
    post("name=Other&name=Legacy&passwd=PORTABLE&pname=Alias&version=15", "1\n");
    post("name=Other&passwd=PORTABLE&pname=Alias&version=99", "1\n");
    snprintf(data_dir, sizeof data_dir, "%s/unavailable", dir);
    post("name=Other&passwd=PORTABLE&pname=Alias&version=15", "1\n");
    assert(user_count == 3 && !user_by_id(10));
    snprintf(data_dir, sizeof data_dir, "%s", dir);

    uint8_t *saved = read_file(path, NULL);
    assert(saved && !memcmp(saved, original, sizeof original - 1));
    free(saved);
    for (int i = 0; i < user_count; i++)
        free(users[i]);
    free(users);
    users = NULL, user_count = 0, next_id = 1;
    load_accounts();
    assert(user_count == 3 && next_id == 10);
    authenticate(&c, "ADAMS", "PORTABLE", 9);
    assert(!strcmp(c.user->player, "OCELOT"));
    close(fds[0]);
    close(fds[1]);
    assert(!unlink(path) && !rmdir(dir));
}
