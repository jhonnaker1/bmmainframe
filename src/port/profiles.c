/*
 * profiles.c - profiles: more than one mainframe on the card.
 *
 * A profile is a system (its configuration file), how it is IPLed, and the
 * terminal's colours. Main is the one there without any profiles, whose
 * settings are in the card's bmmainframe.cfg; each of the others has a folder in
 * profiles/:
 *
 *   profiles/<folder>/bmmainframe.cfg   its settings
 *   profiles/<folder>/profile.txt    its name (name=...)
 *   profiles/active.txt              the one to start (profile=<folder>)
 *
 * The other settings (video, sound, network) stay in the card's bmmainframe.cfg,
 * the same for all of them, and disk images aren't copied: a profile names its
 * system where it is. Changing profile switches the mainframe off, and on with
 * the other system; the Pi goes on running.
 *
 * The files and what can be done with them are as in BMTRS80's profiles, from
 * BMA800XL's (its src/profiles/, from BMC64's by aminch).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
 * Raspberry Pi. See LICENSE for licensing details.
 */

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../host.h"
#include "bmmainframe.h"
#include "profiles.h"

#define FOLDER "profiles"
#define ACTIVE_FILE "active.txt"
#define NAME_FILE "profile.txt"
#define SETTINGS_FILE "bmmainframe.cfg"

static struct bmmainframe_profile running = {PROFILE_MAIN, "Main"};
static char message[120];

const struct bmmainframe_profile *bmmainframe_profile_running(void)
{
	return &running;
}

const char *bmmainframe_profiles_message(void)
{
	return message;
}

static int is_main(const char *id)
{
	return strcmp(id, PROFILE_MAIN) == 0;
}

/* A profile's folder: lower case letters, digits and "-". */
static int valid_id(const char *id)
{
	size_t n = strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-");
	return n > 0 && n <= PROFILE_ID_MAX && id[n] == '\0';
}

/* FILE of profile ID (not Main), or with "" its folder. */
static void profile_path(const char *id, const char *file, char *path, size_t size)
{
	char name[sizeof FOLDER + 1 + PROFILE_ID_MAX + 1 + 32];
	snprintf(name, sizeof name, "%s/%s%s%s", FOLDER, id, file[0] ? "/" : "", file);
	bmmainframe_card_path(path, size, "", name);
}

static int file_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* ---- Small files of name=value lines ----------------------------------------- */

/* The next name=value line of F, trimmed; FALSE at its end. */
static int read_pair(FILE *f, char *line, size_t size, char **name, char **value)
{
	while (fgets(line, (int) size, f) != NULL) {
		char *p = line + strspn(line, " \t"), *eq = strchr(p, '='), *end;
		if (*p == '#' || eq == NULL)
			continue;
		for (end = eq; end > p && strchr(" \t", end[-1]) != NULL; end--)
			;
		*end = '\0';
		*name = p;
		p = eq + 1 + strspn(eq + 1, " \t");
		for (end = p + strlen(p); end > p && strchr(" \t\r\n", end[-1]) != NULL; end--)
			;
		*end = '\0';
		*value = p;
		return TRUE;
	}
	return FALSE;
}

/* A file is replaced by taking it away and giving the new one its name
   (FatFs doesn't rename over a file): if the power went in between, the new
   one is there under its temporary name. */
static FILE *open_pairs(const char *path)
{
	char temp[600];
	if (!file_exists(path)) {
		snprintf(temp, sizeof temp, "%s.new", path);
		if (file_exists(temp))
			rename(temp, path);
	}
	return fopen(path, "r");
}

static int read_value(const char *path, const char *key, char *value, size_t size)
{
	char line[600], *name, *v;
	int found = FALSE;
	FILE *f = open_pairs(path);
	if (f == NULL)
		return FALSE;
	while (read_pair(f, line, sizeof line, &name, &v))
		if (strcmp(name, key) == 0) {
			snprintf(value, size, "%s", v);
			found = TRUE;
		}
	fclose(f);
	return found;
}

/* A new file with N pairs (those without a value left out), put in place of
   the old one once it is whole. */
static int write_pairs(const char *path, const char *const names[], const char *const v[], int n)
{
	char temp[600];
	FILE *f;
	int ok = TRUE, i;
	snprintf(temp, sizeof temp, "%s.new", path);
	f = fopen(temp, "w");
	if (f == NULL)
		return FALSE;
	for (i = 0; i < n; i++)
		if (v[i] != NULL)
			ok = fprintf(f, "%s=%s\n", names[i], v[i]) > 0 && ok;
	ok = fclose(f) == 0 && ok;
	if (!ok) {
		unlink(temp);
		return FALSE;
	}
	unlink(path);
	return rename(temp, path) == 0;
}

static int write_value(const char *path, const char *key, const char *value)
{
	return write_pairs(path, &key, &value, 1);
}

static int write_active(const char *id)
{
	char path[512];
	bmmainframe_card_path(path, sizeof path, "", FOLDER);
	mkdir(path, 0777);
	bmmainframe_card_path(path, sizeof path, FOLDER, ACTIVE_FILE);
	return write_value(path, "profile", id);
}

/* ---- The settings -------------------------------------------------------------- */

/* The settings a profile has of its own: the machine's. */
static const char *const keys[] = {
	"system", "ipl", "autoipl", "date", "palette"
};
#define N_KEYS ((int) (sizeof keys / sizeof keys[0]))
#define VALUE_MAX 512

struct settings {
	int has[N_KEYS];
	char value[N_KEYS][VALUE_MAX];
};

/* The running profile's, unless it is Main. */
static struct settings current;

static int find_key(const char *name)
{
	int k;
	for (k = 0; k < N_KEYS; k++)
		if (strcmp(name, keys[k]) == 0)
			return k;
	return -1;
}

const char *bmmainframe_option(const char *name, const char *default_value)
{
	int k = is_main(running.id) ? -1 : find_key(name);
	if (k < 0)
		return host_option(name, default_value);
	return current.has[k] ? current.value[k] : default_value;
}

/* Into profile ID's file. */
static int write_settings(const char *id, const struct settings *s)
{
	const char *v[N_KEYS];
	char path[512];
	int k;
	for (k = 0; k < N_KEYS; k++)
		v[k] = s->has[k] ? s->value[k] : NULL;
	profile_path(id, SETTINGS_FILE, path, sizeof path);
	return write_pairs(path, keys, v, N_KEYS);
}

/* Profile ID's: the running one's and Main's as they are now, the others'
   from their files. FALSE if there is none. */
static int read_settings(const char *id, struct settings *s)
{
	char path[512], line[VALUE_MAX + 64], *name, *v;
	FILE *f;
	int k;
	memset(s, 0, sizeof *s);
	if (is_main(id) || strcmp(id, running.id) == 0) {
		for (k = 0; k < N_KEYS; k++) {
			const char *value = is_main(id) ? host_option(keys[k], NULL)
			                                : bmmainframe_option(keys[k], NULL);
			if (value == NULL)
				continue;
			snprintf(s->value[k], VALUE_MAX, "%s", value);
			s->has[k] = TRUE;
		}
		return TRUE;
	}
	profile_path(id, SETTINGS_FILE, path, sizeof path);
	f = open_pairs(path);
	if (f == NULL)
		return FALSE;
	while (read_pair(f, line, sizeof line, &name, &v)) {
		k = find_key(name);
		if (k < 0)
			continue;
		snprintf(s->value[k], VALUE_MAX, "%s", v);
		s->has[k] = TRUE;
	}
	fclose(f);
	return TRUE;
}

int bmmainframe_option_save(const char *name, const char *value)
{
	int k = is_main(running.id) ? -1 : find_key(name);
	if (k < 0)
		return host_option_set(name, value) && host_options_save();
	if (strlen(value) >= VALUE_MAX)
		return FALSE;
	/* VALUE may be the setting itself. */
	memmove(current.value[k], value, strlen(value) + 1);
	current.has[k] = TRUE;
	return write_settings(running.id, &current);
}

/* ---- The list ------------------------------------------------------------------ */

/* Printable ASCII, without spaces at the ends. */
static int valid_name(const char *name, char *why, size_t size)
{
	size_t n = strlen(name), i;
	for (i = 0; i < n; i++)
		if ((unsigned char) name[i] < ' ' || (unsigned char) name[i] > '~')
			break;
	if (n == 0 || n > PROFILE_NAME_MAX || i < n || name[0] == ' ' || name[n - 1] == ' ') {
		snprintf(why, size, "A profile's name is 1 to %d plain letters, digits and signs.",
		         PROFILE_NAME_MAX);
		return FALSE;
	}
	return TRUE;
}

static int read_profile(const char *id, struct bmmainframe_profile *p)
{
	char path[512], name[PROFILE_NAME_MAX + 2], ignored[8];
	if (!valid_id(id))
		return FALSE;
	snprintf(p->id, sizeof p->id, "%s", id);
	if (is_main(id)) {
		strcpy(p->name, "Main");
		return TRUE;
	}
	profile_path(id, NAME_FILE, path, sizeof path);
	if (!read_value(path, "name", name, sizeof name) || !valid_name(name, ignored, sizeof ignored))
		return FALSE;
	strcpy(p->name, name);
	return TRUE;
}

static int by_name(const void *a, const void *b)
{
	const struct bmmainframe_profile *x = a, *y = b;
	int order = strcasecmp(x->name, y->name);
	return order != 0 ? order : strcmp(x->id, y->id);
}

int bmmainframe_profiles_list(struct bmmainframe_profile list[PROFILES_MAX])
{
	char path[512];
	struct dirent *e;
	DIR *dir;
	int n = 1;
	read_profile(PROFILE_MAIN, &list[0]);
	bmmainframe_card_path(path, sizeof path, "", FOLDER);
	dir = opendir(path);
	if (dir == NULL)
		return n;
	while (n < PROFILES_MAX && (e = readdir(dir)) != NULL)
		if (!is_main(e->d_name) && read_profile(e->d_name, &list[n]))
			n++;
	closedir(dir);
	qsort(list + 1, n - 1, sizeof list[0], by_name);
	return n;
}

/* ---- Starting and changing ------------------------------------------------------ */

void bmmainframe_profiles_start(void)
{
	static struct settings s;
	char path[512], id[PROFILE_ID_MAX + 2];
	struct bmmainframe_profile p;
	bmmainframe_card_path(path, sizeof path, FOLDER, ACTIVE_FILE);
	if (read_value(path, "profile", id, sizeof id) && !is_main(id)) {
		if (read_profile(id, &p) && read_settings(id, &s)) {
			current = s;
			running = p;
		} else {
			snprintf(message, sizeof message, "Profile %s can't be read: started Main", id);
			printf("BMMainframe: %s\n", message);
		}
	}
	printf("BMMainframe: profile %s\n", running.name);
}

static int cannot_write(char *why, size_t size)
{
	snprintf(why, size, "The SD card can't be written to.");
	return FALSE;
}

static int no_such_profile(char *why, size_t size)
{
	snprintf(why, size, "There is no such profile.");
	return FALSE;
}

int bmmainframe_profile_switch(const char *id, char *why, size_t size)
{
	static struct settings s;
	struct bmmainframe_profile p;
	if (strcmp(id, running.id) == 0) {
		snprintf(why, size, "%s is already running.", running.name);
		return FALSE;
	}
	if (!read_profile(id, &p))
		return no_such_profile(why, size);
	if (!read_settings(id, &s)) {
		snprintf(why, size, "%s has no settings (bmmainframe.cfg).", p.name);
		return FALSE;
	}
	if (!write_active(id))
		return cannot_write(why, size);
	message[0] = '\0';
	current = s;
	running = p;
	printf("BMMainframe: profile %s\n", running.name);
	bmmainframe_profile_changed();
	return TRUE;
}

/* A folder for NAME that isn't there yet, as "smart-basic" or
   "smart-basic-2". */
static int new_id(const char *name, char id[PROFILE_ID_MAX + 1])
{
	char base[PROFILE_ID_MAX + 1], path[512];
	struct stat st;
	int n = 0, i;
	for (; *name != '\0' && n < PROFILE_ID_MAX - 3; name++) {
		if (*name >= 'A' && *name <= 'Z')
			base[n++] = *name - 'A' + 'a';
		else if ((*name >= 'a' && *name <= 'z') || (*name >= '0' && *name <= '9'))
			base[n++] = *name;
		else if (n > 0 && base[n - 1] != '-')
			base[n++] = '-';
	}
	while (n > 0 && base[n - 1] == '-')
		n--;
	base[n] = '\0';
	if (n == 0)
		strcpy(base, "profile");
	for (i = 1; i < 100; i++) {
		if (i == 1)
			snprintf(id, PROFILE_ID_MAX + 1, "%s", base);
		else
			snprintf(id, PROFILE_ID_MAX + 1, "%.*s-%d", PROFILE_ID_MAX - 3, base, i);
		profile_path(id, "", path, sizeof path);
		if (!is_main(id) && stat(path, &st) != 0)
			return TRUE;
	}
	return FALSE;
}

static void remove_files(const char *id)
{
	static const char *const files[] = {SETTINGS_FILE, NAME_FILE};
	static const char *const ends[] = {"", ".bak", ".new"};
	char path[512], name[40];
	unsigned i, k;
	for (i = 0; i < sizeof files / sizeof files[0]; i++)
		for (k = 0; k < sizeof ends / sizeof ends[0]; k++) {
			snprintf(name, sizeof name, "%s%s", files[i], ends[k]);
			profile_path(id, name, path, sizeof path);
			unlink(path);
		}
	/* The folder stays if there is something else in it. */
	profile_path(id, "", path, sizeof path);
	rmdir(path);
}

int bmmainframe_profile_create(const char *name, char *why, size_t size)
{
	static struct settings s;
	struct bmmainframe_profile p;
	char path[512];
	if (!valid_name(name, why, size))
		return FALSE;
	strcpy(p.name, name);
	bmmainframe_card_path(path, sizeof path, "", FOLDER);
	mkdir(path, 0777);
	if (!new_id(name, p.id))
		return cannot_write(why, size);
	profile_path(p.id, "", path, sizeof path);
	if (mkdir(path, 0777) != 0)
		return cannot_write(why, size);
	read_settings(running.id, &s);
	profile_path(p.id, NAME_FILE, path, sizeof path);
	if (!write_value(path, "name", name) || !write_settings(p.id, &s) || !write_active(p.id)) {
		remove_files(p.id);
		return cannot_write(why, size);
	}
	current = s;
	running = p;
	printf("BMMainframe: new profile %s\n", p.name);
	return TRUE;
}

int bmmainframe_profile_rename(const char *id, const char *name, char *why, size_t size)
{
	struct bmmainframe_profile p;
	char path[512];
	if (is_main(id)) {
		snprintf(why, size, "Main keeps its name.");
		return FALSE;
	}
	if (!read_profile(id, &p))
		return no_such_profile(why, size);
	if (!valid_name(name, why, size))
		return FALSE;
	profile_path(id, NAME_FILE, path, sizeof path);
	if (!write_value(path, "name", name))
		return cannot_write(why, size);
	if (strcmp(id, running.id) == 0)
		strcpy(running.name, name);
	return TRUE;
}

int bmmainframe_profile_delete(const char *id, char *why, size_t size)
{
	struct bmmainframe_profile p;
	if (is_main(id) || strcmp(id, running.id) == 0) {
		snprintf(why, size, is_main(id) ? "Main can't be deleted."
		                                : "The running profile can't be deleted.");
		return FALSE;
	}
	if (!read_profile(id, &p))
		return no_such_profile(why, size);
	remove_files(id);
	if (read_profile(id, &p))
		return cannot_write(why, size);
	printf("BMMainframe: deleted profile %s\n", id);
	return TRUE;
}

/* ---- The web UI's requests ------------------------------------------------------ */

/* Made and collected on core 0 and done on the emulator's, as the disks' are
   (platform.c). */
enum { STATE_IDLE, STATE_CLAIMED, STATE_QUEUED, STATE_WORKING, STATE_DONE, STATE_ABANDONED };
static int state;
static enum bmmainframe_profile_job request_job;
static char request_a[80], request_b[80];
static int answer_status;
static char answer[64 * 1024];
static size_t answer_length;

static int change_state(int from, int to)
{
	return __atomic_compare_exchange_n(&state, &from, to, 0,
	                                   __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

int bmmainframe_profile_request(enum bmmainframe_profile_job job, const char *a, const char *b)
{
	if (!change_state(STATE_IDLE, STATE_CLAIMED))
		return FALSE;
	request_job = job;
	snprintf(request_a, sizeof request_a, "%s", a);
	snprintf(request_b, sizeof request_b, "%s", b);
	__atomic_store_n(&state, STATE_QUEUED, __ATOMIC_RELEASE);
	return TRUE;
}

int bmmainframe_profile_result(const char **text, int timeout)
{
	for (;;) {
		int now = __atomic_load_n(&state, __ATOMIC_ACQUIRE);
		if (now == STATE_DONE) {
			*text = answer;
			return answer_status;
		}
		if (!timeout)
			return 0;
		if (now == STATE_IDLE || now == STATE_ABANDONED
		    || (now == STATE_QUEUED && change_state(now, STATE_IDLE))
		    || (now == STATE_WORKING && change_state(now, STATE_ABANDONED))) {
			*text = "the emulator didn't answer";
			return 504;
		}
	}
}

void bmmainframe_profile_release(void)
{
	change_state(STATE_DONE, STATE_IDLE);
}

static void add(const char *format, ...)
{
	va_list args;
	int n;
	va_start(args, format);
	n = vsnprintf(answer + answer_length, sizeof answer - answer_length, format, args);
	va_end(args);
	if (n > 0)
		answer_length += n;
	if (answer_length >= sizeof answer)
		answer_length = sizeof answer - 1;
}

/* A JSON string. */
static void add_string(const char *s)
{
	add("\"");
	for (; *s != '\0'; s++) {
		unsigned char c = *s;
		if (c == '"' || c == '\\')
			add("\\%c", c);
		else if (c < ' ')
			add("\\u%04x", c);
		else
			add("%c", c);
	}
	add("\"");
}

static const char *setting(const struct settings *s, const char *name)
{
	int k = find_key(name);
	return s->has[k] ? s->value[k] : "";
}

/* Its configuration file, without its folder. */
static void add_media(const struct settings *s)
{
	const char *path = setting(s, "system"), *slash = strrchr(path, '/');
	if (path[0] == '\0')
		return;
	add("{\"drive\":\"Configuration\",\"image\":");
	add_string(slash ? slash + 1 : path);
	add("}");
}

static void list_profiles(void)
{
	static struct bmmainframe_profile list[PROFILES_MAX];
	static struct settings s;
	int n = bmmainframe_profiles_list(list), i;
	add("{\"running\":\"%s\",\"message\":", running.id);
	add_string(message);
	add(",\"profiles\":[");
	for (i = 0; i < n; i++) {
		size_t start = answer_length;
		read_settings(list[i].id, &s);
		add("%s{\"id\":\"%s\",\"name\":", i ? "," : "", list[i].id);
		add_string(list[i].name);
		add(",\"machine\":");
		add_string(setting(&s, "system")[0] ? bmmainframe_system_name(setting(&s, "system"))
		                                    : "The first system on the card");
		add(",\"media\":[");
		add_media(&s);
		add("]}");
		/* The answer has to end properly. */
		if (answer_length > sizeof answer - 8) {
			answer_length = start;
			break;
		}
	}
	add("]}");
}

int bmmainframe_profile_request_pending(void)
{
	return __atomic_load_n(&state, __ATOMIC_ACQUIRE) == STATE_QUEUED
	       && request_job != PROFILE_JOB_LIST;
}

void bmmainframe_do_profile_request(enum bmmainframe_profile_when when)
{
	char why[160] = "OK";
	int ok = TRUE;
	/* The web UI sets the job before the state. */
	if (__atomic_load_n(&state, __ATOMIC_ACQUIRE) != STATE_QUEUED
	    || (when == PROFILES_IN_MENU && request_job != PROFILE_JOB_LIST)
	    || !change_state(STATE_QUEUED, STATE_WORKING))
		return;
	answer_length = 0;
	answer[0] = '\0';
	if (when == PROFILES_UPDATING && request_job != PROFILE_JOB_LIST) {
		snprintf(why, sizeof why, "An update is waiting on the screen.");
		ok = FALSE;
	} else switch (request_job) {
	case PROFILE_JOB_LIST: list_profiles(); break;
	case PROFILE_JOB_SWITCH: ok = bmmainframe_profile_switch(request_a, why, sizeof why); break;
	case PROFILE_JOB_CREATE: ok = bmmainframe_profile_create(request_a, why, sizeof why); break;
	case PROFILE_JOB_RENAME:
		ok = bmmainframe_profile_rename(request_a, request_b, why, sizeof why);
		break;
	case PROFILE_JOB_DELETE: ok = bmmainframe_profile_delete(request_a, why, sizeof why); break;
	}
	if (request_job != PROFILE_JOB_LIST)
		add("%s", why);
	if (!ok)
		printf("Web UI: %s\n", why);
	answer_status = ok ? 200 : 409;
	/* Given up on meanwhile: nobody collects it. */
	if (!change_state(STATE_WORKING, STATE_DONE))
		__atomic_store_n(&state, STATE_IDLE, __ATOMIC_RELEASE);
}
