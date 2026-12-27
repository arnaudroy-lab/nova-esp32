#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hermes_proto.h"

static void url_ok(const char *in, const char *expected)
{
    char out[128];
    assert(hermes_normalize_url(in, out, sizeof(out)));
    assert(strcmp(out, expected) == 0);
}

int main(void)
{
    char out[128];
    url_ok("nova.example.com", "https://nova.example.com");
    url_ok("  https://nova.example.com/  ", "https://nova.example.com");
    url_ok("https://nova.example.com/v1/", "https://nova.example.com");
    url_ok("https://nova.example.com:8443", "https://nova.example.com:8443");
    // En clair, la clé et le jeton seraient lisibles en route.
    assert(!hermes_normalize_url("http://nova.example.com", out, sizeof(out)));
    assert(!hermes_normalize_url("", out, sizeof(out)));
    assert(!hermes_normalize_url("https://", out, sizeof(out)));
    assert(!hermes_normalize_url("https://user@nova.example.com", out, sizeof(out)));
    assert(!hermes_normalize_url("https://nova.example.com/autre", out, sizeof(out)));
    assert(!hermes_normalize_url("https://nova.example.com?x=1", out, sizeof(out)));
    assert(!hermes_normalize_url("nova example.com", out, sizeof(out)));
    assert(!hermes_normalize_url("https://nova.example.com", out, 10));

    assert(hermes_valid_secret("abc123.access", 64));
    assert(!hermes_valid_secret("", 64));
    assert(!hermes_valid_secret("a b", 64));
    assert(!hermes_valid_secret("a\r\nX-Injecte: 1", 64));
    assert(!hermes_valid_secret("abcd", 3));

    // Coupe sans casser un caractère accentué (« é » tient sur deux octets).
    char text[] = "ab\xc3\xa9zz";
    hermes_clip(text, 3);
    assert(strcmp(text, "ab") == 0);

    const char *json = "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"Deux rendez-vous.\"}}]}";
    char reply[64];
    assert(hermes_reply_text(json, strlen(json), reply, sizeof(reply)));
    assert(strcmp(reply, "Deux rendez-vous.") == 0);
    assert(!hermes_reply_text("{}", 2, reply, sizeof(reply)));
    assert(!hermes_reply_text("<html>", 6, reply, sizeof(reply)));
    const char *empty = "{\"choices\":[{\"message\":{\"content\":\"\"}}]}";
    assert(!hermes_reply_text(empty, strlen(empty), reply, sizeof(reply)));

    assert(strstr(hermes_status_message(401), "clé") != NULL);
    assert(strstr(hermes_status_message(403), "Cloudflare") != NULL);
    assert(strstr(hermes_status_message(502), "éteint") != NULL);
    assert(hermes_status_message(0)[0] != '\0');

    puts("hermes_proto : ok");
    return 0;
}
