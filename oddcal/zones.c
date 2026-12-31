#include "cal.h"
#include "zones.h"
Zone *zones;
int nzones;
static int ready;
typedef struct {
    char code[4], name[128];
} Country;
static Country countries[300];
static int ncountry;
static const struct {
    const char *id, *label;
} aliases[] = {
    { "America/St_Johns", "Newfoundland and Labrador; St John's; St Johns; Newfoundland Time; Canada" },
    { "America/Toronto",
        "Eastern Canada; Ottawa; Montreal; Quebec City; Thunder Bay; Hamilton; Toronto; Ontario" },
    { "America/Halifax",
        "Atlantic Canada; Halifax; Fredericton; Charlottetown; Nova Scotia; New Brunswick; Prince Edward Island" },
    { "America/Winnipeg", "Central Canada; Winnipeg; Manitoba" },
    { "America/Regina", "Saskatchewan; Regina; Saskatoon" },
    { "America/Edmonton", "Mountain Canada; Calgary; Edmonton; Alberta" },
    { "America/Vancouver", "Pacific Canada; Vancouver; Victoria; British Columbia" },
    { "America/Whitehorse", "Yukon; Whitehorse" },
    { "America/Yellowknife", "Northwest Territories; Yellowknife" },
    { "America/Iqaluit", "Nunavut; Iqaluit" },
    { "America/New_York",
        "Eastern US; Washington DC; Washington; Boston; Philadelphia; Atlanta; Miami; New York" },
    { "America/Chicago", "Central US; Chicago; Dallas; Houston; Austin; Nashville; Minneapolis; New Orleans" },
    { "America/Denver", "Mountain US; Denver; Salt Lake City; Santa Fe" },
    { "America/Phoenix", "Arizona; Phoenix" },
    { "America/Los_Angeles", "Pacific US; Los Angeles; San Francisco; Seattle; Sacramento; Portland; Las Vegas" },
    { "America/Anchorage", "Alaska; Anchorage; Juneau" },
    { "Pacific/Honolulu", "Hawaii; Honolulu" },
    { "America/Mexico_City", "Mexico City; Ciudad de Mexico; CDMX; Mexico; Guadalajara; Puebla" },
    { "America/Monterrey", "Nuevo Leon; Monterrey" },
    { "America/Tijuana", "Baja California; Tijuana; Mexicali" },
    { "America/Hermosillo", "Sonora; Hermosillo" },
    { "America/Cancun", "Quintana Roo; Cancun; Chetumal" },
    { "America/Chihuahua", "Chihuahua" },
    { "America/Mazatlan", "Sinaloa; Culiacan; Mazatlan" },
    { "Europe/London", "United Kingdom; Britain; London; Edinburgh; Cardiff; Belfast" },
    { "Europe/Paris", "France; Paris" },
    { "Europe/Berlin", "Germany; Berlin; Bonn; Munich" },
    { "Europe/Rome", "Italy; Rome; Milan" },
    { "Europe/Madrid", "Spain; Madrid; Barcelona" },
    { "Atlantic/Canary", "Canary Islands; Las Palmas; Santa Cruz de Tenerife" },
    { "Europe/Lisbon", "Portugal; Lisbon" },
    { "Atlantic/Azores", "Azores; Ponta Delgada" },
    { "Europe/Amsterdam", "Netherlands; Amsterdam; The Hague" },
    { "Europe/Brussels", "Belgium; Brussels" },
    { "Europe/Zurich", "Switzerland; Bern; Geneva; Zurich" },
    { "Europe/Vienna", "Austria; Vienna" },
    { "Europe/Prague", "Czechia; Prague" },
    { "Europe/Warsaw", "Poland; Warsaw" },
    { "Europe/Kyiv", "Ukraine; Kyiv; Kiev" },
    { "Europe/Kiev", "Ukraine; Kyiv; Kiev" },
    { "Europe/Stockholm", "Sweden; Stockholm" },
    { "Europe/Oslo", "Norway; Oslo" },
    { "Europe/Helsinki", "Finland; Helsinki" },
    { "Europe/Copenhagen", "Denmark; Copenhagen" },
    { "Europe/Dublin", "Ireland; Dublin" },
    { "Europe/Athens", "Greece; Athens" },
    { "Europe/Bucharest", "Romania; Bucharest" },
    { "Europe/Moscow", "Russia; Moscow; Saint Petersburg" },
    { "Asia/Yekaterinburg", "Russia; Yekaterinburg; Ural" },
    { "Asia/Novosibirsk", "Russia; Novosibirsk; Siberia" },
    { "Asia/Vladivostok", "Russia; Vladivostok" },
    { "Asia/Kamchatka", "Russia; Petropavlovsk Kamchatsky" },
    { "Asia/Kolkata", "India; New Delhi; Delhi; Mumbai; Chennai; Bengaluru; Kolkata" },
    { "Asia/Calcutta", "India; New Delhi; Delhi; Mumbai; Chennai; Bengaluru; Kolkata" },
    { "Asia/Shanghai", "China; Beijing; Shanghai; Shenzhen; Guangzhou; Chongqing; Chengdu" },
    { "Asia/Tokyo", "Japan; Tokyo; Osaka" },
    { "Asia/Seoul", "South Korea; Seoul" },
    { "Asia/Taipei", "Taiwan; Taipei" },
    { "Asia/Bangkok", "Thailand; Bangkok" },
    { "Asia/Ho_Chi_Minh", "Vietnam; Hanoi; Ho Chi Minh City" },
    { "Asia/Saigon", "Vietnam; Hanoi; Ho Chi Minh City" },
    { "Asia/Jakarta", "Indonesia; Jakarta; Java" },
    { "Asia/Makassar", "Indonesia; Bali; Denpasar; Makassar" },
    { "Asia/Jayapura", "Indonesia; Papua; Jayapura" },
    { "Asia/Kuala_Lumpur", "Malaysia; Kuala Lumpur" },
    { "Asia/Singapore", "Singapore" },
    { "Asia/Manila", "Philippines; Manila" },
    { "Asia/Kathmandu", "Nepal; Kathmandu" },
    { "Asia/Katmandu", "Nepal; Kathmandu" },
    { "Asia/Dhaka", "Bangladesh; Dhaka" },
    { "Asia/Karachi", "Pakistan; Islamabad; Karachi; Lahore" },
    { "Asia/Colombo", "Sri Lanka; Colombo; Sri Jayawardenepura Kotte" },
    { "Asia/Dubai", "UAE; Dubai; Abu Dhabi" },
    { "Asia/Riyadh", "Saudi Arabia; Riyadh" },
    { "Asia/Jerusalem", "Israel; Jerusalem; Tel Aviv" },
    { "Asia/Tehran", "Iran; Tehran" },
    { "Asia/Baghdad", "Iraq; Baghdad" },
    { "Europe/Istanbul", "Turkey; Ankara; Istanbul" },
    { "Australia/Sydney", "Australia; Sydney; Canberra; New South Wales" },
    { "Australia/Melbourne", "Australia; Melbourne; Victoria" },
    { "Australia/Brisbane", "Australia; Queensland; Brisbane" },
    { "Australia/Adelaide", "Australia; South Australia; Adelaide" },
    { "Australia/Perth", "Australia; Western Australia; Perth" },
    { "Australia/Darwin", "Australia; Northern Territory; Darwin" },
    { "Australia/Hobart", "Australia; Tasmania; Hobart" },
    { "Pacific/Auckland", "New Zealand; Wellington; Auckland; Christchurch" },
    { "America/Sao_Paulo", "Brazil; Brasilia; Sao Paulo; Rio de Janeiro" },
    { "America/Manaus", "Brazil; Amazonas; Manaus" },
    { "America/Belem", "Brazil; Para; Belem" },
    { "America/Rio_Branco", "Brazil; Acre; Rio Branco" },
    { "America/Argentina/Buenos_Aires", "Argentina; Buenos Aires" },
    { "America/Buenos_Aires", "Argentina; Buenos Aires" },
    { "America/Santiago", "Chile; Santiago" },
    { "America/Bogota", "Colombia; Bogota" },
    { "America/Lima", "Peru; Lima" },
    { "America/Caracas", "Venezuela; Caracas" },
    { "America/Havana", "Cuba; Havana" },
    { "America/Panama", "Panama; Panama City" },
    { "Africa/Johannesburg", "South Africa; Pretoria; Cape Town; Johannesburg" },
    { "Africa/Lagos", "Nigeria; Abuja; Lagos" },
    { "Africa/Cairo", "Egypt; Cairo" },
    { "Africa/Nairobi", "Kenya; Nairobi" },
    { "Africa/Casablanca", "Morocco; Rabat; Casablanca" },
    { "Africa/Addis_Ababa", "Ethiopia; Addis Ababa" },
    { NULL, NULL }
};

static char *country(const char *s)
{
    int i;
    for (i = 0; i < ncountry; i++)
        if (!strncmp(countries[i].code, s, 2))
            return countries[i].name;
    return "";
}

static int lookup(const char *id)
{
    int i;
    for (i = 0; i < nzones; i++)
        if (!strcasecmp(zones[i].id, id))
            return i;
    return -1;
}

static void appendzone(const char *id, const char *tags)
{
    int i, j;
    char label[256], *p;
    Buf b = { 0, 0, 0 };
    if (lookup(id) >= 0 || (!zonevalid(id) && strcmp(id, "floating")))
        return;
    strncpy(label, id, sizeof label - 1);
    label[sizeof label - 1] = 0;
    for (p = label; *p; p++)
        if (*p == '_')
            *p = ' ';
    str(&b, tags);
    for (j = 0; aliases[j].id; j++)
        if (!strcmp(aliases[j].id, id)) {
            str(&b, "; ");
            str(&b, aliases[j].label);
        }
    i = nzones++;
    zones = grow(zones, nzones * sizeof *zones);
    zones[i].id = dupstr(id);
    zones[i].label = dupstr(label);
    zones[i].tags = b.s;
    zones[i].recent = 0;
}

static void readrecent(void)
{
    char path[4096], line[256];
    const char *home = getenv("HOME");
    FILE *f;
    int i, r = 8;
    if (!home)
        return;
    snprintf(path, sizeof path, "%s/.oddcal-zones", home);
    f = fopen(path, "r");
    if (!f)
        return;
    while (r && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        i = lookup(line);
        if (i < 0) {
            appendzone(line, "");
            i = lookup(line);
        }
        if (i >= 0 && !zones[i].recent)
            zones[i].recent = r--;
    }
    fclose(f);
}

void zones_init(void)
{
    FILE *f;
    char s[1024], *a, *b, *c, *d;
    int i;
    if (ready)
        return;
    ready = 1;
    f = fopen("/usr/share/zoneinfo/iso3166.tab", "r");
    if (f) {
        while (ncountry < 300 && fgets(s, sizeof s, f)) {
            if (s[0] == '#' || s[2] != '\t')
                continue;
            s[strcspn(s, "\r\n")] = 0;
            memcpy(countries[ncountry].code, s, 2);
            countries[ncountry].code[2] = 0;
            snprintf(countries[ncountry].name, 128, "%.127s", s + 3);
            ncountry++;
        }
        fclose(f);
    }
    appendzone("UTC", "Coordinated Universal Time GMT");
    appendzone("floating", "Local floating wall clock");
    f = fopen("/usr/share/zoneinfo/zone.tab", "r");
    if (f) {
        while (fgets(s, sizeof s, f)) {
            if (s[0] == '#')
                continue;
            s[strcspn(s, "\r\n")] = 0;
            a = strchr(s, '\t');
            if (!a)
                continue;
            *a++ = 0;
            b = strchr(a, '\t');
            if (!b)
                continue;
            *b++ = 0;
            c = strchr(b, '\t');
            if (c)
                *c++ = 0;
            d = country(s);
            {
                Buf t = { 0, 0, 0 };
                str(&t, d);
                if (c) {
                    str(&t, "; ");
                    str(&t, c);
                }
                appendzone(b, t.s ? t.s : "");
                free(t.s);
            }
        }
        fclose(f);
    }
    for (i = 0; aliases[i].id; i++)
        appendzone(aliases[i].id, aliases[i].label);
    if (*localzone)
        appendzone(localzone, "Local timezone");
    readrecent();
}

static void normalize(const char *s, char *d, size_t cap)
{
    size_t n = 0;
    while (*s && n + 1 < cap) {
        unsigned char c = (unsigned char) *s++;
        if (isalnum(c))
            d[n++] = (char) tolower(c);
    }
    d[n] = 0;
}

int zones_match(int i, const char *query)
{
    char q[256], id[256], tags[1024], piece[256];
    const char *term;
    size_t len;
    int phrase;
    normalize(zones[i].id, id, sizeof id);
    normalize(zones[i].tags, tags, sizeof tags);
    while (query_next(&query, &term, &len, &phrase)) {
        if (!len)
            continue;
        if (query_contains(zones[i].id, term, len) || query_contains(zones[i].tags, term, len) || query_contains(zones[i].label,
            term, len))
            continue;
        if (phrase || len >= sizeof piece)
            return 0;
        memcpy(piece, term, len);
        piece[len] = 0;
        normalize(piece, q, sizeof q);
        if (!*q || (!strstr(id, q) && !strstr(tags, q)))
            return 0;
    }
    return 1;
}

int zones_resolve(const char *input, char *result)
{
    int i, n = 0, j = -1;
    zones_init();
    if (!strcasecmp(input, "floating") || !strcasecmp(input, "UTC")) {
        strcpy(result, !strcasecmp(input, "UTC") ? "UTC" : "floating");
        return 1;
    }
    if (zonevalid(input)) {
        strcpy(result, input);
        return 1;
    }
    i = lookup(input);
    if (i >= 0) {
        strcpy(result, zones[i].id);
        return 1;
    }
    for (i = 0; i < nzones; i++)
        if (zones_match(i, input)) {
            n++;
            j = i;
        }
    if (n == 1) {
        strcpy(result, zones[j].id);
        return 1;
    }
    return 0;
}

void zones_remember(const char *id)
{
    int i, j, r;
    char path[4096], tmp[4096];
    const char *home = getenv("HOME");
    FILE *f;
    int fd;
    zones_init();
    i = lookup(id);
    if (i < 0) {
        appendzone(id, "");
        i = lookup(id);
    }
    if (i < 0)
        return;
    r = zones[i].recent;
    if (!r)
        r = 1;
    for (j = 0; j < nzones; j++)
        if (zones[j].recent >= r && j != i)
            zones[j].recent--;
    zones[i].recent = 8;
    if (!home)
        return;
    snprintf(path, sizeof path, "%s/.oddcal-zones", home);
    if (snprintf(tmp, sizeof tmp, "%s.XXXXXX", path) >= (int) sizeof tmp)
        return;
    fd = mkstemp(tmp);
    if (fd < 0)
        return;
    f = fdopen(fd, "w");
    if (!f) {
        close(fd);
        unlink(tmp);
        return;
    }
    for (r = 8; r > 0; r--)
        for (j = 0; j < nzones; j++)
            if (zones[j].recent == r)
                fprintf(f, "%s\n", zones[j].id);
    if (fclose(f) == 0)
        rename(tmp, path);
    unlink(tmp);
}

void zones_label(int i, Date day, char *buf, size_t cap)
{
    Date a, b;
    long offset;
    int j;
    char name[160];
    char sign = '+';
    a = day;
    a.kind = 1;
    a.sec = 43200;
    if (!strcmp(zones[i].id, "floating")) {
        snprintf(buf, cap, "Local (floating)");
        return;
    }
    b = zonedate(epoch(a), zones[i].id);
    offset = (b.day - a.day) * 86400L + b.sec - a.sec;
    if (offset < 0) {
        sign = '-';
        offset = -offset;
    }
    name[0] = 0;
    for (j = 0; aliases[j].id; j++)
        if (!strcmp(aliases[j].id, zones[i].id)) {
            size_t n = strcspn(aliases[j].label, ";");
            if (n >= sizeof name)
                n = sizeof name - 1;
            memcpy(name, aliases[j].label, n);
            name[n] = 0;
            break;
        }
    if (*name)
        snprintf(buf, cap, "UTC%c%02ld:%02ld  %s [%s]", sign, offset / 3600, offset / 60 % 60, name, zones[i].id);
    else
        snprintf(buf, cap, "UTC%c%02ld:%02ld  %s", sign, offset / 3600, offset / 60 % 60, zones[i].label);
}
