/* Optional Nominatim-compatible location lookup. No network library is
 * linked; curl is executed only when the user submits a search. */
#define LOCATION_LIMIT 10
#define LOCATION_TEXT 4096
#define LOCATION_RESPONSE (128 * 1024)
typedef struct {
    char address[LOCATION_LIMIT][LOCATION_TEXT];
    int count;
} LocationResults;

static char nominatim_url[2048];
static char location_query[1024];
static LocationResults location_cache;
static struct timeval location_last_request;

/* Decode JSON strings, including escaped Unicode, without accepting
 * control characters in an address displayed on the terminal. */
static int location_hex(const char **p, unsigned long *v)
{
    int i, c;
    *v = 0;
    for (i = 0; i < 4; i++) {
        c = (unsigned char)**p;
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'a' && c <= 'f') c = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') c = c - 'A' + 10;
        else return 0;
        (*p)++;
        *v = (*v << 4) | c;
    }
    return 1;
}

static int location_string(const char **p, char *out, size_t cap)
{
    size_t n = 0;
    unsigned long c, low;
    unsigned char bytes[4];
    int len, i;
    if (**p != '"') return 0;
    (*p)++;
    while (**p && **p != '"') {
        c = (unsigned char)*(*p)++;
        len = 1;
        if (c < 32) return 0;
        if (c == '\\') {
            c = (unsigned char)**p;
            if (!c) return 0;
            (*p)++;
            switch (c) {
            case '"': case '\\': case '/': break;
            case 'b': case 'f': case 'n': case 'r': case 't': c = ' '; break;
            case 'u':
                if (!location_hex(p, &c)) return 0;
                if (c >= 0xd800 && c <= 0xdbff) {
                    if ((*p)[0] != '\\' || (*p)[1] != 'u') return 0;
                    *p += 2;
                    if (!location_hex(p, &low) || low < 0xdc00 || low > 0xdfff) return 0;
                    c = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
                } else if (c >= 0xdc00 && c <= 0xdfff) return 0;
                if (c < 32 || c == 127) c = ' ';
                if (c >= 0x10000) {
                    bytes[0] = 0xf0 | (c >> 18);
                    bytes[1] = 0x80 | ((c >> 12) & 63);
                    bytes[2] = 0x80 | ((c >> 6) & 63);
                    bytes[3] = 0x80 | (c & 63);
                    len = 4;
                } else if (c >= 0x800) {
                    bytes[0] = 0xe0 | (c >> 12);
                    bytes[1] = 0x80 | ((c >> 6) & 63);
                    bytes[2] = 0x80 | (c & 63);
                    len = 3;
                } else if (c >= 0x80) {
                    bytes[0] = 0xc0 | (c >> 6);
                    bytes[1] = 0x80 | (c & 63);
                    len = 2;
                }
                break;
            default: return 0;
            }
        }
        if (len == 1) bytes[0] = c == 127 ? ' ' : (unsigned char)c;
        if (out) {
            if (n + len >= cap) return 0;
            for (i = 0; i < len; i++) out[n++] = bytes[i];
        }
    }
    if (**p != '"') return 0;
    (*p)++;
    if (out) out[n] = 0;
    return 1;
}

static void location_space(const char **p)
{
    while (**p && isspace((unsigned char)**p)) (*p)++;
}

/* Skip values we do not use; limit nesting to bound stack usage. */
static int location_skip(const char **p, int depth)
{
    char close;
    const char *start;
    if (depth > 32) return 0;
    location_space(p);
    if (**p == '"') return location_string(p, NULL, 0);
    if (**p == '{' || **p == '[') {
        close = *(*p)++ == '{' ? '}' : ']';
        location_space(p);
        if (**p == close) { (*p)++; return 1; }
        for (;;) {
            if (close == '}') {
                if (!location_string(p, NULL, 0)) return 0;
                location_space(p);
                if (**p != ':') return 0;
                (*p)++;
            }
            if (!location_skip(p, depth + 1)) return 0;
            location_space(p);
            if (**p == close) { (*p)++; return 1; }
            if (**p != ',') return 0;
            (*p)++;
            location_space(p);
        }
    }
    start = *p;
    while (**p && strchr("0123456789.eE+-", **p)) (*p)++;
    if (*p != start) return 1;
    if (!strncmp(*p, "true", 4)) *p += 4;
    else if (!strncmp(*p, "false", 5)) *p += 5;
    else if (!strncmp(*p, "null", 4)) *p += 4;
    else return 0;
    return 1;
}

/* Search returns a JSON array of places. Only top-level display_name
 * fields are used; nested names and other metadata are ignored. */
static int location_parse(const char *p, LocationResults *results)
{
    char name[LOCATION_TEXT], field[128];
    int i, duplicate;
    results->count = 0;
    location_space(&p);
    if (*p++ != '[') return 0;
    location_space(&p);
    if (*p != ']') for (;;) {
        if (*p++ != '{') return 0;
        name[0] = 0;
        location_space(&p);
        if (*p != '}') for (;;) {
            if (!location_string(&p, field, sizeof field)) return 0;
            location_space(&p);
            if (*p++ != ':') return 0;
            location_space(&p);
            if (!strcmp(field, "display_name")) {
                if (!location_string(&p, name, sizeof name)) return 0;
            } else if (!location_skip(&p, 0)) return 0;
            location_space(&p);
            if (*p == '}') break;
            if (*p++ != ',') return 0;
            location_space(&p);
        }
        p++;
        duplicate = 0;
        for (i = 0; i < results->count; i++)
            if (!strcmp(results->address[i], name)) duplicate = 1;
        if (*name && !duplicate && results->count < LOCATION_LIMIT)
            strcpy(results->address[results->count++], name);
        location_space(&p);
        if (*p == ']') break;
        if (*p++ != ',') return 0;
        location_space(&p);
    }
    p++;
    location_space(&p);
    return !*p;
}

/* Use argv, not shell interpolation. Bound the response and request time,
 * suppress child diagnostics on the TUI, and never follow redirects. */
static int location_fetch(const char *query, LocationResults *result, char *notice)
{
    int fd[2], rc, overflow = 0;
    pid_t pid, waited;
    ssize_t n;
    size_t used = 0;
    char *data, argument[sizeof location_query + 2], chunk[4096];
    struct timeval now;

    if (!strcmp(query, location_query)) {
        *result = location_cache;
        return 1;
    }
    gettimeofday(&now, NULL);
    if (now.tv_sec == location_last_request.tv_sec ||
        (now.tv_sec == location_last_request.tv_sec + 1 &&
         now.tv_usec < location_last_request.tv_usec)) {
        strcpy(notice, "Please wait one second before another lookup.");
        return 0;
    }
    data = malloc(LOCATION_RESPONSE + 1);
    if (!data || pipe(fd)) {
        free(data);
        strcpy(notice, "Cannot start location lookup.");
        return 0;
    }
    snprintf(argument, sizeof argument, "q=%s", query);
    pid = fork();
    if (!pid) {
        int nullfd = open("/dev/null", O_RDWR);
        close(fd[0]);
        if (dup2(fd[1], 1) < 0 || nullfd < 0 ||
            dup2(nullfd, 0) < 0 || dup2(nullfd, 2) < 0) _exit(127);
        close(fd[1]);
        close(nullfd);
        execlp("curl", "curl", "--disable", "--globoff", "--silent", "--fail",
               "--connect-timeout", "5", "--max-time", "10",
               "--max-filesize", "131072", "--proto", "=http,https",
               "--user-agent", "Oddcal/0.9 (https://github.com/bobbimanners/oddoffice)",
               "--get", "--data-urlencode", argument,
               "--data", "format=jsonv2&limit=10", "--", nominatim_url, (char *)0);
        _exit(127);
    }
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        free(data);
        strcpy(notice, "Cannot start curl.");
        return 0;
    }
    location_last_request = now;
    for (;;) {
        n = read(fd[0], chunk, sizeof chunk);
        if (n < 0 && errno == EINTR && !stopflag) continue;
        if (n <= 0) break;
        if (used + (size_t)n > LOCATION_RESPONSE) { overflow = 1; break; }
        memcpy(data + used, chunk, (size_t)n);
        used += (size_t)n;
    }
    close(fd[0]);
    if (overflow || stopflag) kill(pid, SIGTERM);
    do { waited = waitpid(pid, &rc, 0); } while (waited < 0 && errno == EINTR);
    data[used] = 0;
    if (overflow || waited != pid || !WIFEXITED(rc) || WEXITSTATUS(rc) || stopflag) {
        strcpy(notice, waited == pid && WIFEXITED(rc) && WEXITSTATUS(rc) == 127 ?
               "Location lookup requires curl on PATH." :
               "Location lookup failed (server, network or timeout).");
        free(data);
        return 0;
    }
    if (memchr(data, 0, used) || !location_parse(data, result)) {
        strcpy(notice, "Invalid location response; expected Nominatim JSON.");
        free(data);
        return 0;
    }
    free(data);
    strcpy(location_query, query);
    location_cache = *result;
    return 1;
}

/* List compact labels, with a wrapped preview of the selected address. */
static int location_choose(const LocationResults *result)
{
    int y, x, w, h, top = 0, selected = 0, room, i, k, preview;
    while (!stopflag) {
        box(&y, &x, &w, &h, "Address lookup results", 84, 22);
        preview = h >= 12 ? 4 : 2;
        room = h - preview - 5;
        if (room < 1 || w < 25) return -1;
        if (selected < top) top = selected;
        if (selected >= top + room) top = selected - room + 1;
        for (i = 0; i < room && i + top < result->count; i++)
            put(y + 1 + i, x + 2, w - 4, i + top == selected ?
                C_DIALOG_HIGHLIGHT : C_DIALOG, result->address[i + top]);
        put(y + room + 1, x + 2, w - 4, C_DIALOG_HEAD, "Selected address:");
        titlepaint(result->address[selected], y + room + 2, x + 2,
                   w - 4, preview, 0, C_DIALOG, 0, -1);
        put(y + h - 3, x + 2, w - 4, C_DIALOG_DIM, "OpenStreetMap contributors | osm.org/copyright");
        put(y + h - 2, x + 2, w - 4, C_BAR, "Enter Insert | Esc Cancel | Up/Down");
        k = key();
        if (k == 27 || k == 3) return -1;
        if (k == 13 || k == 10) return selected;
        if (k == MOUSE) {
            if (wheel()) k = wheel() < 0 ? UP : DOWN;
            else if (leftclick() && mx >= x + 2 && mx < x + w - 2 &&
                     my > y && my <= y + room && top + my - y - 1 < result->count)
                return top + my - y - 1;
        }
        if (k == UP && selected > 0) selected--;
        if (k == DOWN && selected + 1 < result->count) selected++;
        if (k == HOME) selected = 0;
        if (k == END) selected = result->count - 1;
        if (k == PGUP) selected = selected > room ? selected - room : 0;
        if (k == PGDN) selected = selected + room < result->count ?
                    selected + room : result->count - 1;
    }
    return -1;
}

static int location_lookup(char *value, int cap, char *notice)
{
    char query[sizeof location_query] = "";
    LocationResults *result;
    int chosen, y, x, w, h;
    if (!*nominatim_url) {
        strcpy(notice, "Set nominatim_url in ~/.oddcalrc to enable lookup.");
        return 0;
    }
    if (strncmp(nominatim_url, "https://", 8) && strncmp(nominatim_url, "http://", 7)) {
        strcpy(notice, "nominatim_url must be an HTTP or HTTPS URL.");
        return 0;
    }
    /* Start blank: do not inadvertently transmit the existing event location. */
    if (!prompt("Look up address", "Public place/address (sent to server):", query,
                sizeof query) || !*query) return 0;
    result = malloc(sizeof *result);
    if (!result) {
        strcpy(notice, "Not enough memory for location lookup.");
        return 0;
    }
    box(&y, &x, &w, &h, "Look up address", 60, 8);
    put(y + 1, x + 2, w - 4, C_DIALOG_HEAD, "Searching... (up to 10 seconds)");
    screen_present();
    if (!location_fetch(query, result, notice)) { free(result); return 0; }
    if (!result->count) {
        strcpy(notice, "No matching addresses.");
        free(result);
        return 0;
    }
    chosen = location_choose(result);
    if (chosen >= 0 && strlen(result->address[chosen]) < (size_t)cap)
        strcpy(value, result->address[chosen]);
    else chosen = -1;
    free(result);
    return chosen >= 0;
}
