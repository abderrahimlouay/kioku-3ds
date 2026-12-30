// A small web server on the console: decks come in and files for Anki go out, through any browser on the same Wi-Fi.
// It runs in small steps between two pictures and never waits. The address holds a code that only the screen shows.
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "core.h"
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum { FREE, HEAD, BODY, REPLY };
enum { MOST_HEAD = 6000, BLOCK = 0x8000, PATIENCE = 20 };
static uint8_t block[BLOCK];

static bool again(void) { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
static void drop(Web *w, WebClient *c)
{
    if (c->state == FREE) return;
    if (c->file) fclose(c->file);
    if (c->state == BODY) { remove(c->part); w->receiving = false; w->changed = true; } // half a deck is worth nothing
    close(c->socket);
    str_free(&c->text);
    memset(c, 0, sizeof *c);
}

static void answer(WebClient *c, const char *status, const char *type, const char *extra, int64_t length)
{
    char head[700];
    snprintf(head, sizeof head, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lld\r\nConnection: close\r\nCache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n%s\r\n", status, type, (long long)length, extra);
    c->text.n = c->sent = 0;
    str_puts(&c->text, head);
    c->state = REPLY;
}
static void say(WebClient *c, const char *status, const char *text)
{
    answer(c, status, "text/plain; charset=utf-8", "", (int64_t)strlen(text));
    str_puts(&c->text, text);
}

static void escaped(Str *s, const char *text)
{
    for (; *text; text++)
        if (*text == '&') str_puts(s, "&amp;");
        else if (*text == '<') str_puts(s, "&lt;");
        else if (*text == '"') str_puts(s, "&quot;");
        else str_putc(s, *text);
}
static void in_address(Str *s, const char *text)
{
    for (; *text; text++) {
        char b[4];
        if ((*text >= '0' && *text <= '9') || (*text >= 'A' && *text <= 'Z') || (*text >= 'a' && *text <= 'z') || *text == '.' || *text == '-') str_putc(s, *text);
        else { snprintf(b, sizeof b, "%%%02X", (uint8_t)*text); str_puts(s, b); }
    }
}

static void page(const Web *w, WebClient *c)
{
    Str s = {0};
    str_puts(&s, "<!doctype html><html lang=\"");
    str_puts(&s, settings.language == IN_ARABIC ? "ar\" dir=\"rtl" : settings.language == IN_FRENCH ? "fr" : "en");
    str_puts(&s, "\"><meta charset=utf-8><meta name=viewport content=\"width=device-width\"><link rel=icon href=\"data:,\"><title>Kioku</title>"
        "<style>body{font:18px/1.5 system-ui,sans-serif;max-width:34em;margin:2em auto;padding:0 1em;background:#f4f6fa;color:#1a1f29}h1{color:#2664d1}"
        "label{display:block;padding:2em 1em;border:2px dashed #2664d1;border-radius:12px;text-align:center;background:#fff;cursor:pointer}"
        "label:focus-within,.over{background:#e4edfc}input{display:block;margin:1em auto 0;max-width:100%;font:inherit}progress{width:100%}a{color:#1d50ad}</style><h1>Kioku</h1><h2>");
    str_puts(&s, _("Send decks to the 3DS"));
    str_puts(&s, "</h2><label id=l>");
    str_puts(&s, _("Choose .apkg or .txt files, or drop them here"));
    str_puts(&s, "<input id=f type=file multiple accept=\".apkg,.colpkg,.txt,.csv,.tsv\"></label><div id=o role=status></div><h2>");
    str_puts(&s, _("Files for Anki"));
    str_puts(&s, "</h2><ul>");
    DIR *d = opendir(w->outgoing);
    int count = 0;
    for (struct dirent *e; d && count < 100 && (e = readdir(d)); ) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot || strcmp(dot, ".apkg") || e->d_name[0] == '.') continue;
        str_puts(&s, "<li><a download href=\"get/"); in_address(&s, e->d_name); str_puts(&s, "\">"); escaped(&s, e->d_name); str_puts(&s, "</a>");
        count++;
    }
    if (d) closedir(d);
    if (!count) { str_puts(&s, "<li>"); str_puts(&s, _("None yet: on the 3DS, press X on a deck, then Send progress to Anki.")); }
    str_puts(&s, "</ul><script>const done=\"");
    str_puts(&s, _("Received. Now import it on the 3DS."));
    str_puts(&s, "\",bad=\"");
    str_puts(&s, _("Not received"));
    str_puts(&s, "\";let last=Promise.resolve();"
        "function send(x){last=last.then(()=>new Promise(r=>{const p=document.createElement('p'),b=document.createElement('progress'),t=document.createElement('span'),q=new XMLHttpRequest;"
        "p.append(x.name,b,t);o.append(p);b.max=1;b.value=0;q.upload.onprogress=e=>b.value=e.loaded/e.total;"
        "q.onloadend=()=>{b.remove();t.textContent=': '+(q.status==200?done:bad+(q.responseText?' ('+q.responseText+')':''));r()};"
        "q.open('POST','put/'+encodeURIComponent(x.name));q.send(x)}))}"
        "f.onchange=()=>{[...f.files].forEach(send);f.value=''};"
        "ondragover=e=>{e.preventDefault();l.className='over'};ondragleave=()=>l.className='';ondrop=e=>{e.preventDefault();l.className='';[...e.dataTransfer.files].forEach(send)}</script>");
    answer(c, "200 OK", "text/html; charset=utf-8", "", (int64_t)s.n);
    str_add(&c->text, s.p, s.n);
    str_free(&s);
}

// A file name as it stands in the address. Only plain names: nothing that leaves the folder or that the SD card cannot hold.
static bool plain_name(const char *from, char *out, size_t size)
{
    size_t n = 0;
    for (; *from; from++) {
        int c = (uint8_t)*from;
        if (c == '%') {
            char hex[3] = {from[1], from[1] ? from[2] : 0, 0}, *end;
            c = (int)strtol(hex, &end, 16);
            if (end != hex + 2 || hex[0] == '+' || hex[0] == '-' || hex[0] == ' ') return false;
            from += 2;
        }
        if (c < 32 || c == 127 || strchr("/\\:*?\"<>|", c) || n + 1 >= size) return false;
        out[n++] = (char)c;
    }
    out[n] = 0;
    for (size_t i = 0; i < n; ) {
        uint32_t code;
        int used = utf8_get(out + i, n - i, &code);
        if (code == 0xFFFD) return false;
        i += used;
    }
    return n && out[0] != '.' && out[0] != ' ' && out[n - 1] != '.' && out[n - 1] != ' ';
}
static bool deck_name(const char *name)
{
    static const char *const KINDS[] = {".apkg", ".colpkg", ".txt", ".csv", ".tsv"};
    const char *dot = strrchr(name, '.');
    for (int i = 0; dot && i < 5; i++) if (!sqlite3_stricmp(dot, KINDS[i])) return true;
    return false;
}

static void received(Web *w, WebClient *c)
{
    char path[700];
    bool ok = !fclose(c->file);
    c->file = NULL;
    snprintf(path, sizeof path, "%.390s/%s", w->incoming, c->name);
    if (ok) { remove(path); ok = !rename(c->part, path); }
    if (!ok) remove(c->part);
    w->receiving = false; w->changed = true;
    if (ok) { snprintf(w->name, sizeof w->name, "%s", c->name); w->files++; }
    if (ok) say(c, "200 OK", "ok"); else say(c, "507 Insufficient Storage", _("The SD card is full."));
}
static void body(Web *w, WebClient *c, const void *data, size_t n)
{
    if (n > (size_t)c->left) n = (size_t)c->left;
    if (n && fwrite(data, 1, n, c->file) != n) {
        fclose(c->file); c->file = NULL;
        remove(c->part);
        w->receiving = false; w->changed = true;
        say(c, "507 Insufficient Storage", _("The SD card is full."));
        return;
    }
    c->left -= n; w->at += n;
    if (!c->left) received(w, c);
}

static void request(Web *w, WebClient *c, char *head, const char *rest, size_t rest_size)
{
    char *path = strchr(head, ' '), *line = strstr(head, "\r\n"), code[12];
    if (!path || !line || path > line) { say(c, "400 Bad Request", ""); return; }
    *path++ = 0;
    char *end = strchr(path, ' ');
    if (!end || end > line) { say(c, "400 Bad Request", ""); return; }
    *end = 0;
    path[strcspn(path, "?#")] = 0;
    int n = snprintf(code, sizeof code, "/%04d", w->code);
    if (strncmp(path, code, n) || (path[n] && path[n] != '/')) {
        if (++w->misses > 100) w->stopped = true; // somebody is guessing
        say(c, "404 Not Found", "Kioku");
        return;
    }
    bool get = !strcmp(head, "GET"), post = !strcmp(head, "POST");
    char to[40];
    snprintf(to, sizeof to, "Location: %s/\r\n", code);
    path += n;
    if (get && !*path) { answer(c, "301 Moved Permanently", "text/plain", to, 0); return; }
    if (get && !strcmp(path, "/")) { page(w, c); return; }
    if (get && !strncmp(path, "/get/", 5)) {
        char file[700];
        if (!plain_name(path + 5, c->name, sizeof c->name)) { say(c, "404 Not Found", ""); return; }
        snprintf(file, sizeof file, "%.390s/%s", w->outgoing, c->name);
        FILE *f = fopen(file, "rb");
        if (!f || fseek(f, 0, SEEK_END)) { if (f) fclose(f); say(c, "404 Not Found", ""); return; }
        c->left = ftell(f);
        rewind(f);
        c->file = f;
        answer(c, "200 OK", "application/octet-stream", "Content-Disposition: attachment\r\n", c->left);
        return;
    }
    if (post && !strncmp(path, "/put/", 5)) {
        int64_t length = -1;
        for (char *p = line; p; p = strstr(p, "\r\n")) {
            p += 2;
            if (!sqlite3_strnicmp(p, "content-length:", 15)) {
                p += 15;
                while (*p == ' ') p++;
                if (*p >= '0' && *p <= '9') length = strtoll(p, NULL, 10);
            }
        }
        if (length < 1 || length > 2000000000) { say(c, "411 Length Required", ""); return; }
        if (!plain_name(path + 5, c->name, sizeof c->name) || !deck_name(c->name)) { say(c, "400 Bad Request", _("This name or kind of file cannot be used.")); return; }
        if (w->receiving) { say(c, "409 Conflict", _("Another file is on its way.")); return; }
        snprintf(c->part, sizeof c->part, "%.580s/wifi.part", w->incoming);
        if (!(c->file = fopen(c->part, "wb"))) { say(c, "507 Insufficient Storage", _("The SD card is full.")); return; }
        c->state = BODY; c->left = length;
        w->receiving = w->changed = true; w->at = 0; w->total = length;
        snprintf(w->name, sizeof w->name, "%s", c->name);
        body(w, c, rest, rest_size);
        return;
    }
    say(c, "404 Not Found", "");
}

static void step(Web *w, WebClient *c)
{
    // A bounded amount of work, so that the screen stays alive.
    for (int round = 0; round < 8 && c->state != FREE; round++) {
        if (c->state == HEAD) {
            ssize_t n = recv(c->socket, block, 2048, 0);
            if (n < 0 && again()) return;
            if (n <= 0) { drop(w, c); return; }
            c->seen = time(NULL);
            str_add(&c->text, (char *)block, n);
            char *end = c->text.p ? strstr(c->text.p, "\r\n\r\n") : NULL; // a zero byte ends the search, and the request with it
            if (end) {
                Str head = c->text;
                c->text = (Str){0};
                end[2] = 0;
                request(w, c, head.p, end + 4, head.n - (end + 4 - head.p));
                str_free(&head);
            } else if (c->text.n > MOST_HEAD) { say(c, "431 Request Header Fields Too Large", ""); }
        } else if (c->state == BODY) {
            ssize_t n = recv(c->socket, block, BLOCK, 0);
            if (n < 0 && again()) return;
            if (n <= 0) { drop(w, c); return; }
            c->seen = time(NULL);
            body(w, c, block, n);
        } else {
            if (c->sent == c->text.n && c->file) { // the next piece of the file
                size_t n = c->left > BLOCK ? BLOCK : (size_t)c->left;
                c->text.n = c->sent = 0;
                if (!n || fread(block, 1, n, c->file) != n) { drop(w, c); return; }
                str_add(&c->text, (char *)block, n);
                c->left -= n;
                if (!c->left) { fclose(c->file); c->file = NULL; }
            }
            if (c->sent == c->text.n) { // all is sent; wait until they have read it and closed
                if (!c->closing) { shutdown(c->socket, SHUT_WR); c->closing = true; }
                ssize_t n = recv(c->socket, block, BLOCK, 0);
                if (n < 0 && again()) return;
                if (n <= 0) drop(w, c);
                continue;
            }
            ssize_t n = send(c->socket, c->text.p + c->sent, c->text.n - c->sent, MSG_NOSIGNAL);
            if (n < 0 && again()) return;
            if (n <= 0) { drop(w, c); return; }
            c->seen = time(NULL);
            c->sent += n;
        }
    }
}

bool web_start(Web *w, int port, int code, const char *incoming, const char *outgoing)
{
    memset(w, 0, sizeof *w);
    w->code = code; w->incoming = incoming; w->outgoing = outgoing;
    w->socket = socket(AF_INET, SOCK_STREAM, 0);
    if (w->socket < 0) return false;
    int yes = 1;
    setsockopt(w->socket, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(w->socket, (struct sockaddr *)&a, sizeof a) || listen(w->socket, 4) || fcntl(w->socket, F_SETFL, fcntl(w->socket, F_GETFL, 0) | O_NONBLOCK) < 0) {
        close(w->socket);
        return false;
    }
    return true;
}
void web_step(Web *w)
{
    if (w->stopped) return;
    int64_t clock = time(NULL);
    for (int i = 0; i < WEB_CLIENTS; i++) {
        WebClient *c = &w->clients[i];
        if (c->state != FREE && clock - c->seen > (c->closing ? 2 : PATIENCE)) drop(w, c);
    }
    // Browsers open lines that they may never use. When all places are taken, the oldest silent one goes.
    WebClient *room = NULL, *silent = NULL;
    for (int i = 0; i < WEB_CLIENTS; i++) {
        WebClient *c = &w->clients[i];
        if (c->state == FREE) room = c;
        else if ((c->closing || (c->state == HEAD && !c->text.n)) && (!silent || c->seen < silent->seen)) silent = c;
    }
    if (room || silent) {
        int s = accept(w->socket, NULL, NULL);
        if (s >= 0) {
            if (!room) { drop(w, silent); room = silent; }
            fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
            room->socket = s; room->state = HEAD; room->seen = clock;
        }
    }
    for (int i = 0; i < WEB_CLIENTS; i++) step(w, &w->clients[i]);
}
void web_stop(Web *w)
{
    for (int i = 0; i < WEB_CLIENTS; i++) drop(w, &w->clients[i]);
    close(w->socket);
}
