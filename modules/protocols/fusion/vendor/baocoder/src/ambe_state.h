/* SPDX-License-Identifier: ISC
 * Local private state layout for the caller-owned codec adapter.
 * Kept out of the public baocoder and firmware headers.
 */
#ifndef AMBE_STATE_H
#define AMBE_STATE_H
#include "ambe.h"
#include "ambe_analysis_int.h"

struct ambe_encoder {
    ambe_analysis an;
    ambe_voicing  vc;
    ambe_parms    cur;
    ambe_parms    prev;
    ambe_parms    prev_enh;
};

struct ambe_decoder {
    ambe_parms cur;
    ambe_parms prev;
    ambe_parms prev_enh;
    int        uvquality;
    uint32_t   rng;
};
#endif
