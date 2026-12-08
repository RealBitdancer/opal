/*
    Copyright (c) 2026 Bitdancer (github.com/RealBitdancer).
    SPDX-License-Identifier: MIT

    Opal OPL3 emulator core.

    The output resampler follows the public-domain Opal by Shayde/Reality. Everything else is
    written from scratch. See THIRD_PARTY_LICENSES.md.
*/

#include "opal/opal.h"

#include <stdint.h>
#include <string.h>

#define OPAL_OPERATORS_PER_BANK 18
#define OPAL_OPERATORS_PER_CHANNEL 2u
#define OPAL_PAIRS_PER_BANK 3u
#define OPAL_VOICE_STRIDE 3
#define OPAL_RIGHT_SUM_SLOT 14
#define OPAL_LEFT_SUM_SLOT 32
#define OPAL_BASS_DRUM_CHANNEL 6
#define OPAL_RHYTHM_FIRST_SLOT 12
#define OPAL_HI_HAT_SLOT 13
#define OPAL_TOM_SLOT 14
#define OPAL_SNARE_SLOT 16
#define OPAL_CYMBAL_SLOT 17
#define OPAL_HI_HAT_PHASE_NOISY 0xD0u
#define OPAL_HI_HAT_PHASE_QUIET 0x34u
#define OPAL_CYMBAL_PHASE 0x80u
#define OPAL_SLOTS_PER_NOISE_STEP 2u
#define OPAL_NEW_REGISTER 0x105u
#define OPAL_FOUR_OP_REGISTER 0x104u
#define OPAL_RHYTHM_REGISTER 0xBDu
#define OPAL_PAIR_ENABLE_MASK 0x3Fu
#define OPAL_OUTPUT_BOTH_SIDES 3u
#define OPAL_WAVEFORM_MASK_NEW 7u
#define OPAL_WAVEFORM_MASK_OPL2 3u
#define OPAL_ENVELOPE_SILENT 511u
#define OPAL_ENVELOPE_OFF_ZONE 504u
#define OPAL_ENVELOPE_PERIOD ((UINT64_C(1) << 36) - 1u)
#define OPAL_RATE_FAST 48u
#define OPAL_RATE_INSTANT 60u
#define OPAL_TREMOLO_STEPS 210u
#define OPAL_TREMOLO_PEAK 105u
#define OPAL_AUDIBLE_LEVEL_LIMIT 3072u
#define OPAL_EXPONENT_IMPLICIT_ONE 1024u
#define OPAL_FULL_GAIN 256
#define OPAL_FEEDBACK_NEAR_TAP 1
#define OPAL_FEEDBACK_FAR_TAP 3

#define OPAL_ALGORITHM_FM 0u
#define OPAL_ALGORITHM_ADDITIVE 1u
#define OPAL_ALGORITHM_CHAIN 2u
#define OPAL_ALGORITHM_TWO_PAIRS 3u
#define OPAL_ALGORITHM_SOLO_CHAIN 4u
#define OPAL_ALGORITHM_SOLO_PAIR 5u
#define OPAL_ALGORITHM_KICK_FM 6u
#define OPAL_ALGORITHM_KICK_DIRECT 7u
#define OPAL_ALGORITHM_PERCUSSION 8u
#define OPAL_ALGORITHM_CHAIN_SOLO 9u
#define OPAL_ALGORITHM_COUNT 10u

typedef struct OpalEnvelopeTime
{
    bool odd;
    uint64_t count;
} OpalEnvelopeTime;

typedef struct OpalAlgorithm
{
    uint8_t operatorCount;
    uint8_t chainMask;
    uint8_t carrierMask;
    uint8_t gain;
    bool selfFeedback;
} OpalAlgorithm;

typedef struct OpalWave
{
    uint16_t attenuation;
    bool negative;
    bool silent;
} OpalWave;

typedef struct OpalVibratoStep
{
    uint8_t halves;
    bool negative;
} OpalVibratoStep;

// clang-format off
static const uint16_t opalMulTimes2[16] =
{
    1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 20, 24, 24, 30, 30,
};

static const uint8_t opalKslRom[16] =
{
    0, 32, 40, 45, 48, 51, 53, 55, 56, 58, 59, 60, 61, 62, 63, 64
};

/* Decapped OPL2/OPL3 exponent ROM, raw ten-bit values in ascending order. */
static const uint16_t opalExponentRom[0x100] =
{
    0x000, 0x003, 0x006, 0x008, 0x00B, 0x00E, 0x011, 0x014,
    0x016, 0x019, 0x01C, 0x01F, 0x022, 0x025, 0x028, 0x02A,
    0x02D, 0x030, 0x033, 0x036, 0x039, 0x03C, 0x03F, 0x042,
    0x045, 0x048, 0x04B, 0x04E, 0x051, 0x054, 0x057, 0x05A,
    0x05D, 0x060, 0x063, 0x066, 0x069, 0x06C, 0x06F, 0x072,
    0x075, 0x078, 0x07B, 0x07E, 0x082, 0x085, 0x088, 0x08B,
    0x08E, 0x091, 0x094, 0x098, 0x09B, 0x09E, 0x0A1, 0x0A4,
    0x0A8, 0x0AB, 0x0AE, 0x0B1, 0x0B5, 0x0B8, 0x0BB, 0x0BE,
    0x0C2, 0x0C5, 0x0C8, 0x0CC, 0x0CF, 0x0D2, 0x0D6, 0x0D9,
    0x0DC, 0x0E0, 0x0E3, 0x0E7, 0x0EA, 0x0ED, 0x0F1, 0x0F4,
    0x0F8, 0x0FB, 0x0FF, 0x102, 0x106, 0x109, 0x10C, 0x110,
    0x114, 0x117, 0x11B, 0x11E, 0x122, 0x125, 0x129, 0x12C,
    0x130, 0x134, 0x137, 0x13B, 0x13E, 0x142, 0x146, 0x149,
    0x14D, 0x151, 0x154, 0x158, 0x15C, 0x160, 0x163, 0x167,
    0x16B, 0x16F, 0x172, 0x176, 0x17A, 0x17E, 0x181, 0x185,
    0x189, 0x18D, 0x191, 0x195, 0x199, 0x19C, 0x1A0, 0x1A4,
    0x1A8, 0x1AC, 0x1B0, 0x1B4, 0x1B8, 0x1BC, 0x1C0, 0x1C4,
    0x1C8, 0x1CC, 0x1D0, 0x1D4, 0x1D8, 0x1DC, 0x1E0, 0x1E4,
    0x1E8, 0x1EC, 0x1F0, 0x1F5, 0x1F9, 0x1FD, 0x201, 0x205,
    0x209, 0x20E, 0x212, 0x216, 0x21A, 0x21E, 0x223, 0x227,
    0x22B, 0x230, 0x234, 0x238, 0x23C, 0x241, 0x245, 0x249,
    0x24E, 0x252, 0x257, 0x25B, 0x25F, 0x264, 0x268, 0x26D,
    0x271, 0x276, 0x27A, 0x27F, 0x283, 0x288, 0x28C, 0x291,
    0x295, 0x29A, 0x29E, 0x2A3, 0x2A8, 0x2AC, 0x2B1, 0x2B5,
    0x2BA, 0x2BF, 0x2C4, 0x2C8, 0x2CD, 0x2D2, 0x2D6, 0x2DB,
    0x2E0, 0x2E5, 0x2E9, 0x2EE, 0x2F3, 0x2F8, 0x2FD, 0x302,
    0x306, 0x30B, 0x310, 0x315, 0x31A, 0x31F, 0x324, 0x329,
    0x32E, 0x333, 0x338, 0x33D, 0x342, 0x347, 0x34C, 0x351,
    0x356, 0x35B, 0x360, 0x365, 0x36A, 0x370, 0x375, 0x37A,
    0x37F, 0x384, 0x38A, 0x38F, 0x394, 0x399, 0x39F, 0x3A4,
    0x3A9, 0x3AE, 0x3B4, 0x3B9, 0x3BF, 0x3C4, 0x3C9, 0x3CF,
    0x3D4, 0x3DA, 0x3DF, 0x3E4, 0x3EA, 0x3EF, 0x3F5, 0x3FA,
};

static const uint16_t opalLogSinTable[0x100] =
{
    2137, 1731, 1543, 1419, 1326, 1252, 1190, 1137, 1091, 1050, 1013,  979,  949,  920,  894,  869,
     846,  825,  804,  785,  767,  749,  732,  717,  701,  687,  672,  659,  646,  633,  621,  609,
     598,  587,  576,  566,  556,  546,  536,  527,  518,  509,  501,  492,  484,  476,  468,  461,
     453,  446,  439,  432,  425,  418,  411,  405,  399,  392,  386,  380,  375,  369,  363,  358,
     352,  347,  341,  336,  331,  326,  321,  316,  311,  307,  302,  297,  293,  289,  284,  280,
     276,  271,  267,  263,  259,  255,  251,  248,  244,  240,  236,  233,  229,  226,  222,  219,
     215,  212,  209,  205,  202,  199,  196,  193,  190,  187,  184,  181,  178,  175,  172,  169,
     167,  164,  161,  159,  156,  153,  151,  148,  146,  143,  141,  138,  136,  134,  131,  129,
     127,  125,  122,  120,  118,  116,  114,  112,  110,  108,  106,  104,  102,  100,   98,   96,
      94,   92,   91,   89,   87,   85,   83,   82,   80,   78,   77,   75,   74,   72,   70,   69,
      67,   66,   64,   63,   62,   60,   59,   57,   56,   55,   53,   52,   51,   49,   48,   47,
      46,   45,   43,   42,   41,   40,   39,   38,   37,   36,   35,   34,   33,   32,   31,   30,
      29,   28,   27,   26,   25,   24,   23,   23,   22,   21,   20,   20,   19,   18,   17,   17,
      16,   15,   15,   14,   13,   13,   12,   12,   11,   10,   10,    9,    9,    8,    8,    7,
       7,    7,    6,    6,    5,    5,    5,    4,    4,    4,    3,    3,    3,    2,    2,    2,
       2,    1,    1,    1,    1,    1,    1,    1,    0,    0,    0,    0,    0,    0,    0,    0,
};

static const uint8_t opalOperatorOwner[OPAL_OPERATOR_COUNT] =
{
     0,   1,  2,  0,  1,  2,  3,  4,  5,  3,  4,  5,
     6,   7,  8,  6,  7,  8,  9, 10, 11,  9, 10, 11,
     12, 13, 14, 12, 13, 14, 15, 16, 17, 15, 16, 17,
};

/* Low nibbles 9 and 10 alias channels 7 and 8. */
static const uint8_t opalChannelByAddress[16] =
{
    0, 1, 2, 3, 4, 5, 6, 7, 8, 7, 8, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE,
};

/* C0h low nibbles 12 to 14 alias feedback on channels 3 to 5. */
static const uint8_t opalFeedbackByAddress[16] =
{
    OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE,
    OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, OPAL_CH_NONE, 3, 4, 5, OPAL_CH_NONE,
};

static const uint8_t opalRhythmKeyBit[6] = { 4, 0, 2, 4, 3, 1 };

static const OpalVibratoStep opalVibratoSteps[8] =
{
    {0, false}, {1, false}, {2, false}, {1, false},
    {0, false}, {1,  true}, {2,  true}, {1,  true},
};

static const OpalAlgorithm opalAlgorithms[OPAL_ALGORITHM_COUNT] =
{
    {2, 0x2, 0x2, 1,  true},
    {2, 0x0, 0x3, 1,  true},
    {4, 0xE, 0x8, 1,  true},
    {4, 0xA, 0xA, 1,  true},
    {4, 0xC, 0x9, 1,  true},
    {4, 0x4, 0xD, 1,  true},
    {2, 0x2, 0x2, 2,  true},
    {2, 0x0, 0x2, 2,  true},
    {2, 0x0, 0x3, 2, false},
    {4, 0x6, 0xC, 1,  true},
};
// clang-format on

static int16_t opalSaturate(int32_t sum)
{
    return (int16_t)(sum > INT16_MAX ? INT16_MAX : (sum < INT16_MIN ? INT16_MIN : sum));
}

static int16_t opalInterpolate(int16_t last, int16_t curr, int32_t fract)
{
    return (int16_t)(last + (int32_t)(((int64_t)fract * (curr - last)) / 65536));
}

static void opalTickTimer(Opal* self, int t)
{
    if (!(self->timerControl & (1u << t)))
    {
        return;
    }
    if (++self->timerCount[t] > 0xFF)
    {
        const uint8_t flag = (uint8_t)(0x40 >> t);
        self->timerCount[t] = self->timer[t];
        if (!(self->timerControl & flag))
        {
            self->status |= (uint8_t)(flag | 0x80u);
        }
    }
}

static int32_t opalFloorShift(int32_t value, unsigned int bits)
{
    if (value >= 0)
    {
        return value >> bits;
    }
    return ~(~value >> bits);
}

static bool opalChannelIsPairTail(unsigned int ch)
{
    return (ch % OPAL_CHANNELS_PER_BANK) / OPAL_PAIRS_PER_BANK == 1u;
}

static unsigned int opalChannelPairBit(unsigned int ch)
{
    return (ch / OPAL_CHANNELS_PER_BANK) * OPAL_PAIRS_PER_BANK + ch % OPAL_PAIRS_PER_BANK;
}

static bool opalChannelIsPaired(const Opal* self, unsigned int ch)
{
    if (ch % OPAL_CHANNELS_PER_BANK >= 2u * OPAL_PAIRS_PER_BANK)
    {
        return false;
    }
    return ((self->pairEnable >> opalChannelPairBit(ch)) & 1u) != 0;
}

static bool opalChannelBorrowsPitch(const Opal* self, unsigned int ch)
{
    return opalChannelIsPairTail(ch) && opalChannelIsPaired(self, ch);
}

static const OpalChannel* opalOperatorPitchChannel(const Opal* self, unsigned int slot)
{
    const unsigned int ch = opalOperatorOwner[slot];
    const OpalChannel* const owner = &self->chan[ch];

    if (opalChannelBorrowsPitch(self, ch))
    {
        return &self->chan[owner->pairIndex];
    }
    return owner;
}

static bool opalChannelIsRhythm(const Opal* self, unsigned int ch)
{
    return self->rhythmMode && ch >= OPAL_BASS_DRUM_CHANNEL && ch < OPAL_CHANNELS_PER_BANK;
}

static unsigned int opalPairPickAlgorithm(const OpalChannel* lead, const OpalChannel* tail)
{
    if (lead->connection)
    {
        return tail->connection ? OPAL_ALGORITHM_SOLO_PAIR : OPAL_ALGORITHM_SOLO_CHAIN;
    }
    if (tail->pairConnection)
    {
        return OPAL_ALGORITHM_TWO_PAIRS;
    }
    return tail->connection ? OPAL_ALGORITHM_CHAIN_SOLO : OPAL_ALGORITHM_CHAIN;
}

static unsigned int opalChannelPickAlgorithm(const Opal* self, unsigned int ch)
{
    const OpalChannel* const chan = &self->chan[ch];

    if (opalChannelIsRhythm(self, ch))
    {
        if (ch != OPAL_BASS_DRUM_CHANNEL)
        {
            return OPAL_ALGORITHM_PERCUSSION;
        }
        return chan->connection ? OPAL_ALGORITHM_KICK_DIRECT : OPAL_ALGORITHM_KICK_FM;
    }
    if (opalChannelIsPaired(self, ch))
    {
        const OpalChannel* const partner = &self->chan[chan->pairIndex];
        const OpalChannel* const lead = opalChannelIsPairTail(ch) ? partner : chan;
        const OpalChannel* const tail = opalChannelIsPairTail(ch) ? chan : partner;
        return opalPairPickAlgorithm(lead, tail);
    }
    return chan->connection ? OPAL_ALGORITHM_ADDITIVE : OPAL_ALGORITHM_FM;
}

static const OpalAlgorithm* opalChannelAlgorithm(const OpalChannel* chan)
{
    return &opalAlgorithms[chan->algorithm];
}

static bool opalChannelSpansPair(const OpalChannel* chan)
{
    return opalChannelAlgorithm(chan)->operatorCount == 4u;
}

static bool opalChannelCarriesVoice(const OpalChannel* chan, unsigned int ch)
{
    return !opalChannelSpansPair(chan) || opalChannelIsPairTail(ch);
}

static unsigned int opalChannelVoiceBase(const Opal* self, unsigned int ch)
{
    const OpalChannel* const chan = &self->chan[ch];
    if (opalChannelSpansPair(chan) && opalChannelIsPairTail(ch))
    {
        return self->chan[chan->pairIndex].opSlot[0];
    }
    return chan->opSlot[0];
}

static bool opalAlgorithmFeedsBack(const OpalAlgorithm* algorithm, unsigned int position)
{
    return position == 0 && algorithm->selfFeedback;
}

static bool opalAlgorithmChains(const OpalAlgorithm* algorithm, unsigned int position)
{
    return ((algorithm->chainMask >> position) & 1u) != 0;
}

static bool opalAlgorithmHears(const OpalAlgorithm* algorithm, unsigned int position)
{
    return ((algorithm->carrierMask >> position) & 1u) != 0;
}

static unsigned int opalOperatorVoicePosition(const Opal* self, unsigned int slot)
{
    const unsigned int ch = opalOperatorOwner[slot];
    const OpalChannel* const owner = &self->chan[ch];
    unsigned int position = slot == owner->opSlot[0] ? 0u : 1u;

    if (opalChannelSpansPair(owner) && opalChannelIsPairTail(ch))
    {
        position += 2u;
    }
    return position;
}

static int opalChannelRoleView(const Opal* self, unsigned int ch)
{
    if (opalChannelIsRhythm(self, ch))
    {
        return OPAL_CHANNEL_TYPE_DRUM;
    }
    if (!opalChannelIsPaired(self, ch))
    {
        return OPAL_CHANNEL_TYPE_2OP;
    }
    return opalChannelIsPairTail(ch) ? OPAL_CHANNEL_TYPE_4OP2 : OPAL_CHANNEL_TYPE_4OP;
}

static void opalPublishRouting(Opal* self)
{
    for (unsigned int slot = 0; slot < OPAL_OPERATOR_COUNT; slot++)
    {
        const OpalAlgorithm* const algorithm = opalChannelAlgorithm(&self->chan[opalOperatorOwner[slot]]);
        const unsigned int position = opalOperatorVoicePosition(self, slot);
        uint8_t source = OPAL_OP_NONE;

        if (opalAlgorithmFeedsBack(algorithm, position))
        {
            source = OPAL_MOD_OWN_FB;
        }
        else if (opalAlgorithmChains(algorithm, position))
        {
            source = (uint8_t)(slot - OPAL_VOICE_STRIDE);
        }
        self->op[slot].modSource = source;
    }

    for (unsigned int ch = 0; ch < OPAL_CHANNEL_COUNT; ch++)
    {
        OpalChannel* const chan = &self->chan[ch];
        const OpalAlgorithm* const algorithm = opalChannelAlgorithm(chan);
        const unsigned int base = opalChannelVoiceBase(self, ch);
        unsigned int entry = 0;

        chan->chanType = opalChannelRoleView(self, ch);
        memset(chan->outSource, OPAL_OP_NONE, sizeof(chan->outSource));
        if (!opalChannelCarriesVoice(chan, ch))
        {
            continue;
        }
        for (unsigned int position = 0; position < algorithm->operatorCount; position++)
        {
            if (!opalAlgorithmHears(algorithm, position))
            {
                continue;
            }
            for (unsigned int copy = 0; copy < algorithm->gain; copy++)
            {
                chan->outSource[entry++] = (uint8_t)(base + OPAL_VOICE_STRIDE * position);
            }
        }
    }
}

static void opalRefreshRouting(Opal* self)
{
    for (unsigned int ch = 0; ch < OPAL_CHANNEL_COUNT; ch++)
    {
        self->chan[ch].algorithm = (uint8_t)opalChannelPickAlgorithm(self, ch);
    }
    opalPublishRouting(self);
}

static void opalRefreshKeys(Opal* self)
{
    for (unsigned int slot = 0; slot < OPAL_OPERATOR_COUNT; slot++)
    {
        OpalOperator* const op = &self->op[slot];
        op->key = (uint8_t)((op->key & 2u) | opalOperatorPitchChannel(self, slot)->keyOn);
    }
}

static void opalChannelWriteFrequency(Opal* self, unsigned int ch, bool high, uint8_t val)
{
    OpalChannel* const chan = &self->chan[ch];

    if (!high)
    {
        chan->fNumber = (uint16_t)((chan->fNumber & 0x300u) | val);
        return;
    }
    chan->fNumber = (uint16_t)((chan->fNumber & 0xFFu) | ((val & 3u) << 8));
    chan->block = (uint8_t)((val >> 2) & 7u);
    chan->keyOn = (uint8_t)((val >> 5) & 1u);
    opalRefreshKeys(self);
}

static void opalChannelWriteFeedback(Opal* self, unsigned int ch, uint8_t val)
{
    OpalChannel* const chan = &self->chan[ch];
    chan->feedback = (uint8_t)((val >> 1) & 7u);
    chan->pairConnection = (uint8_t)(val & 1u);
    opalRefreshRouting(self);
}

static void opalChannelWriteConnection(Opal* self, unsigned int ch, uint8_t val)
{
    OpalChannel* const chan = &self->chan[ch];
    const unsigned int sides = self->newMode ? (val >> 4) & OPAL_OUTPUT_BOTH_SIDES : OPAL_OUTPUT_BOTH_SIDES;
    chan->outputEnable = (uint8_t)sides;
    chan->connection = (uint8_t)(val & 1u);
    opalChannelWriteFeedback(self, ch, val);
}

static void opalWritePairing(Opal* self, uint8_t val)
{
    self->pairEnable = (uint8_t)(val & OPAL_PAIR_ENABLE_MASK);
    opalRefreshKeys(self);
    opalRefreshRouting(self);
}

static void opalOperatorWrite(const Opal* self, OpalOperator* op, unsigned int group, uint8_t val)
{
    switch (group)
    {
        case 0x20:
        {
            op->tremolo = (uint8_t)(val >> 7);
            op->vibrato = (uint8_t)((val >> 6) & 1u);
            op->sustainHold = (uint8_t)((val >> 5) & 1u);
            op->keyScaleRate = (uint8_t)((val >> 4) & 1u);
            op->multiple = (uint8_t)(val & 15u);
            break;
        }
        case 0x40:
        {
            op->keyScaleLevel = (uint8_t)(val >> 6);
            op->totalLevel = (uint8_t)(val & 63u);
            break;
        }
        case 0x60:
        {
            op->attackRate = (uint8_t)(val >> 4);
            op->decayRate = (uint8_t)(val & 15u);
            break;
        }
        case 0x80:
        {
            op->sustainLevel = (uint8_t)(val >> 4);
            op->releaseRate = (uint8_t)(val & 15u);
            break;
        }
        default:
        {
            op->waveform = (uint8_t)(val & (self->newMode ? OPAL_WAVEFORM_MASK_NEW : OPAL_WAVEFORM_MASK_OPL2));
            break;
        }
    }
}

static void opalRefreshTremolo(Opal* self)
{
    const unsigned int position = self->tremoloPosition;
    const unsigned int triangle = position < OPAL_TREMOLO_PEAK ? position : OPAL_TREMOLO_STEPS - position;
    self->tremoloLevel = (uint8_t)(triangle >> (self->tremoloDepth ? 2 : 4));
}

static void opalWriteRhythm(Opal* self, uint8_t val)
{
    self->tremoloDepth = (uint8_t)(val >> 7);
    self->vibratoDepth = (uint8_t)((val >> 6) & 1u);
    self->rhythmMode = (uint8_t)((val >> 5) & 1u);
    opalRefreshTremolo(self);

    for (unsigned int i = 0; i < 6; i++)
    {
        OpalOperator* const op = &self->op[OPAL_RHYTHM_FIRST_SLOT + i];
        const unsigned int key = self->rhythmMode ? (val >> opalRhythmKeyBit[i]) & 1u : 0u;
        op->key = (uint8_t)((op->key & 1u) | (key << 1));
    }
    opalRefreshRouting(self);
}

static void opalWriteTimerControl(Opal* self, uint8_t val)
{
    if (val & 0x80u)
    {
        self->status = 0;
        return;
    }

    const unsigned int started = (unsigned int)val & ~(unsigned int)self->timerControl;
    if (started & 1u)
    {
        self->timerCount[0] = self->timer[0];
    }
    if (started & 2u)
    {
        self->timerCount[1] = self->timer[1];
    }
    self->timerControl = val;
    self->status = (uint8_t)(self->status & ~(val & 0x60u));
    if ((self->status & 0x60u) == 0)
    {
        self->status = 0;
    }
}

static void opalWriteControl(Opal* self, unsigned int reg, uint8_t val)
{
    switch (reg)
    {
        case 0x001:
        {
            self->waveSelectEnable = (uint8_t)((val >> 5) & 1u);
            break;
        }
        case 0x002:
        {
            self->timer[0] = val;
            break;
        }
        case 0x003:
        {
            self->timer[1] = val;
            break;
        }
        case 0x004:
        {
            opalWriteTimerControl(self, val);
            break;
        }
        case 0x008:
        {
            self->noteSelect = (uint8_t)((val >> 6) & 1u);
            self->compositeSine = (uint8_t)(val >> 7);
            break;
        }
        case OPAL_FOUR_OP_REGISTER:
        {
            opalWritePairing(self, val);
            break;
        }
        case OPAL_NEW_REGISTER:
        {
            self->newMode = (uint8_t)(val & 1u);
            break;
        }
        default:
        {
            break;
        }
    }
}

static void opalStoreRegister(Opal* self, unsigned int reg, uint8_t val)
{
    const unsigned int bank = reg >> 8;
    const unsigned int addr = reg & 0xFFu;

    if (addr < 0x20u)
    {
        return;
    }
    if (addr < 0xA0u || addr >= 0xE0u)
    {
        const unsigned int row = (addr & 0x1Fu) >> 3;
        const unsigned int column = addr & 7u;
        if (row < 3 && column < 6)
        {
            OpalOperator* const op = &self->op[bank * OPAL_OPERATORS_PER_BANK + row * 6 + column];
            opalOperatorWrite(self, op, addr & 0xE0u, val);
        }
    }
    else if (addr < 0xD0u && opalChannelByAddress[addr & 0x0Fu] != OPAL_CH_NONE)
    {
        const unsigned int ch = bank * OPAL_CHANNELS_PER_BANK + opalChannelByAddress[addr & 0x0Fu];
        const unsigned int group = addr & 0xF0u;
        if (group == 0xC0u)
        {
            opalChannelWriteConnection(self, ch, val);
        }
        else
        {
            opalChannelWriteFrequency(self, ch, group == 0xB0u, val);
        }
    }
    else if ((addr & 0xF0u) == 0xC0u && opalFeedbackByAddress[addr & 0x0Fu] != OPAL_CH_NONE)
    {
        opalChannelWriteFeedback(self, opalFeedbackByAddress[addr & 0x0Fu], val);
    }
}

static void opalWrite(Opal* self, uint16_t regNum, uint8_t val)
{
    unsigned int reg = regNum & 0x1FFu;
    if (!self->newMode && reg != OPAL_NEW_REGISTER)
    {
        reg &= 0xFFu;
    }

    if ((reg & 0xFFu) < 0x20u)
    {
        opalWriteControl(self, reg, val);
        opalStoreRegister(self, self->latchedRegister, self->latchedValue);
        return;
    }

    self->latchedRegister = (uint16_t)reg;
    self->latchedValue = val;
    if (reg == OPAL_RHYTHM_REGISTER)
    {
        opalWriteRhythm(self, val);
    }
    opalStoreRegister(self, reg, val);
}

static void opalApplyQueuedWrite(Opal* self)
{
    const OpalQueuedWrite entry = self->queue[self->queueHead];
    self->queueHead = (uint16_t)((self->queueHead + 1u) % OPAL_WRITEBUF_SIZE);
    self->queueCount = (uint16_t)(self->queueCount - 1u);
    opalWrite(self, entry.regNum, entry.value);
}

static unsigned int opalChannelKeyScaleNumber(const Opal* self, const OpalChannel* chan)
{
    const unsigned int noteBit = ((unsigned int)chan->fNumber >> (self->noteSelect ? 8 : 9)) & 1u;
    return 2u * chan->block + noteBit;
}

static unsigned int opalChannelKeyScaleAttenuation(const OpalChannel* chan)
{
    const int attenuation = 4 * opalKslRom[chan->fNumber >> 6] - 32 * (8 - chan->block);
    return attenuation > 0 ? (unsigned int)attenuation : 0u;
}

static unsigned int opalOperatorKeyScaleLevel(const OpalOperator* op, const OpalChannel* pitch)
{
    const unsigned int full = opalChannelKeyScaleAttenuation(pitch);

    switch (op->keyScaleLevel)
    {
        case 1:
        {
            return full / 2u;
        }
        case 2:
        {
            return full / 4u;
        }
        case 3:
        {
            return full;
        }
        default:
        {
            return 0;
        }
    }
}

static OpalEnvelopeTime opalEnvelopeTime(const Opal* self)
{
    OpalEnvelopeTime time;
    const uint64_t pairs = self->chipSamples >> 1;

    time.odd = (self->chipSamples & 1u) != 0;
    time.count = pairs < 2u ? 0u : (pairs - 2u) % OPAL_ENVELOPE_PERIOD + 1u;
    return time;
}

static bool opalEnvelopeSlowStepDue(uint64_t count, unsigned int group, unsigned int fraction)
{
    const uint64_t period = UINT64_C(1) << (OPAL_RATE_FAST / 4u - group);

    if (count % period == period / 2u)
    {
        return true;
    }
    if ((fraction & 2u) && count % (2u * period) == period)
    {
        return true;
    }
    return (fraction & 1u) && count % (4u * period) == 2u * period;
}

static unsigned int opalOperatorEnvelopeSpeed(unsigned int registerRate, unsigned int actualRate, OpalEnvelopeTime time)
{
    const unsigned int fraction = actualRate & 3u;

    if (registerRate == 0)
    {
        return 0;
    }
    if (actualRate >= OPAL_RATE_INSTANT)
    {
        return 4;
    }
    if (actualRate >= OPAL_RATE_FAST)
    {
        const unsigned int pairPosition = (unsigned int)(time.count & 3u);
        const unsigned int spread = ((pairPosition & 1u) << 1) | (pairPosition >> 1);
        const unsigned int pairUnits = (spread < fraction ? 2u : 1u) << ((actualRate - OPAL_RATE_FAST) >> 2);
        return (pairUnits >> 1) | (time.odd ? pairUnits & 1u : 0u);
    }
    if (time.odd && opalEnvelopeSlowStepDue(time.count, actualRate >> 2, fraction))
    {
        return 1;
    }
    return 0;
}

static bool opalOperatorEnvelope(OpalOperator* op, unsigned int keyScale, OpalEnvelopeTime time)
{
    const bool keyActive = op->key != 0;
    int stage = op->envelopeStage;
    const bool keyOn = keyActive && stage == OPAL_ENVELOPE_STAGE_RELEASE;
    unsigned int level = op->envelope;
    unsigned int rate = op->releaseRate;

    if (keyOn || stage == OPAL_ENVELOPE_STAGE_ATTACK)
    {
        rate = op->attackRate;
    }
    else if (stage == OPAL_ENVELOPE_STAGE_DECAY)
    {
        rate = op->decayRate;
    }
    else if (stage == OPAL_ENVELOPE_STAGE_SUSTAIN && op->sustainHold)
    {
        rate = 0;
    }

    const unsigned int rateOffset = op->keyScaleRate ? keyScale : keyScale >> 2;
    const unsigned int actualRate = 4u * rate + rateOffset;
    const bool instant = actualRate >= OPAL_RATE_INSTANT;
    const unsigned int speed = opalOperatorEnvelopeSpeed(rate, actualRate, time);
    const unsigned int sustainBand = op->sustainLevel == 15 ? 31u : op->sustainLevel;
    const bool offZone = level >= OPAL_ENVELOPE_OFF_ZONE;

    if (keyOn)
    {
        if (instant)
        {
            level = 0;
        }
        stage = OPAL_ENVELOPE_STAGE_ATTACK;
    }
    else if (stage == OPAL_ENVELOPE_STAGE_ATTACK)
    {
        if (level == 0)
        {
            stage = OPAL_ENVELOPE_STAGE_DECAY;
        }
        else if (keyActive && !instant)
        {
            level -= (speed * (level + 1u) + 7u) >> 3;
        }
    }
    else if (stage == OPAL_ENVELOPE_STAGE_DECAY && (level >> 4) == sustainBand)
    {
        if (offZone)
        {
            level = OPAL_ENVELOPE_SILENT;
        }
        stage = OPAL_ENVELOPE_STAGE_SUSTAIN;
    }
    else if (offZone)
    {
        level = OPAL_ENVELOPE_SILENT;
    }
    else
    {
        level += speed;
    }

    if (!keyActive)
    {
        stage = OPAL_ENVELOPE_STAGE_RELEASE;
    }

    op->envelope = (uint16_t)level;
    op->envelopeStage = stage;
    return keyOn;
}

static uint32_t opalOperatorIncrement(const Opal* self, const OpalOperator* op, const OpalChannel* pitch)
{
    int fNumber = pitch->fNumber;

    if (op->vibrato)
    {
        const int fNumberHigh = fNumber >> 7;
        const int depthShift = self->vibratoDepth ? 0 : 1;
        const unsigned int position = ((unsigned int)self->sampleCounter >> 10) & 7u;
        const OpalVibratoStep* const step = &opalVibratoSteps[position];
        const int magnitude = ((fNumberHigh * (int)step->halves) >> 1) >> depthShift;
        fNumber += step->negative ? -magnitude : magnitude;
    }

    const uint32_t base = ((uint32_t)fNumber << pitch->block) >> 1;
    return (base * opalMulTimes2[op->multiple]) >> 1;
}

static unsigned int opalCymbalBit(const Opal* self)
{
    const unsigned int hat = self->hiHatPhase;
    const unsigned int cymbal = self->cymbalPhase;
    return (((hat >> 2) ^ (hat >> 7)) | ((hat >> 3) ^ (cymbal >> 5)) | ((cymbal >> 3) ^ (cymbal >> 5))) & 1u;
}

static unsigned int opalRhythmPhase(Opal* self, unsigned int slot, unsigned int phase, unsigned int noiseBit)
{
    if (slot == OPAL_HI_HAT_SLOT)
    {
        const unsigned int cymbalBit = opalCymbalBit(self);
        return (cymbalBit << 9) | ((cymbalBit ^ noiseBit) ? OPAL_HI_HAT_PHASE_NOISY : OPAL_HI_HAT_PHASE_QUIET);
    }
    if (slot == OPAL_SNARE_SLOT)
    {
        const unsigned int hatBit = ((unsigned int)self->hiHatPhase >> 8) & 1u;
        return (hatBit << 9) | ((hatBit ^ noiseBit) << 8);
    }
    if (slot == OPAL_CYMBAL_SLOT)
    {
        self->cymbalPhase = (uint16_t)phase;
        return (opalCymbalBit(self) << 9) | OPAL_CYMBAL_PHASE;
    }
    return phase;
}

static uint16_t opalSineAttenuation(unsigned int phase)
{
    const unsigned int quarterPosition = phase & 0xFFu;
    return opalLogSinTable[(phase & 0x100u) ? 0xFFu - quarterPosition : quarterPosition];
}

static OpalWave opalOperatorWave(unsigned int phase, unsigned int waveform)
{
    const bool secondHalf = (phase & 0x200u) != 0;
    const bool secondQuarter = (phase & 0x100u) != 0;
    const unsigned int halfPosition = phase & 0x1FFu;
    const unsigned int quarterPosition = phase & 0xFFu;
    const uint16_t sine = opalSineAttenuation(phase);
    const uint16_t fastSine = opalSineAttenuation(2u * phase);
    OpalWave wave = {0, false, false};

    switch (waveform)
    {
        case 0:
        {
            wave.attenuation = sine;
            wave.negative = secondHalf;
            break;
        }
        case 1:
        {
            wave.attenuation = sine;
            wave.silent = secondHalf;
            break;
        }
        case 2:
        {
            wave.attenuation = sine;
            break;
        }
        case 3:
        {
            wave.attenuation = opalLogSinTable[quarterPosition];
            wave.silent = secondQuarter;
            break;
        }
        case 4:
        {
            wave.attenuation = fastSine;
            wave.negative = !secondHalf && secondQuarter;
            wave.silent = secondHalf;
            break;
        }
        case 5:
        {
            wave.attenuation = fastSine;
            wave.silent = secondHalf;
            break;
        }
        case 6:
        {
            wave.negative = secondHalf;
            break;
        }
        default:
        {
            wave.attenuation = (uint16_t)(8u * (secondHalf ? 0x1FFu - halfPosition : halfPosition));
            wave.negative = secondHalf;
            break;
        }
    }
    return wave;
}

static int16_t opalOperatorOutput(OpalWave wave, unsigned int attenuation)
{
    if (wave.silent)
    {
        return 0;
    }

    const unsigned int level = wave.attenuation + 8u * attenuation;
    int magnitude = 0;
    if (level < OPAL_AUDIBLE_LEVEL_LIMIT)
    {
        const unsigned int mantissa = OPAL_EXPONENT_IMPLICIT_ONE + opalExponentRom[0xFFu - (level & 0xFFu)];
        magnitude = (int)((2u * mantissa) >> (level >> 8));
    }
    return (int16_t)(wave.negative ? -magnitude - 1 : magnitude);
}

static unsigned int opalOperatorBankChannel(unsigned int slot)
{
    return opalOperatorOwner[slot] % OPAL_CHANNELS_PER_BANK;
}

static int32_t opalOperatorModulation(const Opal* self, unsigned int slot)
{
    const OpalChannel* const owner = &self->chan[opalOperatorOwner[slot]];
    const OpalAlgorithm* const algorithm = opalChannelAlgorithm(owner);
    const unsigned int position = opalOperatorVoicePosition(self, slot);

    if (opalAlgorithmFeedsBack(algorithm, position))
    {
        const int16_t* const history = self->feedbackHistory[opalOperatorBankChannel(slot)];
        if (owner->feedback == 0)
        {
            return 0;
        }
        return opalFloorShift((int32_t)history[OPAL_FEEDBACK_NEAR_TAP] + history[OPAL_FEEDBACK_FAR_TAP], 9u - owner->feedback);
    }
    if (opalAlgorithmChains(algorithm, position))
    {
        return self->op[slot - OPAL_VOICE_STRIDE].out;
    }
    return 0;
}

static bool opalOperatorFeedsHistory(const Opal* self, unsigned int slot)
{
    const bool leadsChannel = slot == self->chan[opalOperatorOwner[slot]].opSlot[0];
    const bool unrecordedDrum = self->rhythmMode && (slot == OPAL_HI_HAT_SLOT || slot == OPAL_TOM_SLOT);
    return leadsChannel && !unrecordedDrum;
}

static void opalOperatorRecordFeedback(Opal* self, unsigned int slot)
{
    int16_t* const history = self->feedbackHistory[opalOperatorBankChannel(slot)];
    memmove(history + 1, history, (OPAL_FEEDBACK_DEPTH - 1) * sizeof(history[0]));
    history[0] = self->op[slot].out;
}

static void opalOperatorTurn(Opal* self, unsigned int slot, OpalEnvelopeTime time)
{
    OpalOperator* const op = &self->op[slot];
    const OpalChannel* const pitch = opalOperatorPitchChannel(self, slot);

    unsigned int attenuation = op->envelope + 4u * op->totalLevel + opalOperatorKeyScaleLevel(op, pitch);
    if (op->tremolo)
    {
        attenuation += self->tremoloLevel;
    }
    op->egOut = (uint16_t)attenuation;

    const bool restart = opalOperatorEnvelope(op, opalChannelKeyScaleNumber(self, pitch), time);

    unsigned int phase = (op->phase >> 9) & 0xFFFFu;
    const uint32_t increment = opalOperatorIncrement(self, op, pitch);
    op->phase = restart ? increment : op->phase + increment;

    const unsigned int noiseBit = self->noise & 1u;
    if (slot % OPAL_SLOTS_PER_NOISE_STEP == OPAL_SLOTS_PER_NOISE_STEP - 1u)
    {
        self->noise = (self->noise >> 1) | (((self->noise ^ (self->noise >> 14)) & 1u) << 22);
    }

    if (slot == OPAL_HI_HAT_SLOT)
    {
        self->hiHatPhase = (uint16_t)phase;
    }
    if (self->rhythmMode)
    {
        phase = opalRhythmPhase(self, slot, phase, noiseBit);
    }

    const int32_t modulation = opalOperatorModulation(self, slot);
    const unsigned int finalPhase = (unsigned int)((int32_t)phase + modulation) & 0x3FFu;

    op->out = opalOperatorOutput(opalOperatorWave(finalPhase, op->waveform), attenuation);
    if (opalOperatorFeedsHistory(self, slot))
    {
        opalOperatorRecordFeedback(self, slot);
    }
}

static int32_t opalChannelOutput(const Opal* self, unsigned int ch)
{
    const OpalChannel* const chan = &self->chan[ch];
    const OpalAlgorithm* const algorithm = opalChannelAlgorithm(chan);
    int32_t sum = 0;

    for (unsigned int i = 0; i < OPAL_OPERATORS_PER_CHANNEL; i++)
    {
        const unsigned int slot = chan->opSlot[i];
        if (opalAlgorithmHears(algorithm, opalOperatorVoicePosition(self, slot)))
        {
            sum += self->op[slot].out;
        }
    }
    return sum * algorithm->gain;
}

static int32_t opalMix(const Opal* self, unsigned int side)
{
    int32_t sum = 0;

    for (unsigned int ch = 0; ch < OPAL_CHANNEL_COUNT; ch++)
    {
        const OpalChannel* const chan = &self->chan[ch];
        if (!((chan->outputEnable >> side) & 1u))
        {
            continue;
        }

        const int32_t gain = side ? chan->rightPan : chan->leftPan;
        sum += opalFloorShift(opalChannelOutput(self, ch) * gain, 8);
    }
    return sum;
}

static void opalCloseSample(Opal* self)
{
    self->sampleCounter = (uint16_t)(self->sampleCounter + 1u);
    if ((self->sampleCounter & 63u) == 0)
    {
        self->tremoloPosition = (uint8_t)((self->tremoloPosition + 1u) % OPAL_TREMOLO_STEPS);
    }
    opalRefreshTremolo(self);

    if ((self->sampleCounter & 3u) == 0)
    {
        opalTickTimer(self, 0);
    }
    if ((self->sampleCounter & 15u) == 0)
    {
        opalTickTimer(self, 1);
    }

    while (self->queueCount > 0 && self->nextDue <= self->chipSamples)
    {
        opalApplyQueuedWrite(self);
        self->nextDue += OPAL_WRITEBUF_DELAY;
    }
    self->chipSamples++;
}

static void opalOutput(Opal* self, int16_t* left, int16_t* right)
{
    const OpalEnvelopeTime time = opalEnvelopeTime(self);
    int32_t leftSum = 0;
    int32_t rightSum = 0;

    for (unsigned int slot = 0; slot < OPAL_OPERATOR_COUNT; slot++)
    {
        opalOperatorTurn(self, slot, time);
        if (slot == OPAL_RIGHT_SUM_SLOT)
        {
            rightSum = opalMix(self, 1);
        }
        else if (slot == OPAL_LEFT_SUM_SLOT)
        {
            leftSum = opalMix(self, 0);
        }
    }

    *left = opalSaturate(self->pendingLeft);
    *right = opalSaturate(rightSum);
    self->pendingLeft = leftSum;
    opalCloseSample(self);
}

void opalSample(Opal* self, int16_t* left, int16_t* right)
{
    while (self->sampleAccum >= self->sampleRate)
    {
        self->lastOutput[0] = self->currOutput[0];
        self->lastOutput[1] = self->currOutput[1];
        opalOutput(self, &self->currOutput[0], &self->currOutput[1]);
        self->sampleAccum -= self->sampleRate;
    }

    const int32_t fract = (int32_t)(((int64_t)self->sampleAccum * 65536 + self->sampleRate / 2) / self->sampleRate);
    *left = opalInterpolate(self->lastOutput[0], self->currOutput[0], fract);
    *right = opalInterpolate(self->lastOutput[1], self->currOutput[1], fract);

    self->sampleAccum += OPAL_OPL3_SAMPLE_RATE;
}

void opalSetSampleRate(Opal* self, int sampleRate)
{
    if (sampleRate <= 0)
    {
        sampleRate = OPAL_OPL3_SAMPLE_RATE;
    }
    else if (sampleRate > INT32_MAX - OPAL_OPL3_SAMPLE_RATE)
    {
        sampleRate = INT32_MAX - OPAL_OPL3_SAMPLE_RATE;
    }

    self->sampleRate = sampleRate;
    self->sampleAccum = 0;
}

uint8_t opalReadStatus(Opal* self)
{
    return self->status;
}

void opalPan(Opal* self, uint16_t channel, uint8_t pan)
{
    const uint16_t chanNum = (uint16_t)((channel & 0xFF) + ((channel & 0x100) ? 9 : 0));
    if (chanNum >= OPAL_CHANNEL_COUNT)
    {
        return;
    }

    if (pan > 127)
    {
        pan = 127;
    }

    OpalChannel* const chan = &self->chan[chanNum];
    chan->leftPan = (uint16_t)(pan <= 64 ? 256 : (256 * (127 - pan)) / 63);
    chan->rightPan = (uint16_t)(pan >= 64 ? 256 : (256 * pan) / 64);
}

void opalInit(Opal* self, int sampleRate)
{
    memset(self, 0, sizeof(*self));

    for (unsigned int ch = 0; ch < OPAL_CHANNEL_COUNT; ch++)
    {
        OpalChannel* const chan = &self->chan[ch];
        const unsigned int bank = ch / OPAL_CHANNELS_PER_BANK;
        const unsigned int local = ch % OPAL_CHANNELS_PER_BANK;
        const unsigned int first = bank * OPAL_OPERATORS_PER_BANK + (local / 3) * 6 + local % 3;
        const bool leads = local < 3;

        chan->opSlot[0] = (uint8_t)first;
        chan->opSlot[1] = (uint8_t)(first + 3);
        chan->opSlot[2] = (uint8_t)(leads ? first + 6 : OPAL_OP_NONE);
        chan->opSlot[3] = (uint8_t)(leads ? first + 9 : OPAL_OP_NONE);
        chan->pairIndex = (uint8_t)(leads ? ch + 3 : (local < 6 ? ch - 3 : OPAL_CH_NONE));
        chan->leftPan = OPAL_FULL_GAIN;
        chan->rightPan = OPAL_FULL_GAIN;
        chan->outputEnable = OPAL_OUTPUT_BOTH_SIDES;
    }

    for (unsigned int slot = 0; slot < OPAL_OPERATOR_COUNT; slot++)
    {
        OpalOperator* const op = &self->op[slot];
        op->envelopeStage = OPAL_ENVELOPE_STAGE_RELEASE;
        op->egOut = OPAL_ENVELOPE_SILENT;
        op->envelope = OPAL_ENVELOPE_SILENT;
    }

    self->noise = 1;
    self->nextDue = OPAL_WRITEBUF_DELAY;
    opalRefreshRouting(self);
    opalSetSampleRate(self, sampleRate);
}

void opalWriteReg(Opal* self, uint16_t regNum, uint8_t val)
{
    opalWrite(self, regNum, val);
}

void opalFlushWriteBuf(Opal* self)
{
    while (self->queueCount > 0)
    {
        opalApplyQueuedWrite(self);
    }
    self->nextDue = self->chipSamples + OPAL_WRITEBUF_DELAY;
}

void opalWriteRegBuffered(Opal* self, uint16_t regNum, uint8_t val)
{
    if (self->queueCount >= OPAL_WRITEBUF_SIZE - 1)
    {
        opalApplyQueuedWrite(self);
        self->nextDue = self->chipSamples + OPAL_WRITEBUF_DELAY;
    }
    if (self->queueCount == 0 && self->nextDue < self->chipSamples)
    {
        self->nextDue = self->chipSamples;
    }

    OpalQueuedWrite* const entry = &self->queue[(self->queueHead + self->queueCount) % OPAL_WRITEBUF_SIZE];
    entry->regNum = regNum;
    entry->value = val;
    self->queueCount = (uint16_t)(self->queueCount + 1u);
}
