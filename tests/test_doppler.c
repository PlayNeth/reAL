/* test_doppler [expected] - reAL's Doppler for DirectMusic's sink buffers on the cases in doppler_cases.h (the frequency dsound
 * computes and the synth's pitch offset), printed as dopptest prints Microsoft's; or, with what that printed at 53 bits
 * (tests/gt/doppler.txt: "dopptest 53" on Windows 7's DLLs), compared with it. */
#include <stdio.h>
#include <string.h>
#include "../src/spatial.h"
#include "doppler_cases.h"

int main(int argc, char **argv)
{
    const unsigned rate = 22050;
    FILE *want = argc > 1 ? fopen(argv[1], "r") : NULL;
    int bad = argc > 1 && !want;
    for (unsigned i = 0; i < DOP_NCASES; i++) {
        const dop_case *c = &dop_cases[i];
        rl_listener3d l; rl_source3d s;
        rl_listener_defaults(&l); rl_source_defaults(&s);
        l.pos = (rl_vec3){ c->lpos[0], c->lpos[1], c->lpos[2] };
        l.vel = (rl_vec3){ c->lvel[0], c->lvel[1], c->lvel[2] };
        l.doppler_factor = c->ldoppler; l.distance_factor = c->ldist;
        s.pos = (rl_vec3){ c->bpos[0], c->bpos[1], c->bpos[2] };
        s.vel = (rl_vec3){ c->bvel[0], c->bvel[1], c->bvel[2] };
        s.mode = c->mode;
        unsigned f = c->freq ? c->freq : rate;
        if (s.mode != RL_DS3DMODE_DISABLE) f = rl_spatial_doppler_ds(&l, &s, f);
        char is[64], line[64] = "";
        snprintf(is, sizeof(is), "case %u freq %u cents %d\n", i, f, rl_sink_cents(f, rate));
        if (!want) { fputs(is, stdout); continue; }
        if (!fgets(line, sizeof(line), want) || strcmp(is, line)) { printf("is %sMicrosoft's %s", is, line); bad = 1; }
    }
    if (argc > 1) printf("Doppler: %u cases%s\n", (unsigned)DOP_NCASES, bad ? ": WRONG" : ", as Microsoft's");
    return bad;
}
