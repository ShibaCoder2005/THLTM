/*
 * replay.c - Ghi, liệt kê và mở tệp replay .rep để truyền theo chunk qua TCP (B7)
 */

#include "replay.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int ensure_single_dir(const char *path) {
    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    if (mkdir(path, 0755) == 0 || errno == EEXIST) {
        return 0;
    }
    return -1;
}

int replay_ensure_dir(const char *dir) {
    char tmp[512];
    size_t len;
    size_t i;

    if (dir == NULL || dir[0] == '\0') {
        return -1;
    }
    len = strlen(dir);
    if (len >= sizeof(tmp)) {
        return -1;
    }
    memcpy(tmp, dir, len + 1u);

    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (ensure_single_dir(tmp) != 0) {
                return -1;
            }
            tmp[i] = '/';
        }
    }
    return ensure_single_dir(tmp);
}

static int parse_match_filename(const char *name, uint32_t *out_id) {
    unsigned long val = 0;
    char *end = NULL;

    if (strncmp(name, "match_", 6) != 0) {
        return 0;
    }
    val = strtoul(name + 6, &end, 10);
    if (end == name + 6 || strcmp(end, ".rep") != 0 || val == 0 || val > 0xFFFFFFFFul) {
        return 0;
    }
    *out_id = (uint32_t)val;
    return 1;
}

uint32_t replay_next_match_id(const char *dir) {
    DIR *dp;
    struct dirent *ent;
    uint32_t max_id = 0u;

    if (dir == NULL || dir[0] == '\0') {
        return 1u;
    }
    dp = opendir(dir);
    if (dp == NULL) {
        return 1u;
    }
    while ((ent = readdir(dp)) != NULL) {
        uint32_t id = 0u;
        if (parse_match_filename(ent->d_name, &id) && id > max_id) {
            max_id = id;
        }
    }
    closedir(dp);
    return max_id + 1u;
}

int replay_rec_start(replay_recorder_t *rec, const char *dir,
                     uint32_t match_id, uint8_t map_id, uint8_t mode_flags) {
    char path[640];
    replay_file_hdr_t hdr;
    int n;

    if (rec == NULL) {
        return -1;
    }
    replay_rec_finish(rec);
    if (dir == NULL || dir[0] == '\0') {
        return -1;
    }
    if (replay_ensure_dir(dir) != 0) {
        return -1;
    }

    n = snprintf(path, sizeof(path), "%s/match_%u.rep", dir, (unsigned)match_id);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return -1;
    }

    rec->fp = fopen(path, "wb");
    if (rec->fp == NULL) {
        return -1;
    }
    rec->match_id = match_id;
    rec->map_id = map_id;
    rec->mode_flags = mode_flags;
    rec->frame_count = 0u;

    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.magic, "BKRP", 4);
    hdr.match_id = htonl(match_id);
    hdr.map_id = map_id;
    hdr.mode_flags = mode_flags;
    hdr.tick_hz = htons((uint16_t)TICK_RATE_HZ);
    hdr.frame_count = htonl(0u);
    if (fwrite(&hdr, 1, sizeof(hdr), rec->fp) != sizeof(hdr)) {
        fclose(rec->fp);
        rec->fp = NULL;
        return -1;
    }
    return 0;
}

void replay_rec_append(replay_recorder_t *rec, const world_snapshot_pkt_t *snap_net) {
    if (rec == NULL || rec->fp == NULL || snap_net == NULL) {
        return;
    }
    if (rec->frame_count >= MAX_REPLAY_FRAMES) {
        return;
    }
    if (fwrite(snap_net, 1, sizeof(*snap_net), rec->fp) == sizeof(*snap_net)) {
        rec->frame_count++;
    }
}

void replay_rec_finish(replay_recorder_t *rec) {
    replay_file_hdr_t hdr;

    if (rec == NULL || rec->fp == NULL) {
        return;
    }
    if (fseek(rec->fp, 0, SEEK_SET) == 0) {
        memset(&hdr, 0, sizeof(hdr));
        memcpy(hdr.magic, "BKRP", 4);
        hdr.match_id = htonl(rec->match_id);
        hdr.map_id = rec->map_id;
        hdr.mode_flags = rec->mode_flags;
        hdr.tick_hz = htons((uint16_t)TICK_RATE_HZ);
        hdr.frame_count = htonl(rec->frame_count);
        (void)fwrite(&hdr, 1, sizeof(hdr), rec->fp);
    }
    fflush(rec->fp);
    fclose(rec->fp);
    rec->fp = NULL;
}

typedef struct {
    uint32_t match_id;
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint32_t frame_count;
    uint32_t total_bytes;
} replay_sort_item_t;

static int cmp_replay_desc(const void *a, const void *b) {
    const replay_sort_item_t *x = (const replay_sort_item_t *)a;
    const replay_sort_item_t *y = (const replay_sort_item_t *)b;
    if (x->match_id > y->match_id) {
        return -1;
    }
    if (x->match_id < y->match_id) {
        return 1;
    }
    return 0;
}

size_t replay_list_dir(const char *dir, tcp_replay_info_t *out_net, size_t max_items) {
    DIR *dp;
    struct dirent *ent;
    replay_sort_item_t items[64];
    size_t count = 0u;
    size_t out_n;
    size_t i;

    if (dir == NULL || dir[0] == '\0' || out_net == NULL || max_items == 0u) {
        return 0u;
    }
    dp = opendir(dir);
    if (dp == NULL) {
        return 0u;
    }

    while ((ent = readdir(dp)) != NULL && count < 64u) {
        uint32_t mid = 0u;
        char path[640];
        FILE *fp;
        replay_file_hdr_t hdr;
        long fsize;
        uint32_t fc;

        if (!parse_match_filename(ent->d_name, &mid)) {
            continue;
        }
        if (snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name) <= 0) {
            continue;
        }
        fp = fopen(path, "rb");
        if (fp == NULL) {
            continue;
        }
        if (fread(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr) || memcmp(hdr.magic, "BKRP", 4) != 0) {
            fclose(fp);
            continue;
        }
        if (fseek(fp, 0, SEEK_END) != 0) {
            fclose(fp);
            continue;
        }
        fsize = ftell(fp);
        fclose(fp);
        if (fsize < (long)sizeof(hdr)) {
            continue;
        }
        fc = ntohl(hdr.frame_count);
        if (fc == 0u) {
            continue;
        }
        items[count].match_id = ntohl(hdr.match_id);
        items[count].map_id = hdr.map_id;
        items[count].mode_flags = hdr.mode_flags;
        items[count].frame_count = fc;
        items[count].total_bytes = (uint32_t)fsize;
        count++;
    }
    closedir(dp);

    qsort(items, count, sizeof(items[0]), cmp_replay_desc);
    out_n = (count < max_items) ? count : max_items;
    for (i = 0u; i < out_n; i++) {
        memset(&out_net[i], 0, sizeof(out_net[i]));
        out_net[i].match_id = htonl(items[i].match_id);
        out_net[i].map_id = items[i].map_id;
        out_net[i].mode_flags = items[i].mode_flags;
        out_net[i].frame_count = htonl(items[i].frame_count);
        out_net[i].total_bytes = htonl(items[i].total_bytes);
    }
    return out_n;
}

FILE *replay_open_download(const char *dir, uint32_t match_id,
                           uint32_t *out_total_bytes, uint32_t *out_total_chunks) {
    char path[640];
    FILE *fp;
    replay_file_hdr_t hdr;
    long fsize;
    int n;

    if (dir == NULL || dir[0] == '\0' || match_id == 0u) {
        return NULL;
    }
    /* Chỉ format số nguyên không dấu: chống path traversal tuyệt đối */
    n = snprintf(path, sizeof(path), "%s/match_%u.rep", dir, (unsigned)match_id);
    if (n <= 0 || (size_t)n >= sizeof(path)) {
        return NULL;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return NULL;
    }
    if (fread(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr) || memcmp(hdr.magic, "BKRP", 4) != 0) {
        fclose(fp);
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    fsize = ftell(fp);
    if (fsize < (long)sizeof(hdr) || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    if (out_total_bytes != NULL) {
        *out_total_bytes = (uint32_t)fsize;
    }
    if (out_total_chunks != NULL) {
        *out_total_chunks = ((uint32_t)fsize + REPLAY_CHUNK_MAX - 1u) / REPLAY_CHUNK_MAX;
    }
    return fp;
}
