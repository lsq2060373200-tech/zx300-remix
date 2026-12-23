/* SPDX-License-Identifier: MIT. Private service state, one owner per process. */
#include "playback_session.h"
#include "stream_start.h"
struct native_job {pid_t pid;char kind[24],arg[300],out[160],err[160],local[1024];};
static struct playback_service_state {
 bool output_resume,transport_lost;uint64_t output_deadline,reconnect_deadline,reconnect_after;unsigned start_seek,reconnect_attempt,reconnect_position;
 bool download_recovering;uint64_t download_retry_at,download_deadline;unsigned download_attempt;
 bool buffering,tail_ready,active,paused,hold,waiting,ended,liked,stream_failed,offline,offline_only,clearing;bool key_down[KEY_MAX+1];uint64_t heartbeat;int play_mode;
 struct native_job jobs[5],stream,prefetch;
 unsigned prefetch_retries;uint64_t prefetch_retry_at;
 char thumb_id[24];unsigned thumb_revision;uint64_t thumb_started;
 char prefetch_path[512],prefetch_id[24],prefetch_cached_id[24];unsigned prefetch_received,prefetch_total;int prefetch_status;bool prefetch_failed;pid_t player;int player_in,player_out,volume,index;
 struct playback_session session;
 struct stream_start start;
 bool announced,decoder_error;
 uint64_t pipe_error_at;
 unsigned pause_generation;uint64_t pause_deadline;
 char stream_path[512],message[180];
 unsigned revision,art_revision,lyric_revision,volume_revision,art_attempts;uint64_t art_retry_at,art_last_attempt;bool art_ready;char kind[24],result[131072],lrc[65536];
 char qr_bits[12000];int qr_size;unsigned elapsed,received,total,source_rate,source_bits,source_channels,output_bits;
 unsigned pcm_buffer_ms,pcm_xruns,pcm_suspends,pcm_latency;
 bool pcm4_open,pcm4_restore_idle,pcm4_stalled,jack_lost;
 cJSON *queue;
 unsigned queue_revision; /* advances on structural changes, not playhead changes */
} native={.player_in=-1,.player_out=-1,.volume=31,.play_mode=-1};

static inline bool native_pcm_live(void){
 return native.active&&native.player>0&&!native.paused&&!native.ended;
}
