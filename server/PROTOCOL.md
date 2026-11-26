# Portable Ops online protocol

What the game (PO+ US, ULUS10290) speaks to its servers, as observed from our
own client with `MGSPOP_NET_CAPTURE` and read from the game's code. EBOOT
addresses are ELF virtual addresses (add 0x08804000 for guest memory).
`server/decode.py` decodes a capture.

## Servers

The client resolves Konami's names (SaveMGO's redirections in
`common/host/savempo.hpp`) and then follows the gate's server list:

| Port | Role | Notes |
|---|---|---|
| TCP 5731 | gate | server list, news |
| TCP 5732 | account | login |
| TCP 5734 | lobby | lobby, games, rankings |
| UDP 3478 | STUN | `mpostun{us,eu,jp}` |
| HTTP 80 | web | registration, rankings, text files |
| UDP (peer) | match | player to player, not through the server |

## Framing (TCP)

Each message is masked by XOR with the repeating key `5a 70 85 af`, starting
over at the message's first byte (the key is stored at EBOOT 0x17f754; the
loop is at 0x142284). Unmasked, it is a 24-byte big-endian header and the
payload:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | command |
| 2 | 2 | payload length |
| 4 | 4 | sequence, counted per direction from 1 |
| 8 | 16 | HMAC-MD5 of bytes 0-7 and the payload |

The HMAC key is the 16-byte ASCII string `Z7/biJ46TzGF-8yx` (EBOOT 0x16da30;
computed at 0x1421ec by 0x142d10). A reply's command is usually the request's
plus one.

Some payloads are Blowfish-encrypted (ECB, each 8-byte block as two big-endian
words; key: 56 bytes at EBOOT 0x16d998; 0x142b7c, mode 0 encrypts and 1
decrypts). `server/mpo_server.c` implements it.

## PO's forms (ORIGINAL)

PO, and PO+ in its ORIGINAL modes, send PO's forms of some commands. The
lobby switches pools on versioned player and game requests such as
`4100`/`4900` and `4300`/`4b00`. A client in the ORIGINAL pool sees
and joins games made with `4310`. The PLUS pool sees games made with
`4b10`. Layouts against PO+'s forms (read in PO+ US, which has both):

| PO's form | PO+'s | Difference |
|---|---|---|
| 2005 → 2002-2004 | 2805 → 2802-2804 | server entries 45 bytes: without the last u32 (0x134d64) |
| 3040 → 3041 | 3840 → 3841 | 24 bytes: no u8 after the name (0x136190) |
| 4100 → 4101, 4104, 4105 | 4900 → 4901, 4904, 4905 | two statistics pages, not three |
| 4102 → 4103 | 4902 → 4903 | the same |
| 4300 → 4301-4303 | 4b00 → 4b01-4b03 | entries 45 bytes: without the three u32 after byte 21 and the last byte (0x13a740) |
| 4304 → 4305 | 4b04 → 4b05 | settings payload omits the five PLUS fields, as in 4310 |
| 4306 | 4b06 | the same here (zero) |
| 4310 → 4311 | 4b10 → 4b11 | settings 310 bytes padded to 312: without struct 0x2fc-0x300 (0x13c22c) |
| 4312 → 4313 | 4b12 → 4b13 | without the three u32 after 0xa7 and the five bytes 0x2fc-0x300 (0x13cc04) |

The other commands (`3001`, `3003`, `4316`, `4320`, `4322`, `434x`, `438x`,
`439x`, `4700`) are the same in both. PO's player record lacks the `+0xA6C`
block and its two player lists hold 16 ids (see the encyclopedia's online
page); the server sends zeros there.

## Online trade (PO+, HTTP)

`online_trade/trd_up.html` stores an offer (up to four soldier records) and
answers its trade id; `trd_dl.html` answers the result, eight `0xf9`-byte
entries (offered soldiers back, then soldiers received; state 3 trades).
The server pairs a collecting player with the oldest other waiting offer,
slot for slot, fixing both results at once; with no partner yet it answers
-26 ("Trade in progress... Please wait.") and the offer keeps waiting. A
second offer while one waits is refused with -25, a result for no offer
with -24. Offers and unread results are kept
in DIR/trades.bin. Layouts: the encyclopedia's network page, Online trade.

An offer's first `0x20` bytes are its trade conditions: the partner's
player name at `+4`, u32 LIFE at `+0x14`, u32 Stamina at `+0x18`, then u8
soldier type, Sense, skill and career at `+0x1C` to `+0x1F`, zero meaning
NO SETTING. A named partner must be the other offer's player. A slot trades
only when each soldier meets the other side's conditions: maximum LIFE
(`+0x28`) and Sense (`+0x34`) at least the value, maximum Stamina (`+0x30`)
over 100 at least the value, the chosen skill's byte (`+0x40` + skill - 1)
at 5 (S), the chosen career's bit (career - 1) set in `+0x3C`, the type
(`+4`) in the chosen category. The game holds no table of categories, so
they are read off the type names in `cyberval2`'s script: each category is
the types named after it (USSR male soldiers 20 to 23 in JP numbering, and
so on), local soldiers the regional ones (US 71 to 121, JP 77 to 123, EU 46
to 57) and other soldiers the rest. A client that omits its edition meets a
type condition only with a type all three releases share. Offers that
would trade no slot are not paired. An offer still without a partner after
seven days comes back untraded; that limit is this server's, as the game
cannot cancel an offer.

Native clients identify their edition with a `disc=` query parameter on
both requests to a dedicated server. For a mixed-region pair, the server
converts the 32-bit type at record offset `+4` in each incoming soldier.
If either soldier has no confirmed counterpart, both players keep that
slot. Same-edition records are sent unchanged. Offers without an edition
pair with other unmarked offers. An upgraded client can label its pending
offer when it collects using the trade ID. The edition is saved alongside
the result so a restart does not change the mapping.

## Gate (5731)

| Command | Dir | Payload |
|---|---|---|
| 2805 | C→S | empty: hello |
| 2802 | S→C | u32 0 |
| 2803 | S→C | server list, 3 × 49 bytes: {u32 index, u32 id, name[16], address[15] (ASCII), u16 port, u16 1, u16 type (1 gate, 2 account, 4 lobby), 4 zero}: GATE 5731, ACCOUNT 5732, SOLID_SNAKE (lobby) 5734 |
| 2804 | S→C | u32 0: end of list |
| 2008 | C→S | u8 (8 seen) |
| 2009 | S→C | u32 0 |
| 200a | S→C | one news item: u32 index (counting down), u8 flag, date "YYYY-MM-DD hh:mm:ss", title, body |
| 200b | S→C | u32 0: end of news |
| 0003 | C→S | empty: goodbye |

## Account (5732)

| Command | Dir | Payload |
|---|---|---|
| 3001 | C→S | empty |
| 3002 | S→C | 16 bytes: challenge |
| 3003 | C→S | Blowfish(login name, 16 bytes zero-padded, then HMAC-MD5(key, login name + challenge + password)) (built at 0x135d84) |
| 3004 | S→C | u32 result (0 = ok), session token: 16 ASCII characters |
| 3840 | C→S | empty |
| 3841 | S→C | u32 0, u32 user id, player name[16], ... (32 bytes) |
| 3042 | C→S | u8 (8 seen) |
| 3043 | S→C | u32 0 |
| 3045 | S→C | u32 0 |
| 0003 | C→S | empty: goodbye |

The challenge's place in the HMAC is read from the code but not yet confirmed
against a known password.

## Lobby (5734)

| Command | Dir | Payload |
|---|---|---|
| 0005 | both | empty: keepalive, about every 50 s from the client; the server answers |
| 3003 | C→S | join, 24 bytes, Blowfish (carries the session token; user id gets 0x10000000 under SaveMGO, see savempo.hpp) |
| 3004 | S→C | 256 bytes: u32 result, session token, then the player's records ("RECORDING", rank data) |
| 4900 | C→S | empty: lobby information |
| 4901 | S→C | 1024 bytes: u32 user id, player name[16], ..., "emblem", stats |
| 4904, 4905 | S→C | 700 bytes each, three of each: u32 page 0–2, then five 132-byte rule records. 4904 is the current account, 4905 is the selected account and prefixes a u32 result |
| 4110 / 4111 | C→S / S→C | 320-byte profile block / u32 result |
| 4112 / 4113 | C→S / S→C | 32-byte profile block / u32 result |
| 4700 | C→S | 22 bytes: u16 public UDP port, LAN address[16], u16 LAN UDP port, u16 NAT flags |
| 4701 | S→C | u32 0 |
| 4702 | C→S | PO+: u16 save serial, big-endian: link variable `0x2AFC`, zeroed by a new game, raised by one before each lobby save and sent once that save is written (2, 3 seen) |
| 4703 | S→C | u32 0 |
| 4b00 | C→S | game list request (sent at 0x13aa98) |
| 4b01 | S→C | u32 result, 0 starts the list (0x13ab34) |
| 4b02 | S→C | games, 58 bytes each, read until the message ends (0x13ac24); see below |
| 4b03 | S→C | u32 result: end of list (0x13aed0) |
| 4b04 / 4b05 | C→S / S→C | Last room settings: empty / Blowfish-encoded u32 result and, on success, the unpadded create settings |
| 4b10 | C→S | create a game: Blowfish(settings), 320 bytes (0x13c6a4); see below |
| 4b11 | S→C | u32 result (0x13ca80) |
| 4b12 | C→S | u32 game id: game details |
| 4b13 | S→C | u32 result, then the game (0x13d1f8); see below |
| 4316 | C→S | empty, after 4b11 (0x13d7ec) |
| 4317 | S→C | u32 result |
| 4344 | C→S | the host, about a player: u32 user id, u8 (0x13e210) |
| 4345 | S→C | u32 result, u32 user id (0x13e320) |
| 4398 | C→S | the host, periodically: u32, then (u32 user id?, u32) pairs (0x13f650) |
| 4399 | S→C | u32 result |
| 4902 | C→S | u32 user id: player details |
| 4903 | S→C | 512 bytes: u32 result, u32 user id, name[16], emblem, stats; then three 4904 and 4905 pages as after 4901, which a joining client waits for before it joins |
| 4500 / 4502 | C→S / S→C | Add u8 list and u32 user id. Reply u32 result, then on success u32 user id, u8 list and name[16] |
| 4510 / 4512 | C→S / S→C | Remove u8 list and u32 user id. Reply u32 result, then on success u8 list and u32 user id |
| 4580 / 4581–4583 | C→S / S→C | Request u8 list. Reply: u32 result, zero or more 58-byte entries, u32 result |
| 4320 | C→S | join game, Blowfish(u32 game id, password[16], 4 zero) (0x13d960) |
| 4321 | S→C | u32 result; if 0, host public address[16] + u16 public UDP port, host LAN address[16] + u16 LAN UDP port (0x13daa0). The joiner tries only the first endpoint. For clients behind the same public IP, the server puts the LAN endpoint there. If the host reported a zero public port, the server uses the LAN port |
| 4322 | C→S | empty: the joiner gave up reaching the host (0x13dc24) |
| 4323 | S→C | u32 result |
| 4340 | C→S | the host, when a player reaches it: u32 user id (0x13dd98) |
| 4341 | S→C | u32 result, u32 user id; the host answers the joiner only once a reply names it (0x13de8c) |
| 4342 / 4343 | C→S / S→C | Player departure: u32 user id / u32 result and u32 user id |
| 4346 / 4347 | C→S / S→C | Player ejection: same layout as departure |
| 4380 / 4381 | C→S / S→C | Host closes the game: empty / u32 result |
| 4392 / 4393 | C→S / S→C | Host starts a round: u8 round index / u32 result |
| 43b0 | C→S | empty: start of a list, sent by host and joiner alike |
| 43b1 | S→C | u32 0 |
| 43b2 | C→S | 240 bytes, three seen; each carries a name (DINGO, NIGHTHAWK): likely the player's squad members (unverified) |
| 43b3 | S→C | u32 0 |
| 43b4 | C→S | empty: end of the rule list |
| 43b5 | S→C | u32 0 |
| 43a0 / 43a1 | C→S / S→C | PO+: a player leaving rates the host: the host's u32 user id, u32 rating 0–10 (default 5; seen live 2026-11-23) / u32 result |
| 4400 | C→S | PO+: u32 user id, zero-terminated match chat text. The server discards this reporting copy. Players exchange chat directly |
| 0003 | C→S | empty: goodbye |

List 0 is Friend List and list 1 is Blacklist. Lists persist in
`player-lists.bin` and are shared across an account's PO and PO+ sessions.
PO can see 16 entries per list and PO+ can see 32. Only the owner receives
the lists in player records. The server refuses a game join if either
account has blacklisted the other.

ORIGINAL and PLUS both send `4110` and `4112`. Valid uploads replace that
account's corresponding file, `profile-<id>-4110.bin` or
`profile-<id>-4112.bin`, without changing the connection's pool. The two
blocks are shared across the account's pools and returned to their owner at
bytes 60 and 380 of `4101` and `4901`. Missing or unreadable blocks yield
zeros. An invalid upload length or a failed write returns an error.

PLUS player-info pages use 0 for Real Combat and 2 for Virtual Combat.
ORIGINAL uses page 0 and 128-byte rule records. Player records show the
latest Vs. Rating for the current pool. Pages show kills, deaths, rounds,
wins, elapsed time, score and the supported PLUS credits for single-rule
participation. Mixed-rule reports still count toward All Rules. Older
PLUS totals predate the combat-mode split, so they remain on the
leaderboards while the player-info pages fill from new uploads.

### Games

A game's settings are a struct in the client (offsets below are into it).
4b10 sends name[16] (+4), comment[128] (+0x15), u8 locked (+0x96),
password[16] (+0x97), u8 (+0xa7), then the rules: 16 (u8 +0x234+i, u8
+0x244+i) pairs (a round's mode and map, as far as seen); u8 +0x254..0x256;
u32 +0x258, +0x25c, +0x260; u8 +0x264, +0x265; u32 +0x268; u16 +0x270; u32
+0x274; u16 +0x27c; u8 +0x27e; u32 +0x280; five {u8, u32, u32, u16, u32} from
+0x284 (stride 0x14); bytes[2] +0x2f1; u8 +0x2f3; u16 +0x2f4, +0x2f6; u8
+0x2fc..0x300. That is 315 bytes, padded to 320.

4b13 is u32 result, u32 game id, name, comment, locked, u8 +0xa7, u32 +0x304,
+0x308, +0x30c, then the same rules with eight more fields (u8 +0x266 after
+0x265; u32 +0x26c after +0x268; u16 +0x272 after +0x270; u32 +0x278 after
+0x274; u16 +0x2e8, u32 +0x2ec, u8 +0x2f0 before +0x2f1; u32 +0x2f8 after
+0x2f6), 341 bytes in all; then up to nine players until the message ends:
u32 user id, name[16], u8, five u32 (41 bytes). The password is not sent.

A 4b02 entry stores the current round's mode and map at bytes 34 and 35,
capacity at byte 37, confirmed population at byte 40, rating restriction at
byte 46, and its u32 threshold starting at byte 47. The 4302 entry omits
bytes 22–33 and the last byte, shifting those fields back by 12 bytes.
Create settings carry capacity at byte 210 and rating mode and threshold at
223 and 224. Mode 1 sets a minimum rating, mode 2 a maximum. The server
uses capacity 7 if the supplied capacity is outside 1–9.

The detail reply lists players after the host confirms their joins.
Departure, ejection and lobby disconnect free a slot. A host close removes
the room from listings and prevents new joins. The server keeps the room
record for final match uploads until the host disconnects or creates another
room.

The native port's host fills two bytes of the create message's padding
before the cipher runs: `0xe9`, then its rules, `0x80` for stock rules or
else the extras it has on (`0x08` crouchwalking, `0x10` field of view above
100%, `0x20` detail distance above 100%, `0x40` mouse camera). That is bytes
310 and 311 of 4310's 312, 315 and 316 of 4b10's 320; the length does not
change. The server lists a room whose native host allows extras with " *"
after its name, cut at a whole character to fit 16 bytes, and with
"* Extras allowed" after its comment when that fits in 128 bytes. A PSP or
PPSSPP host leaves the padding zero, and its room is listed as created.

The server remembers each account's last accepted create settings per game
pool in `room-settings-<id>-po.bin` or `room-settings-<id>-plus.bin` under
the data directory. The saved template includes the room password and goes
only to its owner. POSIX files are owner-only, and Windows files inherit
the data directory's permissions. On first use or an unreadable template,
the encrypted reply carries result -506 so the create form keeps its
defaults.

SaveMGO's replies carry stale bytes from earlier messages in their unused
space (news text, other players' names); our server zeroes them.

## HTTP

Paths are relative to the web server's root (`/us/mpo/` for the US game).
Registration, trade and rankings use form-encoded POSTs. Document paths
such as the policy and FAQ are fetched with GET.

| Path | Fields | Notes |
|---|---|---|
| reguser/reguser.html | name, passwd, pname, version | create account |
| reguser/deluser.html | name, passwd | delete account |
| reguser/chgpswd.html | name, passwd, pswdnew | change password |
| rank/mg3getrank.html | term, rule, skey, from, records, pid | rankings |
| cyberval/cyb_up.html, cyb_dl.html and cyberval_15 equivalents | data | Cyber-Survival deployment and withdrawal |
| cyberval/cyb_get_rank.html and cyberval_15 equivalent | data | Cyber-Survival rankings |
| policy_15/policy15_us_en.html | | terms of use, plain text |
| text/list_ngword_utf8_lf.bin | | banned words; SaveMGO serves an empty list (24 bytes) |
| text/weapon_params.bin | | balance overrides; optional |

The host uploads match statistics when a player slot closes. The server
accepts the host or a player confirmed through the game handshake, with
one upload per participation. Round 0 starts with the game; the host sends `4392` only for later rounds. ORIGINAL
`4390` is 128 bytes and PLUS `4b90` is 132 bytes. The server keeps
kill, death and teammate-kill credits, plus elapsed seconds, separately
for both pools in `match-stats.bin`. Regular leaderboards support Total
and This Week (starting Monday at midnight JST), top and player-centered
pages, and rule filters. A single-rule upload also counts toward its
rule board. Mixed-rule uploads count toward All Rules.

The Score board sums the signed points at byte `0x1C` of the host's
statistics upload. Stored records that predate point tracking start at zero.
The Vs. Rating board uses the latest rating in
the host upload for the selected period and rule. Its u32 wire field is
at byte `0x7C` in ORIGINAL and `0x80` in PLUS. Older saved statistics
show zero until the next matching upload supplies a rating. PLUS also
shows Fulton and Whiteflag credits from those uploads. Data Reload counts
the `4702` serials at or below the previous one from the same account: an
older save put back (a new game counts too). The server keeps the last
serial and the count in `save-serials.bin` and sends the count in the PLUS
tail of player records (`4901` byte 434, `4903` byte 86) and in field 8 of
PLUS leaderboard rows. The original server's own rule is not known.
| text/online_faq_us_en.txt | | FAQ |
| advertise/lobby%02d_img.html | | lobby banner image |

Each server's operator chooses the terms, news, banner, FAQ and banned words.

Account creation accepts protocol version `10` (PO) or `15` (PO+). Both
modes share the account file. Each account page answers HTTP 200 with a
decimal status and newline; 0 succeeds. The game turns the others into
messages (ntmenu2 `0x3E46C`, the stage's status tables and the engine's
message table `0x12B77C`, the same in PO 1.02 and PO+ 1.01):

| Page | Status | Message |
|---|---|---|
| reguser | 1, 2, 3 | account ID, password, player name too short |
| reguser | 10 | player name contains inappropriate language |
| reguser | 11, 12 | account ID, player name already in use |
| reguser | other | Failed to create account. |
| deluser, chgpswd | 10 | the (current) password does not match the account ID |
| deluser, chgpswd | other | Failed to delete account. / Failed to change password. |

The server sends 9 for other registration failures and 1 for other deletion
and password failures. A deleted account leaves its id alone on its line in
`accounts.txt`, so the id is never given out again; its login and player
names become free, and its statistics, lists and rankings disappear.

Cyber-Survival authenticates the request's signed binary body and account
token. Deployments persist in `cyber.bin`. A repeated upload of a pending
team returns its original id, and a repeated withdrawal returns the same
result until a new deployment replaces it. PO and PO+ use separate pools
and wire layouts. The dedicated server pairs available teams in those
pools at six-hour windows, starting at 03:00 JST in PO and 02:00 JST in
PO+. An unmatched team faces a local bot patrol with the same active
formation and scaled LIFE and Stamina. Patrol battles count toward the
player's record and carry normal loss and retreat rules. Patrol soldiers
are ineligible as prisoners. The server keeps up to four reports per
deployment and returns attack, hit and LIFE totals from its simulation.
The selected retreat
condition stops future battles if a soldier finishes a battle at zero or
at half LIFE or less, or the team reaches three losses, respectively.
Wins can award up to four prisoners per deployment. An eligible downed
opponent is returned as a recruit without equipment, with outcome 2 in
the opponent's own withdrawal. Native clients tag the disc edition so
the server can translate confirmed regional counterparts. Untagged
clients use common soldier IDs. A PO+ win without a capture can award a
volunteer. The simulation uses the weapon IDs to
choose names, ranges, action counts, magazine sizes and approximate damage.
Lighter weapons act first. A hit can interrupt a heavier attack aimed at
the shooter. Grenades and RPGs are exempt. An empty magazine takes one
action to reload. Tranquilizers and close combat drain Stamina. Surviving
soldiers can use support items after attacks. First aid and rations apply
then. Smoke, stun, chaff, detection and protection gear, and distractions
affect the next attack phase. TNT and Claymore traps stay in place until
triggered or disarmed by a mine detector.
PO+ teams with empty loadouts get the SAA fallback seen in a SaveMPO
report. Support values are approximate. Exact reload timings and skill
modifiers remain open.
The Commander's careers (block `+0x38`, the record's `+0x3C` in both games;
bit n is career n + 1 of PO+'s trade conditions menu and of PO's career
names) apply as players describe them: Arms Specialist guns +20%, Elite
Engineer support +20%, Engineer reloads without losing the turn, Chemist
healing and rations +20%, Doctor healing +30%, Nutritionist rations +30%,
Surveyor traps fail half the time, Spy opposing LIFE -10% at the start,
Arms Dealer +2 actions with guns, Politician one action fewer for the
team's non-combatants, Athlete +2 actions, Quarterback grenade range +1,
Artist voids opposing magazines, Scout evasion +5, Rescuer Stamina damage
-10%, Gambler half the time double damage both ways, Deliveryman support
+10%, Bait evasion +5 but the Commander -10, Stuntman Stamina damage -5%
and +1 action, Headhunter evasion +5 and attack +5%, Acupuncturist damage
taken -10%. PO applies only the six its client sends as career codes: Spy,
Quarterback, Artist, Scout, Gambler and Chemist. An action here is one
more attack; a reload takes one turn.

Soldier kinds come from the type names in `cyberval2`'s script (JP
numbering; US and EU types convert, and PO's types 0 to 45 are the same
characters). A team all of one kind: USSR soldiers hit +5; FOX hit and
evasion +5; scientists void opposing grenades, RPGs and traps, and with
men and women healing +10%; maintenance crew make opposing reloads take
three more turns; women take two actions from opposing men; high-rank
officers beat an all-USSR team outright. A team of non-combatants
(scientists, maintenance crew, the high official) retreats, a loss, at 75%
team damage, high officials alone at 50%. A Commander's kind: FOX gives
FOX members attack +20%, a USSR or scientist woman gives the men +2
actions, a high-rank officer USSR soldiers hit +20, a male scientist traps
+50%, maintenance crew reloads two turns shorter, the high official one
action fewer (PO two), high-tech damage taken -10%, Tengu evasion +5,
Genome no interruptions. Unique Commanders: Naked Snake evasion +10, Null
melee x1.5, EVA, Ursula, Elisa, Teliko and Venus two actions from opposing
men, Para-Medic healing +20%, Ocelot handgun reloads always one turn, Zero
evasion +5, Raikov voids opposing magazines, Gene FOX members +2 actions,
Python smoke x1.5, Cunningham grenades x1.5, Sigint maintenance crew LIFE
+20%, Sokolov stealth +20%, Campbell support items x1.5, Jonathan voids
opposing attacks in the first turn, Raiden melee x1.5 half the time,
Johnny evasion +10 and hit -10, Old Snake attack +20%. Hats, masks,
revealing outfits and rank are not applied: the names do not tell them.
PO wins never take its unique characters (archetypes 9 to 26 and 39,
`cyberval2 +0x409F8`) and take none when the winner fields one.

Cyber-Survival rankings persist by account in `cyber.bin`, separately
for PO and PO+. The menu can request all time, this or last week, and
this or last month. Each entry sends rank, player name, battles, wins and
losses. Weeks begin Monday at midnight JST. The local server sorts by
wins minus losses, matching the captured SaveMGO all-time board. Ties
use account ID locally. Draws count toward displayed battles.
