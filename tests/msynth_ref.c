/* msynth without its SSE2 loops, its functions renamed: what test_msynth compares the SSE2 build with */
#define MSYNTH_SCALAR
#define msynth_new ref_new
#define msynth_free ref_free
#define msynth_download ref_download
#define msynth_unload ref_unload
#define msynth_midi ref_midi
#define msynth_set_priority ref_set_priority
#define msynth_get_priority ref_get_priority
#define msynth_get_stats ref_get_stats
#define msynth_set_clock ref_set_clock
#define msynth_render ref_render
#define msynth_read ref_read
#define msynth_seek ref_seek
#define msynth_silence ref_silence
#define msynth_mute ref_mute
#define msynth_delay ref_delay
#define msynth_stats_restart ref_stats_restart
#define msynth_take_state ref_take_state
#define msynth_assign_buses ref_assign_buses
#define msynth_play_voice ref_play_voice
#define msynth_stop_voice ref_stop_voice
#define msynth_set_fixes ref_set_fixes
#define msynth_set_mmx ref_set_mmx
#define msynth_set_xp ref_set_xp
#define msynth_set_gsbank ref_set_gsbank
#define msynth_fresh ref_fresh
#define msynth_set_gain ref_set_gain
#define msynth_set_lr_gain ref_set_lr_gain
#include "../src/music/msynth.c"
