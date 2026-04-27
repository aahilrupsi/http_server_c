#include "../src/http_parser.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* minimal test harness                                                 */
/* ------------------------------------------------------------------ */

static int g_failed = 0;
static int g_total  = 0;

#define ASSERT(cond, msg)                                              \
    do {                                                               \
        g_total++;                                                     \
        if (!(cond)) {                                                 \
            fprintf(stderr, "FAIL [%s:%d] %s\n", __FILE__, __LINE__, msg); \
            g_failed++;                                                \
        } else {                                                       \
            printf("PASS  %s\n", msg);                                 \
        }                                                              \
    } while (0)

/* ------------------------------------------------------------------ */
/* tests                                                                */
/* ------------------------------------------------------------------ */

static void test_simple_get(void) {
    const char *raw =
        "GET /index.html HTTP/1.1\r\n"
        "Host: localhost:8082\r\n"
        "User-Agent: curl/7.88\r\n"
        "\r\n";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);

    ASSERT(res == PARSE_OK,               "simple GET: result is PARSE_OK");
    ASSERT(strcmp(req.method, "GET") == 0, "simple GET: method");
    ASSERT(strcmp(req.path, "/index.html") == 0, "simple GET: path");
    ASSERT(strcmp(req.version, "HTTP/1.1") == 0, "simple GET: version");
    ASSERT(req.header_count == 2,         "simple GET: header count");
    ASSERT(strcmp(get_header(&req, "Host"), "localhost:8082") == 0, "simple GET: Host header");
    ASSERT(req.body == NULL,              "simple GET: no body");
}

static void test_post_with_body(void) {
    const char *raw =
        "POST /submit HTTP/1.1\r\n"
        "Host: localhost:8082\r\n"
        "Content-Length: 13\r\n"
        "\r\n"
        "hello, world!";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);

    ASSERT(res == PARSE_OK,                "POST with body: result is PARSE_OK");
    ASSERT(strcmp(req.method, "POST") == 0, "POST with body: method");
    ASSERT(strcmp(req.path, "/submit") == 0,"POST with body: path");
    ASSERT(req.body_len == 13,             "POST with body: body_len");
    ASSERT(memcmp(req.body, "hello, world!", 13) == 0, "POST with body: body content");
}

static void test_incomplete(void) {
    /* truncated — no \r\n\r\n yet */
    const char *raw = "GET / HTTP/1.1\r\nHost: localhost";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);

    ASSERT(res == PARSE_INCOMPLETE, "incomplete request: returns PARSE_INCOMPLETE");
}

static void test_header_case_insensitive(void) {
    const char *raw =
        "GET / HTTP/1.1\r\n"
        "content-type: text/html\r\n"
        "\r\n";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);

    ASSERT(res == PARSE_OK, "header case: result is PARSE_OK");
    ASSERT(get_header(&req, "Content-Type") != NULL,  "header case: lookup with different case");
    ASSERT(get_header(&req, "content-type") != NULL,  "header case: lookup lowercase");
    ASSERT(get_header(&req, "CONTENT-TYPE") != NULL,  "header case: lookup uppercase");
}

static void test_body_incomplete(void) {
    /* headers arrived, but body is shorter than Content-Length */
    const char *raw =
        "POST /submit HTTP/1.1\r\n"
        "Content-Length: 50\r\n"
        "\r\n"
        "tooshort";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);
    ASSERT(res == PARSE_BODY_INCOMPLETE, "body incomplete: returns PARSE_BODY_INCOMPLETE");
}

static void test_body_complete(void) {
    /* Content-Length exactly matches available bytes */
    const char *raw =
        "POST /submit HTTP/1.1\r\n"
        "Content-Length: 5\r\n"
        "\r\n"
        "hello";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);
    ASSERT(res == PARSE_OK,                        "body complete: returns PARSE_OK");
    ASSERT(req.body_len == 5,                      "body complete: body_len correct");
    ASSERT(memcmp(req.body, "hello", 5) == 0,      "body complete: body content correct");
}

static void test_root_path(void) {
    const char *raw =
        "GET / HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "\r\n";

    http_request_t req;
    parse_result_t res = parse_request(raw, strlen(raw), &req);

    ASSERT(res == PARSE_OK,            "root path: result is PARSE_OK");
    ASSERT(strcmp(req.path, "/") == 0, "root path: path is /");
}

/* ------------------------------------------------------------------ */

int main(void) {
    test_simple_get();
    test_post_with_body();
    test_incomplete();
    test_body_incomplete();
    test_body_complete();
    test_header_case_insensitive();
    test_root_path();

    printf("\n%d/%d tests passed\n", g_total - g_failed, g_total);
    return g_failed > 0 ? 1 : 0;
}
