/* Reconcile /private/var/containers/Shared/SystemGroup permissions before launchd.
 * On the persistent HFS data volume, some pre-existing SystemGroup containers have
 * corrupted HFS owner/mode (-2/-2 mode 000) or root-only ownership blocking mobile (501),
 * _analyticsd (263), and _iconservices (276). Work without following symlinks. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define UNKNOWN_ID ((uid_t)-2)
#define MAX_WALK_DEPTH 8

struct group_owner_rule {
	const char *identifier;
	uid_t uid;
	gid_t gid;
};

static const struct group_owner_rule owner_rules[] = {
	{ "systemgroup.com.apple.osanalytics", 263, 263 },
	{ "systemgroup.com.apple.lsd.iconscache", 276, 276 },
	{ "systemgroup.com.apple.iconservices", 276, 276 },
	{ "systemgroup.com.apple.mobile.installationhelperlogs", 33, 33 },
	{ "systemgroup.com.apple.mobilegestaltcache", 0, 0 },
	{ "systemgroup.com.apple.installcoordinationd", 501, 501 },
	{ "systemgroup.com.apple.AssetCacheLocatorService", 501, 501 },
	{ "systemgroup.com.apple.bluetooth", 501, 501 },
	{ "systemgroup.com.apple.configurationprofiles", 501, 501 },
	{ "systemgroup.com.apple.lsd", 501, 501 },
};

static bool
buffer_contains(const char *haystack, size_t len, const char *needle)
{
	size_t nlen = strlen(needle);
	if (nlen == 0 || len < nlen) {
		return false;
	}
	for (size_t i = 0; i <= len - nlen; i++) {
		if (memcmp(haystack + i, needle, nlen) == 0) {
			return true;
		}
	}
	return false;
}

static bool
detect_container_owner(int dirfd, const char *dirname, uid_t *uid_out, gid_t *gid_out,
    bool *known_out)
{
	*uid_out = 501;
	*gid_out = 501;
	*known_out = false;

	for (size_t i = 0; i < sizeof(owner_rules) / sizeof(owner_rules[0]); i++) {
		if (strcmp(dirname, owner_rules[i].identifier) == 0) {
			*uid_out = owner_rules[i].uid;
			*gid_out = owner_rules[i].gid;
			*known_out = true;
			return true;
		}
	}

	int meta = openat(dirfd, ".com.apple.mobile_container_manager.metadata.plist",
	    O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (meta >= 0) {
		char buf[8192];
		ssize_t n = read(meta, buf, sizeof(buf));
		close(meta);
		if (n > 0) {
			for (size_t i = 0; i < sizeof(owner_rules) / sizeof(owner_rules[0]); i++) {
				if (buffer_contains(buf, (size_t)n, owner_rules[i].identifier)) {
					*uid_out = owner_rules[i].uid;
					*gid_out = owner_rules[i].gid;
					*known_out = true;
					return true;
				}
			}
		}
	}

	struct stat st;
	if (fstatat(dirfd, "Library/CoreAnalytics", &st, AT_SYMLINK_NOFOLLOW) == 0) {
		*uid_out = 263;
		*gid_out = 263;
		*known_out = true;
		return true;
	}
	return false;
}

static void
repair_tree(int dirfd, uid_t target_uid, gid_t target_gid, bool force_owner, int depth,
    unsigned *dirs_fixed, unsigned *files_fixed)
{
	struct stat st;
	if (fstat(dirfd, &st) == 0 && S_ISDIR(st.st_mode)) {
		bool bad_owner = (st.st_uid == UNKNOWN_ID || st.st_gid == (gid_t)UNKNOWN_ID ||
		    (force_owner && (st.st_uid != target_uid || st.st_gid != target_gid)));
		mode_t cur_mode = st.st_mode & 07777;
		mode_t want_mode = cur_mode | 0755;
		if (bad_owner) {
			if (fchown(dirfd, target_uid, target_gid) == 0) {
				(*dirs_fixed)++;
			}
		}
		if (cur_mode != want_mode) {
			if (fchmod(dirfd, want_mode) == 0 && !bad_owner) {
				(*dirs_fixed)++;
			}
		}
	}
	if (depth >= MAX_WALK_DEPTH) {
		return;
	}

	int dupfd = dup(dirfd);
	if (dupfd < 0) {
		return;
	}
	DIR *dir = fdopendir(dupfd);
	if (!dir) {
		close(dupfd);
		return;
	}
	struct dirent *ent;
	while ((ent = readdir(dir)) != NULL) {
		if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
			continue;
		}
		struct stat est;
		if (fstatat(dirfd, ent->d_name, &est, AT_SYMLINK_NOFOLLOW) != 0) {
			continue;
		}
		if (S_ISLNK(est.st_mode)) {
			continue;
		}
		if (S_ISDIR(est.st_mode)) {
			/* Ensure directory is traversable before opening it. */
			if ((est.st_mode & 0700) != 0700) {
				(void)fchmodat(dirfd, ent->d_name, (est.st_mode & 07777) | 0755, AT_SYMLINK_NOFOLLOW);
			}
			int child = openat(dirfd, ent->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if (child >= 0) {
				repair_tree(child, target_uid, target_gid, force_owner, depth + 1, dirs_fixed, files_fixed);
				close(child);
			}
		} else if (S_ISREG(est.st_mode)) {
			bool bad_owner = (est.st_uid == UNKNOWN_ID || est.st_gid == (gid_t)UNKNOWN_ID ||
			    (force_owner && (est.st_uid != target_uid || est.st_gid != target_gid)));
			mode_t cur_mode = est.st_mode & 07777;
			mode_t want_mode = (cur_mode == 0) ? 0644 : (cur_mode | 0644);
			if (bad_owner) {
				if (fchownat(dirfd, ent->d_name, target_uid, target_gid, AT_SYMLINK_NOFOLLOW) == 0) {
					(*files_fixed)++;
				}
			}
			if (cur_mode != want_mode) {
				if (fchmodat(dirfd, ent->d_name, want_mode, AT_SYMLINK_NOFOLLOW) == 0 && !bad_owner) {
					(*files_fixed)++;
				}
			}
		}
	}
	closedir(dir);
}

static void
ensure_traversable_root(const char *path)
{
	int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0) {
		return;
	}
	struct stat st;
	if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
		if (st.st_uid == UNKNOWN_ID || st.st_gid == (gid_t)UNKNOWN_ID) {
			(void)fchown(fd, 0, 0);
		}
		if ((st.st_mode & 0755) != 0755) {
			(void)fchmod(fd, (st.st_mode & 07777) | 0755);
		}
	}
	close(fd);
}

static void
repair_optional_dir(const char *path, uid_t target_uid, gid_t target_gid, bool force_owner)
{
	int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0) {
		return;
	}
	unsigned dirs_fixed = 0, files_fixed = 0;
	repair_tree(fd, target_uid, target_gid, force_owner, 0, &dirs_fixed, &files_fixed);
	if (dirs_fixed != 0 || files_fixed != 0) {
		fprintf(stderr, "UMI SystemGroup: repaired %s -> %u:%u (dirs=%u files=%u)\n",
		    path, (unsigned)target_uid, (unsigned)target_gid, dirs_fixed, files_fixed);
	}
	close(fd);
}

int
main(void)
{
	ensure_traversable_root("/private/var/containers");
	ensure_traversable_root("/private/var/containers/Shared");
	ensure_traversable_root("/private/var/containers/Data");
	ensure_traversable_root("/private/var/db");

	repair_optional_dir("/private/var/db/lsd", 501, 501, true);
	repair_optional_dir("/private/var/db/PlugInKit-Annotations", 0, 0, false);
	repair_optional_dir("/private/var/installd", 33, 33, true);
	repair_optional_dir("/private/var/containers/Data/System", 0, 0, false);

	unsigned containers = 0, dirs_fixed = 0, files_fixed = 0;
	const char *sg_path = "/private/var/containers/Shared/SystemGroup";
	int sg_fd = open(sg_path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (sg_fd < 0) {
		fprintf(stderr, "UMI SystemGroup: %s unavailable errno=%d\n", sg_path, errno);
	} else {
		struct stat sg_st;
		if (fstat(sg_fd, &sg_st) == 0) {
			if (sg_st.st_uid == UNKNOWN_ID || sg_st.st_gid == (gid_t)UNKNOWN_ID) {
				(void)fchown(sg_fd, 0, 0);
			}
			if ((sg_st.st_mode & 0755) != 0755) {
				(void)fchmod(sg_fd, (sg_st.st_mode & 07777) | 0755);
			}
		}

		DIR *dir = fdopendir(sg_fd);
		if (!dir) {
			close(sg_fd);
			return 1;
		}

		struct dirent *ent;
		while ((ent = readdir(dir)) != NULL) {
			if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
				continue;
			}
			struct stat st;
			if (fstatat(sg_fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || S_ISLNK(st.st_mode) ||
			    !S_ISDIR(st.st_mode)) {
				continue;
			}
			if ((st.st_mode & 0700) != 0700) {
				(void)fchmodat(sg_fd, ent->d_name, (st.st_mode & 07777) | 0755, AT_SYMLINK_NOFOLLOW);
			}
			int cfd = openat(sg_fd, ent->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if (cfd < 0) {
				continue;
			}
			containers++;
			uid_t target_uid = 501;
			gid_t target_gid = 501;
			bool known = false;
			(void)detect_container_owner(cfd, ent->d_name, &target_uid, &target_gid, &known);
			unsigned d_before = dirs_fixed, f_before = files_fixed;
			repair_tree(cfd, target_uid, target_gid, known, 0, &dirs_fixed, &files_fixed);
			if (dirs_fixed != d_before || files_fixed != f_before) {
				fprintf(stderr, "UMI SystemGroup: repaired %s -> %u:%u (dirs=%u files=%u)\n",
				    ent->d_name, (unsigned)target_uid, (unsigned)target_gid,
				    dirs_fixed - d_before, files_fixed - f_before);
			}
			close(cfd);
		}
		closedir(dir);
	}
	fprintf(stderr, "UMI SystemGroup: checked=%u dirs_fixed=%u files_fixed=%u\n",
	    containers, dirs_fixed, files_fixed);
	return 0;
}
