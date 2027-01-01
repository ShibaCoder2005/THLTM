#ifndef THLTM_REPLAY_H
#define THLTM_REPLAY_H

/*
 * replay.h - Ghi và phát lại tệp replay nhị phân .rep (B7)
 *
 * Định dạng tệp .rep (Big-Endian):
 *   Header 16 byte:  "BKRP" | match_id(4B) | map_id(1B) | mode_flags(1B) | tick_hz(2B) | frame_count(4B)
 *   Body:            frame_count x 64 byte (world_snapshot_pkt_t ở network byte order)
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "protocol.h"

#pragma pack(push, 1)
typedef struct {
    char     magic[4];    /* "BKRP" */
    uint32_t match_id;    /* BE32 */
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint16_t tick_hz;     /* BE16 = TICK_RATE_HZ */
    uint32_t frame_count; /* BE32 */
} replay_file_hdr_t;
#pragma pack(pop)

PROTO_STATIC_ASSERT(sizeof(replay_file_hdr_t) == 16, replay_file_hdr_16);

typedef struct {
    FILE    *fp;
    uint32_t match_id;
    uint8_t  map_id;
    uint8_t  mode_flags;
    uint32_t frame_count;
} replay_recorder_t;

int      replay_ensure_dir(const char *dir);
uint32_t replay_next_match_id(const char *dir);

int  replay_rec_start(replay_recorder_t *rec, const char *dir,
                      uint32_t match_id, uint8_t map_id, uint8_t mode_flags);
void replay_rec_append(replay_recorder_t *rec, const world_snapshot_pkt_t *snap_net);
void replay_rec_finish(replay_recorder_t *rec);

size_t replay_list_dir(const char *dir, tcp_replay_info_t *out_net, size_t max_items);
FILE  *replay_open_download(const char *dir, uint32_t match_id,
                            uint32_t *out_total_bytes, uint32_t *out_total_chunks);

#endif /* THLTM_REPLAY_H */
