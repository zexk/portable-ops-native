/* cc -std=gnu99 -O2 scripts/test-account-registration.c -o out/test-account-registration */
#define main mpo_server_main
#include "../server/mpo_server.c"
#undef main
#include <assert.h>

static void post_to(const char *page, const char *body, const char *expected) {
    int fds[2];
    uint8_t request[BUFFER_SIZE];
    char response[256] = "";
    int n = snprintf((char *)request, sizeof request,
                     "POST /us/mpo/reguser/%s HTTP/1.0\r\nContent-Length: %zu\r\n\r\n%s",
                     page, strlen(body), body);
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

static void post(const char *body, const char *expected) { post_to("reguser.html", body, expected); }

static void authenticate(client_t *c, const char *name, const char *password, uint32_t id) {
    uint8_t proof[32] = {0};
    c->challenge_length = 16; /* a fresh 3001 challenge: each is good for one attempt */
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
    const uint8_t no_token[16] = {0};
    assert(!token_matches(user_by_id(7), no_token)); /* no login yet: no session */
    authenticate(&c, "LEGACY", "EXISTING", 7);
    user_t *legacy = c.user;
    char token[17];
    strcpy(token, legacy->token);
    post("name=rookie&passwd=test%2Bpass&pname=Fox+Hound&version=10", "0\n");
    post("version=15&pname=Ocelot&name=ADAMS&passwd=PORTABLE", "0\n");
    assert(c.user == user_by_id(7) && !strcmp(legacy->token, token));
    authenticate(&c, "ROOKIE", "test+pass", 8);
    assert(!strcmp(c.user->player, "FOX HOUND"));

    /* Statuses as ntmenu2's tables show them: 11 account ID in use, 12
     * player name in use, 1-3 a short field, 9 failed. */
    post("name=Rookie&passwd=PORTABLE&pname=Other&version=15", "11\n");
    post("name=Other&passwd=PORTABLE&pname=fox%20hound&version=15", "12\n");
    post("name=Ot&passwd=PORTABLE&pname=Alias&version=15", "1\n");
    post("name=Other&passwd=SHORT&pname=Alias&version=15", "2\n");
    post("name=Other&passwd=PORTABLE&pname=Al&version=15", "3\n");
    post("name=Other&passwd=PORTABLE&pname=Other&version=15", "9\n");
    post("name=Other&passwd=PORTABLE%00EXTRA&pname=Alias&version=15", "9\n");
    post("name=Other&passwd=PORTABLE%0AEXTRA&pname=Alias&version=15", "2\n");
    post("name=+Other&passwd=PORTABLE&pname=Alias&version=15", "1\n");
    post("name=Other&name=Legacy&passwd=PORTABLE&pname=Alias&version=15", "9\n");
    post("name=Other&passwd=PORTABLE&pname=Alias&version=99", "9\n");
    snprintf(data_dir, sizeof data_dir, "%s/unavailable", dir);
    post("name=Other&passwd=PORTABLE&pname=Alias&version=15", "9\n");
    post_to("chgpswd.html", "name=ADAMS&passwd=PORTABLE&pswdnew=NEWPASS", "1\n");
    post_to("deluser.html", "name=ADAMS&passwd=PORTABLE", "1\n");
    assert(user_count == 3 && !user_by_id(10) && user_by_id(9) && !strcmp(user_by_id(9)->password, "PORTABLE"));
    snprintf(data_dir, sizeof data_dir, "%s", dir);

    uint8_t *saved = read_file(path, NULL);
    assert(saved && !memcmp(saved, original, sizeof original - 1));
    free(saved);

    /* Change password: 10 for a wrong password or account, 1 for a bad new one. */
    post_to("chgpswd.html", "name=ADAMS&passwd=WRONGPASS&pswdnew=NEWPASS", "10\n");
    post_to("chgpswd.html", "name=NOBODY&passwd=PORTABLE&pswdnew=NEWPASS", "10\n");
    post_to("chgpswd.html", "name=ADAMS&passwd=PORTABLE&pswdnew=SHORT", "1\n");
    post_to("chgpswd.html", "name=ADAMS&passwd=PORTABLE", "1\n");
    post_to("chgpswd.html", "name=adams&passwd=PORTABLE&pswdnew=NEWPASS", "0\n");
    authenticate(&c, "ADAMS", "NEWPASS", 9);

    /* Delete: the account goes, its id stays taken, its names come free. */
    user_by_id(8)->matches[0].scores[0][0].uploads = 1;
    post_to("deluser.html", "name=ROOKIE&passwd=WRONGPASS", "10\n");
    post_to("deluser.html", "name=ROOKIE&passwd=test%2Bpass&pswdnew=NEWPASS", "1\n");
    user_t *rookie = user_by_id(8);
    post_to("deluser.html", "name=ROOKIE&passwd=test%2Bpass", "0\n");
    assert(!user_by_id(8) && !user_by_name("ROOKIE") && rookie->deleted && !rookie->matches[0].scores[0][0].uploads);
    post_to("deluser.html", "name=ROOKIE&passwd=test%2Bpass", "10\n");
    post("name=Rookie&passwd=PORTABLE&pname=Fox+Hound&version=15", "0\n");
    assert(user_by_name("ROOKIE")->id == 10);
    post_to("deluser.html", "name=ROOKIE&passwd=PORTABLE", "0\n");

    saved = read_file(path, NULL);
    assert(saved && !memcmp(saved, original, sizeof original - 1) && strstr((char *)saved, "\n8\n") &&
           strstr((char *)saved, "\n10\n") && strstr((char *)saved, "9\tADAMS\tNEWPASS\tOCELOT\n"));
    free(saved);
    for (int i = 0; i < user_count; i++)
        free(users[i]);
    free(users);
    users = NULL, user_count = 0, next_id = 1;
    load_accounts();
    assert(user_count == 2 && next_id == 11 && !user_by_id(8) && !user_by_name("ROOKIE"));
    authenticate(&c, "ADAMS", "NEWPASS", 9);
    assert(!strcmp(c.user->player, "OCELOT"));
    close(fds[0]);
    close(fds[1]);
    assert(!unlink(path) && !rmdir(dir));
}
