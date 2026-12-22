/* Host tests for cyd/main/buddy_proto.c. Build and run with `make test` in this folder. */
#include <stdio.h>
#include <string.h>

#include "buddy_proto.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        checks++;                                                       \
        if (!(cond)) {                                                  \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                               \
    } while (0)

static size_t feed(bp_t *s, const char *text, char *out, size_t cap)
{
    return bp_rx(s, (const uint8_t *)text, strlen(text), 120, 90000, out, cap);
}

static void test_heartbeat_with_prompt(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    size_t n = feed(&s,
        "{\"total\":3,\"running\":1,\"waiting\":1,\"msg\":\"approve: Bash\","
        "\"entries\":[\"10:42 git push\",\"10:41 yarn test\",\"10:39 reading\",\"extra\"],"
        "\"tokens\":184502,\"tokens_today\":31200,"
        "\"prompt\":{\"id\":\"req_abc123\",\"tool\":\"Bash\",\"hint\":\"rm -rf /tmp/foo\"}}\n",
        out, sizeof out);
    CHECK(n == 0);
    CHECK(s.has_heartbeat);
    CHECK(s.heartbeat_count == 1);
    CHECK(s.total == 3 && s.running == 1 && s.waiting == 1);
    CHECK(strcmp(s.msg, "approve: Bash") == 0);
    CHECK(s.n_entries == BP_MAX_ENTRIES);
    CHECK(strcmp(s.entries[0], "10:42 git push") == 0);
    CHECK(s.tokens_today == 31200);
    CHECK(s.has_prompt);
    CHECK(strcmp(s.prompt_id, "req_abc123") == 0);
    CHECK(strcmp(s.prompt_tool, "Bash") == 0);
    CHECK(strcmp(s.prompt_hint, "rm -rf /tmp/foo") == 0);
}

static void test_heartbeat_without_prompt_clears_it(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    feed(&s, "{\"total\":1,\"prompt\":{\"id\":\"req_1\",\"tool\":\"Write\"}}\n", out, sizeof out);
    CHECK(s.has_prompt);
    feed(&s, "{\"total\":1,\"running\":1}\n", out, sizeof out);
    CHECK(!s.has_prompt);
    CHECK(s.prompt_id[0] == '\0');
}

static void test_status_ack(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    size_t n = feed(&s, "{\"cmd\":\"status\"}\n", out, sizeof out);
    CHECK(n > 0);
    CHECK(strstr(out, "\"ack\":\"status\"") != NULL);
    CHECK(strstr(out, "\"ok\":true") != NULL);
    CHECK(strstr(out, "\"name\":\"Claude-CYD\"") != NULL);
    CHECK(strstr(out, "\"up\":120") != NULL);
    CHECK(out[n - 1] == '\n');
}

static void test_name_owner_unpair_acks(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    feed(&s, "{\"cmd\":\"owner\",\"name\":\"Lisa\"}\n", out, sizeof out);
    CHECK(strcmp(s.owner, "Lisa") == 0);
    CHECK(strcmp(out, "{\"ack\":\"owner\",\"ok\":true}\n") == 0);
    feed(&s, "{\"cmd\":\"name\",\"name\":\"Claude-Desk\"}\n", out, sizeof out);
    CHECK(strcmp(s.name, "Claude-Desk") == 0);
    CHECK(strcmp(out, "{\"ack\":\"name\",\"ok\":true}\n") == 0);
    feed(&s, "{\"cmd\":\"unpair\"}\n", out, sizeof out);
    CHECK(strcmp(out, "{\"ack\":\"unpair\",\"ok\":true}\n") == 0);
}

static void test_folder_push_is_silent_and_unknown_is_error(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    size_t n = feed(&s, "{\"cmd\":\"char_begin\",\"name\":\"bufo\",\"total\":1}\n", out, sizeof out);
    CHECK(n == 0);
    n = feed(&s, "{\"cmd\":\"frobnicate\"}\n", out, sizeof out);
    CHECK(strcmp(out, "{\"ack\":\"frobnicate\",\"ok\":false,\"error\":\"unsupported\"}\n") == 0);
}

static void test_time_sync(void)
{
    bp_t s;
    char out[64];
    bp_init(&s, "Claude-CYD");
    feed(&s, "{\"time\":[1775731234,-18000]}\n", out, sizeof out);
    CHECK(s.has_time);
    CHECK(s.epoch == 1775731234L);
    CHECK(s.tz_offset == -18000);
}

static void test_split_chunks_and_multiple_lines(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    const char *a = "{\"cmd\":\"sta";
    const char *b = "tus\"}\n{\"cmd\":\"unpair\"}\n";
    size_t n = bp_rx(&s, (const uint8_t *)a, strlen(a), 1, 1, out, sizeof out);
    CHECK(n == 0);
    n = bp_rx(&s, (const uint8_t *)b, strlen(b), 1, 1, out, sizeof out);
    CHECK(strstr(out, "\"ack\":\"status\"") != NULL);
    CHECK(strstr(out, "\"ack\":\"unpair\"") != NULL);
    CHECK(n == strlen(out));
}

static void test_bad_json_and_overflow_are_dropped(void)
{
    bp_t s;
    char out[512];
    bp_init(&s, "Claude-CYD");
    size_t n = feed(&s, "{not json}\n", out, sizeof out);
    CHECK(n == 0);
    CHECK(!s.has_heartbeat);

    /* A line longer than BP_MAX_LINE is discarded, and the next line still works. */
    static char big[BP_MAX_LINE + 200];
    memset(big, 'a', sizeof big - 1);
    big[0] = '{';
    big[sizeof big - 1] = '\0';
    n = bp_rx(&s, (const uint8_t *)big, strlen(big), 1, 1, out, sizeof out);
    n += feed(&s, "\n{\"cmd\":\"unpair\"}\n", out + n, sizeof out - n);
    CHECK(strstr(out, "\"ack\":\"unpair\"") != NULL);
    CHECK(strstr(out, "aaaa") == NULL);
}

static void test_permission_reply(void)
{
    char out[128];
    size_t n = bp_permission_reply("req_abc123", true, out, sizeof out);
    CHECK(n == strlen(out));
    CHECK(strcmp(out, "{\"cmd\":\"permission\",\"id\":\"req_abc123\",\"decision\":\"once\"}\n") == 0);
    n = bp_permission_reply("req_abc123", false, out, sizeof out);
    CHECK(strcmp(out, "{\"cmd\":\"permission\",\"id\":\"req_abc123\",\"decision\":\"deny\"}\n") == 0);
    CHECK(bp_permission_reply("req_abc123", true, out, 10) == 0);
}

int main(void)
{
    test_heartbeat_with_prompt();
    test_heartbeat_without_prompt_clears_it();
    test_status_ack();
    test_name_owner_unpair_acks();
    test_folder_push_is_silent_and_unknown_is_error();
    test_time_sync();
    test_split_chunks_and_multiple_lines();
    test_bad_json_and_overflow_are_dropped();
    test_permission_reply();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
