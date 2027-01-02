/* External attendee picker. The child's stdout is a single name<TAB>email
 * record; its UI belongs on the terminal. No address book dependency is
 * linked into Oddcal. The configured command is trusted user configuration. */
#define DEFAULT_CONTACT_PICKER "oddperson --pick-email"
static char contact_picker[4096] = DEFAULT_CONTACT_PICKER;

/* Compare the email at the end of each friendly or raw attendee line.
 * Existing raw properties are left untouched, even if they have RSVP data. */
static int attendee_already_present(const char *text, const char *email)
{
    const char *end, *p;
    size_t n = strlen(email), len;
    while (*text) {
        end = strchr(text, '\n');
        len = end ? (size_t)(end - text) : strlen(text);
        if (len > n + 2 && text[len - 1] == '>' &&
            text[len - n - 2] == '<' &&
            !strncasecmp(text + len - n - 1, email, n)) return 1;
        if (len == n && !strncasecmp(text, email, n)) return 1;
        if (len >= n + 7) {
            p = text + len - n - 7;
            if (!strncasecmp(p, "mailto:", 7) &&
                !strncasecmp(p + 7, email, n)) return 1;
        }
        if (!end) break;
        text = end + 1;
    }
    return 0;
}

static int contact_pick(char *attendees, int cap, char *notice)
{
    FILE *child;
    char result[8192], *tab, *end, *p;
    size_t n = 0, used = strlen(attendees), need;
    int ch, rc = -1, overflow = 0;

    if (!*contact_picker) {
        strcpy(notice, "Address book picker is disabled.");
        return 0;
    }
    /* Both applications use the alternate screen. Leave ours before starting
     * the child, then invalidate the render cache on return. */
    restore();
    child = popen(contact_picker, "r");
    if (child) {
        while ((ch = fgetc(child)) != EOF) {
            if (n + 1 < sizeof result) result[n++] = (char)ch;
            else overflow = 1;
        }
        if (ferror(child)) overflow = 1;
        rc = pclose(child);
    }
    if (!enterraw()) {
        stopflag = 1;
        return 0;
    }
    size();
    screen_invalidate();
    if (rc == -1 || !WIFEXITED(rc) || WEXITSTATUS(rc)) {
        strcpy(notice, rc != -1 && WIFEXITED(rc) && WEXITSTATUS(rc) == 127 ?
               "Address book command not found; check contact_picker." :
               "Address book cancelled or failed.");
        return 0;
    }
    result[n] = 0;
    if (overflow || memchr(result, 0, n) || !n || result[n - 1] != '\n') {
        strcpy(notice, "Invalid address book response.");
        return 0;
    }
    result[--n] = 0;
    tab = strchr(result, '\t');
    if (!tab || strchr(tab + 1, '\t') || strpbrk(result, "\r\n")) {
        strcpy(notice, "Expected one name<Tab>email record.");
        return 0;
    }
    *tab++ = 0;
    if (!attendee_email_valid(tab)) {
        strcpy(notice, "Invalid contact email address.");
        return 0;
    }
    for (p = result; *p; p++)
        if ((unsigned char)*p < 32 || *p == 127) {
            strcpy(notice, "Invalid contact name.");
            return 0;
        }
    /* Trim outer spaces without changing the person's spelling. */
    p = result;
    while (*p == ' ') p++;
    end = p + strlen(p);
    while (end > p && end[-1] == ' ') *--end = 0;
    if (attendee_already_present(attendees, tab)) {
        strcpy(notice, "That email address is already an attendee.");
        return 0;
    }
    need = strlen(tab) + (*p ? strlen(p) + 3 : 0);
    if (used && attendees[used - 1] != '\n') need++;
    if (used + need >= (size_t)cap) {
        strcpy(notice, "Attendee list is full; contact not added.");
        return 0;
    }
    if (used && attendees[used - 1] != '\n') attendees[used++] = '\n';
    if (*p) {
        strcpy(attendees + used, p);
        strcat(attendees + used, " <");
        strcat(attendees + used, tab);
        strcat(attendees + used, ">");
    } else strcpy(attendees + used, tab);
    strcpy(notice, "Attendee added.");
    return 1;
}
