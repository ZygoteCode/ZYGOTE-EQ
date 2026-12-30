"""ZYGOTE EQ factory presets (hand-authored). Run:

    .venv\\Scripts\\python.exe -I Resources\\Presets\\Authoring\\factory_presets.py

Every preset is a starting point described in physical terms (bells, shelves, tilts, cuts, dynamic bands);
frequencies follow common engineering practice and are explained in each description. The C++ test
"Every factory preset is complete, valid and verified through the design" checks all of them.

Authoring conventions
- Words such as "mud", "boxy", "presence", "sibilance" and "air" name engineering conventions, not
  measured facts: the descriptions give them as approximate regions ("often called...", "around...").
- The dB figures in a description are the figures of the bands; where neighbouring bands overlap, the net
  effect is quoted.
- Shelves are described by their gain and their midpoint (half-gain) frequency, as on most equalizers ("a
  +2 dB shelf at about 12 kHz"); a shelf placed high in the spectrum does not reach its full gain below
  20 kHz.
- Output gain is used only where a preset adds or removes a lot of energy in the range where the
  intended sources are loud (estimated with K-weighting on a speech or a typical music spectrum); the
  warnings say so whenever the level changes noticeably.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zeq_presets import Preset, bell, dynamic, high_shelf, low_shelf, tilt, write_all  # noqa: E402

VOC, SING, POD, INST = "Vocal", "Singing", "Podcast & Broadcast", "Instruments"
MIX, MAST, CRE, TECH = "Mixing", "Mastering", "Creative", "Technical"

PRESETS = [
    # =========================================================================================== Vocal
    Preset("Male Voice Clarity", VOC,
           description="Reduces the low-mid build-up that close-miked male voices often collect in the region "
                       "conventionally called mud: about -2.5 dB at 250 Hz, one octave wide. A broad lift of about "
                       "+2 dB centred near 3.5 kHz brings forward the region where articulation and consonants are "
                       "usually heard, and a small +1 dB shelf at about 10 kHz adds openness. An 80 Hz, 18 dB/oct "
                       "high-pass removes rumble, plosive thumps and handling noise below the voice.",
           use_case="A starting point for close-miked male speech or singing that sounds thick or muffled",
           source_type="Male voice, speech or singing",
           expected="A clearer, more forward voice with less low-mid thickness and a little more openness",
           warnings="For very deep voices (fundamental below about 90 Hz) use the Deep Voice variant, which keeps "
                    "more low end.",
           curve=[bell(250, -2.5, 1.0), bell(3500, 2.0, 1.4), high_shelf(10000, 1.0)], hp=(80, 18)),
    Preset("Male Voice Clarity - Deep Voice", VOC,
           description="For bass and baritone voices whose fundamental can reach down to about 75 Hz. The high-pass "
                       "is lower (60 Hz, 18 dB/oct) so the weight of the voice survives, and the low-mid cut moves "
                       "down to about 190 Hz (-2.5 dB, one octave wide), where the chest build-up of deep voices "
                       "tends to sit. A broad +2 dB lift around 3 kHz restores articulation and a +1 dB shelf at "
                       "about 9 kHz adds openness.",
           use_case="A starting point for deep male voices that sound boomy or hard to understand",
           source_type="Deep male voice (bass, baritone)",
           expected="A deep voice that keeps its weight but sounds less boomy and easier to follow",
           curve=[bell(190, -2.5, 1.0), bell(3000, 2.0, 1.4), high_shelf(9000, 1.0)], hp=(60, 18)),
    Preset("Female Voice Clarity", VOC,
           description="Speaking voices in a higher register usually have their fundamental between roughly 165 and "
                       "255 Hz, so a 100 Hz, 18 dB/oct high-pass removes rumble and plosive thumps without thinning "
                       "the voice. A -2 dB cut around 320 Hz (one octave wide) clears the low-mid fog of close "
                       "recordings, a +1.8 dB lift near 3.8 kHz adds articulation, and a +1.5 dB shelf at about "
                       "11 kHz adds air while the 6-8 kHz region, often associated with sibilance, rises by less "
                       "than 1 dB.",
           use_case="A starting point for female or other higher-pitched voices that sound cloudy or dull",
           source_type="Female or higher-pitched voice",
           expected="A clearer, lighter voice with more air and no added harshness",
           curve=[bell(320, -2.0, 1.0), bell(3800, 1.8, 1.0), high_shelf(11000, 1.5)], hp=(100, 18)),
    Preset("Female Voice Clarity - Bright Mic", VOC,
           description="Clarity for higher voices recorded with a bright condenser microphone, where edge and "
                       "sibilance are already prominent. Instead of lifting the upper presence region it adds a "
                       "modest +1.2 dB around 2.5 kHz for articulation, trims about 2 dB around 7 kHz (the region "
                       "often associated with sibilance and microphone edge) and cuts 2 dB around 300 Hz to clear "
                       "the low mids. 100 Hz, 18 dB/oct high-pass as in Female Voice Clarity.",
           use_case="A starting point for higher voices that sound both cloudy and edgy, typically on bright "
                    "condenser microphones",
           source_type="Female or higher-pitched voice, bright microphone",
           expected="Clearer speech with softer sibilance and less glare",
           warnings="The 7 kHz cut is broad and gentle; very sibilant recordings still need a de-esser.",
           curve=[bell(300, -2.0, 1.0), bell(2500, 1.2, 1.0), bell(7000, -2.0, 0.8)], hp=(100, 18)),
    Preset("Warm Voice", VOC,
           description="Adds warmth with a broad +2.5 dB lift centred around 170 Hz (1.5 octaves wide), the region "
                       "usually associated with chest resonance and body in lower voices. It also eases the upper "
                       "midrange by about 1.5 dB around 3.2 kHz, where thin or edgy voices tend to sound hard, and "
                       "softens the top with a -1.5 dB shelf at about 10 kHz. A gentle 60 Hz, 12 dB/oct high-pass "
                       "keeps sub-bass rumble from being lifted along with the warmth.",
           use_case="A starting point for thin, edgy or overly bright voices, or for a softer, more relaxed read",
           source_type="Voice, low to middle register",
           expected="A fuller, rounder and softer voice",
           warnings="On voices that are already boomy or close-miked with strong proximity effect, the low lift can "
                    "turn muddy; compare with Vocal De-Mud.",
           curve=[bell(170, 2.5, 1.5), bell(3200, -1.5, 1.5), high_shelf(10000, -1.5)], hp=(60, 12)),
    Preset("Warm Voice - High Register", VOC,
           description="Warmth for higher voices: the lift moves up to about 280 Hz (+2 dB, 1.2 octaves wide), where "
                       "a higher voice carries its body, instead of adding low energy below its fundamental. The "
                       "upper-mid easing moves to about 4 kHz (-1.5 dB) and the very top is softened by a -1 dB "
                       "shelf at about 12 kHz. A 90 Hz, 12 dB/oct high-pass removes low energy a higher voice does "
                       "not need.",
           use_case="A starting point for female, child or tenor voices that sound thin or piercing",
           source_type="Female, child or other high voice",
           expected="A warmer, rounder high voice without boominess",
           curve=[bell(280, 2.0, 1.2), bell(4000, -1.5, 1.2), high_shelf(12000, -1.0)], hp=(90, 12)),
    Preset("Natural Voice", VOC,
           description="Minimal, transparent correction: a 75 Hz, 12 dB/oct high-pass for rumble, a broad -1.5 dB "
                       "dip centred around 300 Hz (1.5 octaves wide) for the slight low-mid thickness most close "
                       "microphones add, and a broad +1 dB lift around 4 kHz for articulation. The moves are "
                       "deliberately small so the character of the voice and of the microphone is preserved.",
           use_case="A starting point for good recordings that only need light cleanup",
           source_type="Any voice",
           expected="The same voice, slightly cleaner and clearer, with no obvious EQ character",
           curve=[bell(300, -1.5, 1.5), bell(4000, 1.0, 1.5)], hp=(75, 12)),
    Preset("Natural Voice - Close Mic", VOC,
           description="Counteracts proximity effect: directional microphones (cardioid, figure-8) used a few "
                       "centimetres from the mouth boost the low frequencies, increasingly so below about 200 Hz. A "
                       "low shelf of about -3 dB with its midpoint near 160 Hz and a two-octave transition brings "
                       "the balance closer to how the voice sounds at a normal distance, and a gentle 50 Hz "
                       "high-pass removes rumble. Nothing above the low mids is changed.",
           use_case="A starting point for voices recorded very close to a directional microphone",
           source_type="Voice, close-miked with a directional microphone",
           expected="Less boom and chestiness, closer to the natural sound of the voice",
           warnings="The right amount depends on distance and microphone; lower the Scale if the voice becomes "
                    "thin. Omnidirectional microphones have no proximity effect and do not need this.",
           curve=[low_shelf(160, -3.0, 2.0)], hp=(50, 12)),
    Preset("Vocal Presence", VOC,
           description="A single smooth lift of about +3 dB centred near 3.5 kHz (1.3 octaves wide), the region "
                       "often called presence, where consonants and the projected edge of a voice are heard. It "
                       "brings the voice forward without changing its body or air. 80 Hz, 12 dB/oct high-pass for "
                       "rumble.",
           use_case="A starting point when a voice sounds distant or lacks articulation",
           source_type="Voice, speech or singing",
           expected="A more forward, articulate voice",
           warnings="This region also carries harshness and some sibilance; on bright or strained recordings lower "
                    "the Scale or use the Gentle variant.",
           curve=[bell(3500, 3.0, 1.3)], hp=(80, 12)),
    Preset("Vocal Presence - Gentle", VOC,
           description="A smooth, very broad presence lift with no defined edges: about +2 dB between 3 and 4 kHz, "
                       "still about +1.2 dB at 1.6 and 8 kHz. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point when a voice needs more presence without a noticeable EQ peak",
           source_type="Voice, speech or singing",
           expected="A gently more forward voice that still sounds natural",
           curve=[bell(3700, 1.9, 2.8)], hp=(80, 12)),
    Preset("Vocal Presence - Dense Mix", VOC,
           description="For a voice competing with guitars, keys or synths in the same range. A stronger, more "
                       "focused lift of about +3.5 dB centred near 2.8 kHz (one octave wide) gives the voice its own "
                       "place in the midrange, a -2 dB cut around 250 Hz reduces the low-mid overlap with the "
                       "backing, and a -1 dB dip around 7 kHz keeps the sibilance region from rising with the boost. "
                       "100 Hz, 18 dB/oct high-pass.",
           use_case="A starting point for vocals that get lost in loud, dense arrangements",
           source_type="Lead voice in a busy mix",
           expected="A voice that cuts through the arrangement",
           warnings="A boost of this size is significant: in sparse arrangements or on bright recordings it sounds "
                    "pushed and harsh.",
           curve=[bell(250, -2.0, 1.0), bell(2800, 4.0, 1.0), bell(7000, -1.0, 0.8)], hp=(100, 18)),
    Preset("Vocal Air", VOC,
           description="Adds air: a +3 dB high shelf with its midpoint near 11 kHz (two-octave transition) lifts the "
                       "breathy top octave of the voice, the region often called air. A -1 dB dip around 7 kHz "
                       "offsets the lower part of the shelf, so the 6-8 kHz region often associated with sibilance "
                       "stays within about 0.5 dB of where it was while the top opens up. 80 Hz, 12 dB/oct "
                       "high-pass.",
           use_case="A starting point for voices that sound closed or dull at the very top",
           source_type="Voice, speech or singing",
           expected="A more open, airy voice with the sibilance region roughly unchanged",
           warnings="Also lifts hiss and room noise in the top octave; noisy recordings may need noise reduction "
                    "first.",
           curve=[high_shelf(11000, 3.0, 2.0), bell(7000, -1.0, 0.8)], hp=(80, 12)),
    Preset("Intimate Voice", VOC,
           description="Recreates the sense of closeness: a +2 dB lift around 180 Hz adds the chest warmth of a "
                       "close voice, a -2 dB dip around 3 kHz softens the projected edge a voice has when it "
                       "addresses a room, and a +1.5 dB shelf at about 12 kHz keeps breath and detail so the "
                       "softened voice does not turn dull. 60 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for soft narration, close storytelling or quiet singing",
           source_type="Voice, soft delivery",
           expected="A softer, closer, more personal voice",
           warnings="Not suited to voices that must cut through a busy mix: the presence dip pushes the voice back.",
           curve=[bell(180, 2.0, 1.2), bell(3000, -2.0, 1.3), high_shelf(12000, 1.5)], hp=(60, 12)),
    Preset("Intimate Voice - Whisper", VOC,
           description="Whispered speech has no voiced fundamental, so a higher 120 Hz, 18 dB/oct high-pass removes "
                       "rumble and handling noise without taking anything from the voice. A +2 dB lift around 450 Hz "
                       "gives the breathy sound a little body, and a -2.5 dB cut around 6.5 kHz softens the hiss and "
                       "sibilance that dominate close whispering.",
           use_case="A starting point for whispered narration, very soft close-miked speech or ASMR-style recordings",
           source_type="Whispered or breathy voice",
           expected="A fuller, less hissy whisper",
           warnings="Tuned for unvoiced whispers: on normal speech the high-pass and the 450 Hz lift make the voice "
                    "thin and boxy.",
           curve=[bell(450, 2.0, 1.2), bell(6500, -2.5, 1.0)], hp=(120, 18)),
    Preset("Broadcast Voice", VOC,
           description="A polished, full broadcast sound: +2.5 dB around 120 Hz for a solid chest tone, -2.5 dB "
                       "around 400 Hz to remove the boxy low-mid region that makes untreated recordings sound small, "
                       "+2.5 dB near 3.5 kHz for authority and articulation, and a +1.5 dB shelf at about 11 kHz for "
                       "polish. A 50 Hz, 18 dB/oct high-pass keeps the low lift away from sub-bass rumble.",
           use_case="A starting point for narration, announcements and presenter links in a broadcast-style "
                    "production",
           source_type="Voice, low to middle register",
           expected="A bigger, more polished and authoritative voice",
           warnings="The low lift exaggerates plosives and proximity effect: use a pop filter and check that the "
                    "voice does not turn boomy.",
           curve=[bell(120, 2.5, 1.2), bell(400, -2.5, 1.2), bell(3500, 2.5, 1.3), high_shelf(11000, 1.5)],
           hp=(50, 18)),
    Preset("Podcast Voice", VOC,
           description="General podcast speech: an 80 Hz, 18 dB/oct high-pass removes desk thumps, traffic and "
                       "plosive energy, a -3 dB cut around 300 Hz reduces the boxy colour of untreated rooms, +2 dB "
                       "near 3 kHz improves intelligibility on earbuds and phone speakers, a dip of about 1 dB "
                       "around 7 kHz restrains sibilance and a +1 dB shelf at about 12 kHz keeps a little air.",
           use_case="A starting point for podcast hosts and guests recorded in ordinary rooms",
           source_type="Spoken voice",
           expected="Clear, balanced speech that stays easy to follow on small playback devices",
           curve=[bell(300, -3.0, 1.2), bell(3000, 2.0, 1.3), bell(7000, -1.5, 0.8), high_shelf(12000, 1.0)],
           hp=(80, 18)),
    Preset("Podcast Voice - USB Condenser", VOC,
           description="For USB condenser microphones used at a desk in an untreated room. They capture more of the "
                       "room, which often shows up as a boxy region around 300-600 Hz (cut by 3 dB at 450 Hz), plus "
                       "desk and computer-fan rumble (100 Hz, 18 dB/oct high-pass). Many of these microphones also "
                       "sound bright, so presence is lifted only +1.5 dB at 2.5 kHz and the region around 7 kHz is "
                       "reduced by 2.5 dB to soften sibilance and glare.",
           use_case="A starting point for home podcasts and streams recorded on USB condenser microphones",
           source_type="Spoken voice, desktop condenser microphone",
           expected="Less room box and glare, clearer speech",
           warnings="If the microphone sounds dark rather than bright, the 7 kHz cut will dull it; use Podcast Voice "
                    "instead.",
           curve=[bell(450, -3.0, 1.2), bell(2500, 1.5, 1.2), bell(7000, -2.5, 1.0)], hp=(100, 18)),
    Preset("Podcast Voice - Dynamic Mic", VOC,
           description="For end-address dynamic microphones used close to the mouth. They often show proximity bass "
                       "and a softer top: a -2 dB low shelf at about 150 Hz counters the proximity boost, while "
                       "+2.5 dB around 4.5 kHz and a +2.5 dB shelf at about 10 kHz restore the detail and air that "
                       "many dynamic capsules roll off. Only a gentle 60 Hz high-pass is used because the microphone "
                       "already rejects much of the room.",
           use_case="A starting point for podcasts and streams recorded on close-miked dynamic microphones",
           source_type="Spoken voice, dynamic microphone",
           expected="A clearer, more open voice with controlled low end",
           warnings="On a condenser microphone this preset sounds too bright; use Podcast Voice or the USB Condenser "
                    "variant.",
           curve=[low_shelf(150, -2.0, 2.0), bell(4500, 2.5, 1.3), high_shelf(10000, 2.5)], hp=(60, 12)),
    Preset("Voice-over", VOC,
           description="A clean, controlled voice-over: a 70 Hz, 18 dB/oct high-pass, a -1.5 dB low shelf at about "
                       "120 Hz to keep proximity effect in check, -2 dB around 300 Hz for clarity, +2.5 dB around "
                       "3.2 kHz for articulation and a +2 dB shelf at about 12 kHz for a polished top.",
           use_case="A starting point for corporate, explainer and documentary voice-over",
           source_type="Spoken voice, studio recording",
           expected="A clear, even and polished voice that sits well over music or picture",
           curve=[low_shelf(120, -1.5, 2.0), bell(300, -2.0, 1.2), bell(3200, 2.5, 1.2), high_shelf(12000, 2.0)],
           hp=(70, 18)),
    Preset("Voice-over - Commercial Hype", VOC,
           description="The bigger, more forward sound of radio and TV commercials: +2 dB around 110 Hz for weight, "
                       "-3 dB around 350 Hz for clarity, +3.5 dB around 3.5 kHz for punch and intelligibility at low "
                       "listening volume, and a +3 dB shelf at about 11 kHz for sheen, with a dip around 7 kHz that "
                       "holds the sibilance region close to where it was while the shelf lifts the top. 60 Hz, "
                       "18 dB/oct high-pass.",
           use_case="A starting point for advertising, promos and trailers where the voice must jump out",
           source_type="Spoken voice, studio recording",
           expected="A punchy, very present voice that sounds loud",
           warnings="Strong boosts: check plosives and sibilance, and lower the Scale if the voice sounds forced.",
           curve=[bell(110, 2.0, 1.0), bell(350, -3.0, 1.2), bell(3500, 3.5, 1.2), high_shelf(11000, 3.0),
                  bell(7000, -1.5, 0.8)],
           hp=(60, 18)),
    Preset("Voice-over - Audiobook", VOC,
           description="Tuned for long-form listening, where fatigue matters more than impact: -1.5 dB around 250 Hz "
                       "for clarity, +1.2 dB around 1.8 kHz to help intelligibility without adding edge, and -1.5 dB "
                       "around 6 kHz to soften the sibilance that becomes tiring on headphones over hours. 75 Hz, "
                       "12 dB/oct high-pass.",
           use_case="A starting point for audiobooks, long lectures and narrated courses",
           source_type="Spoken voice, studio recording",
           expected="A clear, comfortable voice that stays pleasant over long sessions",
           curve=[bell(250, -1.5, 1.5), bell(1800, 1.2, 1.5), bell(6000, -1.5, 1.2)], hp=(75, 12)),
    Preset("Dialogue Clarity", VOC,
           description="For film, video and game dialogue: a 100 Hz, 18 dB/oct high-pass removes rumble, wind and "
                       "handling noise below the voice, a -2.5 dB cut around 250 Hz reduces room and proximity "
                       "thickness, and a +2.5 dB lift centred near 2 kHz (1.5 octaves wide) emphasises the roughly "
                       "1-4 kHz range that common intelligibility models rate as most important for speech. A -1 dB "
                       "dip around 7.5 kHz keeps sibilance in check.",
           use_case="A starting point for production dialogue that must be understood under music and effects",
           source_type="Dialogue, location or studio",
           expected="Dialogue that is easier to understand at moderate volume",
           curve=[bell(250, -2.5, 1.2), bell(2000, 2.5, 1.5), bell(7500, -1.0, 0.8)], hp=(100, 18)),
    Preset("Dialogue Clarity - Lavalier", VOC,
           description="For chest-worn lavalier microphones. On the chest the capsule is off the axis of the mouth, "
                       "which is commonly reported to dull the 3-5 kHz region, and the chest adds a resonance often "
                       "described around 700-800 Hz. This preset cuts about 2.5 dB around 750 Hz, lifts about 3 dB "
                       "around 3.5 kHz and adds a +1 dB shelf at 10 kHz, with a 100 Hz, 18 dB/oct high-pass against "
                       "clothing rumble and handling noise.",
           use_case="A starting point for interviews, presentations and film dialogue recorded on lavalier "
                    "microphones",
           source_type="Dialogue, chest-worn lavalier",
           expected="A more open, less chesty voice, closer to the sound of a boom microphone",
           warnings="Lavalier capsules differ and many already include a presence boost; compare with bypass and "
                    "lower the Scale if the voice becomes edgy.",
           curve=[bell(750, -2.5, 1.0), bell(3500, 3.0, 1.3), high_shelf(10000, 1.0)], hp=(100, 18)),
    Preset("Dialogue Clarity - Noisy Location", VOC,
           description="Focuses dialogue recorded over traffic, crowds or machinery: a steeper 150 Hz, 24 dB/oct "
                       "high-pass and a 10 kHz, 12 dB/oct low-pass remove background energy outside the band where "
                       "speech carries most of its information, and +2.5 dB around 2.5 kHz with -1.5 dB around "
                       "400 Hz favour the intelligibility region over the low-mid rumble of the environment.",
           use_case="A starting point for location dialogue with strong background noise",
           source_type="Dialogue, noisy location",
           expected="Dialogue that stands out more clearly from the background",
           warnings="Band-limiting reduces fullness; for clean recordings use Dialogue Clarity. EQ cannot remove "
                    "noise that overlaps the speech band.",
           curve=[bell(400, -1.5, 1.0), bell(2500, 2.5, 1.5)], hp=(150, 24), lp=(10000, 12)),
    Preset("Vocal De-Mud", VOC,
           description="A focused -4 dB cut centred near 280 Hz (1.2 octaves wide), in the region often called mud "
                       "(roughly 200-400 Hz), where proximity effect, small rooms and dense backing tracks pile up "
                       "energy. Removing it makes a voice clearer without boosting anything. 80 Hz, 12 dB/oct "
                       "high-pass.",
           use_case="A starting point for voices that sound thick, cloudy or woolly",
           source_type="Voice, speech or singing",
           expected="A clearer, more defined voice",
           warnings="Too much reduction makes a voice thin; on light voices lower the Scale.",
           curve=[bell(280, -4.0, 1.2)], hp=(80, 12)),
    Preset("Vocal De-Mud - Boxy Room", VOC,
           description="Targets the boxy colour of recordings made in small, untreated rooms, conventionally placed "
                       "around 300-600 Hz: a -3.5 dB cut centred near 470 Hz (one octave wide). It works higher than "
                       "Vocal De-Mud, which addresses the 200-400 Hz region. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for voices recorded in small rooms, cupboards or near reflective walls",
           source_type="Voice, untreated room",
           expected="A voice that sounds less like it was recorded in a small box",
           curve=[bell(470, -3.5, 1.0)], hp=(80, 12)),
    Preset("Vocal Brightness", VOC,
           description="A broad high shelf of about +3 dB with its midpoint near 5 kHz (two-octave transition) "
                       "brightens the whole upper range of the voice, and a -1 dB dip around 200 Hz balances the low "
                       "end so the voice sounds lighter rather than just louder at the top. 80 Hz, 12 dB/oct "
                       "high-pass.",
           use_case="A starting point for dull voices, dark microphones or recordings made through a thick pop "
                    "shield",
           source_type="Voice, dull recording",
           expected="A brighter, livelier voice",
           warnings="Brightens sibilance and noise too; on harsh recordings use Vocal Air or Vocal Detail instead.",
           curve=[high_shelf(5000, 3.0, 2.0), bell(200, -1.0, 1.5)], hp=(80, 12)),
    Preset("Vocal Brightness - Gentle Tilt", VOC,
           description="Brightens by tilting the whole voice around 1 kHz: +0.8 dB per octave, about +2.4 dB at "
                       "8 kHz and about -2.7 dB at 100 Hz. A tilt changes the balance more "
                       "naturally than a shelf because no single region stands out. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for voices that sound slightly heavy or veiled overall",
           source_type="Voice, speech or singing",
           expected="A lighter, brighter voice with a natural balance",
           curve=[tilt(0.8, 1000)], hp=(80, 12)),
    Preset("Vocal Body", VOC,
           description="A broad +3 dB lift centred near 180 Hz (1.5 octaves wide) adds weight and body in the "
                       "chest-resonance region of most adult voices. A 60 Hz, 12 dB/oct high-pass prevents the lift "
                       "from also raising rumble. Unlike Warm Voice it leaves the upper range untouched, so the "
                       "voice gets fuller without getting softer.",
           use_case="A starting point for thin voices, voices recorded at a distance or on small-diaphragm "
                    "microphones",
           source_type="Voice, thin recording",
           expected="A fuller, heavier voice",
           warnings="With close microphones this region may already be exaggerated by proximity effect; listen for "
                    "boominess.",
           curve=[bell(180, 3.0, 1.5)], hp=(60, 12)),
    Preset("Vocal Detail", VOC,
           description="Brings out detail with narrow, separate lifts instead of one broad boost: +1.5 dB around "
                       "2 kHz (vowel and consonant definition), +2 dB around 4.5 kHz (articulation), +1.5 dB around "
                       "9 kHz (breath and texture), plus a light -1 dB dip around 300 Hz to unmask them. The gaps "
                       "between the lifts keep the voice from turning harsh. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for voices that are balanced but lack definition",
           source_type="Voice, speech or singing",
           expected="A more articulate, detailed voice without obvious brightness",
           curve=[bell(300, -1.0, 1.0), bell(2000, 1.5, 0.6), bell(4500, 2.0, 0.6), bell(9000, 1.5, 0.8)],
           hp=(80, 12)),

    # ========================================================================================= Singing
    Preset("Lead Vocal", SING,
           description="An all-round lead vocal starting point for a full mix: a 90 Hz, 18 dB/oct high-pass clears "
                       "room for bass and kick, -2 dB around 300 Hz removes low-mid mud, +2 dB around 3 kHz adds "
                       "presence, a small dip around 6.5 kHz (about -0.5 dB net) keeps sibilance in check as the top "
                       "is lifted, and a +2 dB shelf at about 12 kHz adds air.",
           use_case="A starting point for sung lead vocals in pop, rock and similar full arrangements",
           source_type="Sung lead vocal",
           expected="A clear, present lead vocal with some air",
           curve=[bell(300, -2.0, 1.2), bell(3000, 2.0, 1.2), bell(6500, -1.0, 0.8), high_shelf(12000, 2.0)],
           hp=(90, 18)),
    Preset("Lead Vocal - Ballad", SING,
           description="For slow, sparse arrangements where the voice carries the song: a gentler 70 Hz, 12 dB/oct "
                       "high-pass and a +1.5 dB lift around 180 Hz keep warmth and intimacy, while about -1 dB "
                       "around 350 Hz stops that warmth from turning muddy. A smooth +1.5 dB presence lift near "
                       "4 kHz and a +2.5 dB air shelf at about 12 kHz add detail and breath.",
           use_case="A starting point for ballads, piano-vocal and acoustic arrangements",
           source_type="Sung lead vocal, sparse arrangement",
           expected="A warm, intimate and detailed lead vocal",
           curve=[bell(180, 1.5, 1.2), bell(350, -1.5, 1.0), bell(4000, 1.5, 1.2), high_shelf(12000, 2.5)],
           hp=(70, 12)),
    Preset("Soft Vocal", SING,
           description="Soft, breathy singing has much less upper-range energy than full-voice singing, so it can "
                       "disappear in a mix. A +3 dB shelf at about 11 kHz brings out breath and air, +1 dB around "
                       "4 kHz adds gentle articulation, and -1.5 dB around 280 Hz with a 90 Hz, 18 dB/oct high-pass "
                       "removes the low-end build-up that close, quiet singing tends to have.",
           use_case="A starting point for soft, breathy or whispered singing",
           source_type="Sung vocal, soft dynamics",
           expected="A soft vocal that stays audible and detailed",
           warnings="Lifts breath noise and room noise along with the air.",
           curve=[bell(280, -1.5, 1.2), bell(4000, 1.0, 1.5), high_shelf(11000, 3.0)], hp=(90, 18)),
    Preset("Soft Vocal - Smooth", SING,
           description="For soft vocals that turn harsh once compressed or when recorded with a bright microphone: "
                       "-2 dB around 3 kHz and -1.5 dB around 7.5 kHz smooth the edge and the sibilance, while "
                       "+1.5 dB around 200 Hz keeps the sound warm and close. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for gentle vocals that sound edgy or brittle",
           source_type="Sung vocal, soft dynamics",
           expected="A smoother, warmer soft vocal",
           curve=[bell(200, 1.5, 1.2), bell(3000, -2.0, 1.2), bell(7500, -1.5, 1.0)], hp=(80, 12)),
    Preset("Aggressive Vocal", SING,
           description="For belted, distorted or shouted rock and metal vocals that must cut through loud guitars: a "
                       "120 Hz, 18 dB/oct high-pass, -3 dB around 300 Hz to remove low-mid weight, +3 dB around "
                       "1.8 kHz for bite and midrange push, +2 dB around 4.5 kHz for edge, and -1.5 dB around 9 kHz "
                       "to keep the fizz of distortion under control.",
           use_case="A starting point for rock, punk and metal vocals over distorted guitars",
           source_type="Sung vocal, loud and distorted",
           expected="An aggressive vocal that cuts through a wall of guitars",
           warnings="Adds a lot of upper-mid energy; on clean or soft vocals it sounds harsh.",
           curve=[bell(300, -3.0, 1.0), bell(1800, 3.0, 1.0), bell(4500, 2.0, 1.0), bell(9000, -1.5, 1.0)],
           hp=(120, 18)),
    Preset("Aggressive Vocal - Scream Control", SING,
           description="Screamed and harshly distorted vocals often carry piercing energy around 2.5-4 kHz. This "
                       "variant works the other way from Aggressive Vocal: -3 dB around 3 kHz (0.8 octave wide) and "
                       "-2 dB around 6.5 kHz tame the piercing and fizzy regions, while +1.5 dB around 180 Hz "
                       "restores some of the body that screams usually lack. 100 Hz, 18 dB/oct high-pass.",
           use_case="A starting point for screamed or growled vocals that sound piercing or thin",
           source_type="Screamed or distorted vocal",
           expected="A fuller scream that is less painful at high volume",
           curve=[bell(180, 1.5, 1.0), bell(3000, -3.0, 0.8), bell(6500, -2.0, 1.0)], hp=(100, 18)),
    Preset("Breath Detail", SING,
           description="Brings out the breathy texture of a voice: a +3 dB shelf at about 10 kHz lifts breath and "
                       "air, while a dip of about 1 dB around 6.5 kHz keeps the region often associated with "
                       "sibilance from rising with it. A light -1 dB dip around 300 Hz and a 90 Hz, 18 dB/oct "
                       "high-pass keep the low end clean so the detail is heard.",
           use_case="A starting point for intimate pop, indie and acoustic vocals where breaths are part of the "
                    "performance",
           source_type="Sung vocal, close-miked",
           expected="An airy vocal with audible breath and texture",
           warnings="Breath noise, mouth clicks and room noise rise as well; edit or gate them first if they are "
                    "distracting.",
           curve=[bell(300, -1.0, 1.2), bell(6500, -1.5, 0.8), high_shelf(10000, 3.0)], hp=(90, 18)),
    Preset("Breath Detail - Soften Breaths", SING,
           description="The opposite case: when breaths and mouth noises are too prominent, for example after heavy "
                       "compression. -2 dB around 5 kHz and a -2 dB shelf at about 10 kHz soften the noisy part of "
                       "the breath spectrum. Editing or a gate is more precise for individual breaths; this is the "
                       "gentle, global alternative. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for heavily compressed vocals where breaths and clicks stand out",
           source_type="Sung vocal, heavily compressed",
           expected="Less obtrusive breaths and mouth noise",
           warnings="Also reduces air and detail on every word, not only on the breaths.",
           curve=[bell(5000, -2.0, 1.2), high_shelf(10000, -2.0, 2.0)], hp=(80, 12)),
    Preset("Acoustic Vocal", SING,
           description="Natural and open, for singer-songwriter and acoustic arrangements: -1.5 dB around 250 Hz for "
                       "clarity, +1.5 dB near 4 kHz for articulation and a +1.5 dB shelf at about 12 kHz for air, "
                       "with an 80 Hz, 12 dB/oct high-pass. The moves are light so the acoustic character of the "
                       "performance is kept.",
           use_case="A starting point for acoustic, folk and singer-songwriter vocals",
           source_type="Sung vocal, acoustic arrangement",
           expected="A natural, open vocal",
           curve=[bell(250, -1.5, 1.2), bell(4000, 1.5, 1.2), high_shelf(12000, 1.5)], hp=(80, 12)),
    Preset("Acoustic Vocal - Guitar Bleed", SING,
           description="For a vocal recorded in the same room as an acoustic guitar, or a live take of guitar and "
                       "voice together. A steeper 140 Hz, 24 dB/oct high-pass and a -2.5 dB cut around 220 Hz reduce "
                       "the guitar body picked up by the vocal microphone, and +2.5 dB around 3 kHz favours the "
                       "voice's articulation over the guitar spill.",
           use_case="A starting point for simultaneous guitar-and-vocal recordings",
           source_type="Sung vocal with acoustic guitar spill",
           expected="A clearer vocal with less guitar boom in its microphone",
           warnings="Leaves the vocal thin when soloed: it is meant to be heard together with the guitar microphone.",
           curve=[bell(220, -2.5, 1.0), bell(3000, 2.5, 1.2)], hp=(140, 24)),
    Preset("Pop Vocal", SING,
           description="A bright, polished, forward pop vocal: a 100 Hz, 18 dB/oct high-pass, -2.5 dB around 300 Hz, "
                       "+2.5 dB around 3.5 kHz for presence, a dip around 6.5 kHz that keeps the sibilance region "
                       "close to unchanged, and a +3.5 dB air shelf at about 11 kHz for the sheen typical of modern "
                       "pop vocals.",
           use_case="A starting point for modern pop lead vocals",
           source_type="Sung lead vocal, pop",
           expected="A bright, glossy, upfront vocal",
           warnings="The air shelf lifts sibilance and noise; a de-esser is often needed alongside.",
           curve=[bell(300, -2.5, 1.2), bell(3500, 2.5, 1.2), bell(6500, -1.5, 0.8), high_shelf(11000, 3.5)],
           hp=(100, 18)),
    Preset("Pop Vocal - R&B Smooth", SING,
           description="Warm and smooth for R&B and soul-influenced pop: +1.5 dB around 200 Hz for warmth, -1.5 dB "
                       "around 450 Hz to keep it clear, -1.5 dB around 3 kHz to remove edge, and a +2.5 dB air shelf "
                       "at about 11 kHz so the voice sounds silky rather than dull. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for R&B, soul and smooth pop vocals",
           source_type="Sung lead vocal, R&B",
           expected="A warm, silky vocal without harshness",
           curve=[bell(200, 1.5, 1.2), bell(450, -1.5, 1.0), bell(3000, -1.5, 1.2), high_shelf(11000, 2.5)],
           hp=(80, 12)),
    Preset("Rock Vocal", SING,
           description="A mid-forward rock vocal that holds its own against guitars and drums: a 110 Hz, 18 dB/oct "
                       "high-pass, -2.5 dB around 250 Hz to clear mud, +1.5 dB around 1.5 kHz for midrange body and "
                       "grit, +2.5 dB around 3.5 kHz for presence and a small +1 dB shelf at about 12 kHz.",
           use_case="A starting point for rock and indie lead vocals",
           source_type="Sung lead vocal, rock",
           expected="A gritty, present vocal that sits on top of the band",
           curve=[bell(250, -2.5, 1.0), bell(1500, 1.5, 1.0), bell(3500, 2.5, 1.0), high_shelf(12000, 1.0)],
           hp=(110, 18)),
    Preset("Rock Vocal - Vintage Mid", SING,
           description="A mid-forward, band-limited rock vocal that recalls older recordings: +3 dB between about 1 "
                       "and 1.3 kHz, about -2.5 dB around 300 Hz, and gentle 12 dB/oct filters at 150 Hz and 12 kHz "
                       "that trim the extremes.",
           use_case="A starting point for garage, blues-rock and retro-styled vocals",
           source_type="Sung lead vocal, rock",
           expected="A honky, focused vocal with a retro character",
           warnings="Deliberately coloured; in modern productions the midrange push can sound nasal.",
           curve=[bell(300, -2.4, 1.2), bell(1150, 3.2, 1.3)], hp=(150, 12), lp=(12000, 12)),
    Preset("Rap Vocal", SING,
           description="Clear, upfront rap vocals over heavy bass: a 100 Hz, 18 dB/oct high-pass leaves the low end "
                       "to the kick and 808, -3 dB around 300 Hz adds clarity, +3 dB around 3 kHz sharpens "
                       "consonants so every word reads, and a +2 dB shelf at about 10 kHz adds crispness.",
           use_case="A starting point for rap and hip-hop lead vocals",
           source_type="Rap vocal",
           expected="A crisp, intelligible, upfront vocal",
           warnings="For deep voices, lower the high-pass to about 80 Hz to keep their chest tone.",
           curve=[bell(300, -3.0, 1.0), bell(3000, 3.0, 1.2), high_shelf(10000, 2.0)], hp=(100, 18)),
    Preset("Rap Vocal - Ad-Lib Layer", SING,
           description="For ad-libs and hype layers that should sit around the lead without competing with it: a "
                       "250 Hz, 18 dB/oct high-pass and a 9 kHz, 12 dB/oct low-pass narrow the layer, and +2 dB "
                       "around 1.5 kHz gives it a mid-focused character that is clearly different from the lead "
                       "vocal.",
           use_case="A starting point for ad-libs, shouts and hype tracks behind a rap lead",
           source_type="Rap ad-lib or vocal layer",
           expected="Ad-libs that are audible but stay behind the lead",
           warnings="Intentionally thin; not for the main vocal.",
           curve=[bell(1500, 2.0, 1.0)], hp=(250, 18), lp=(9000, 12)),
    Preset("Background Vocal", SING,
           description="Pushes backing vocals behind the lead: a 150 Hz, 18 dB/oct high-pass and -2.5 dB around "
                       "300 Hz remove weight so stacked parts do not muddy the mix, -2 dB around 3 kHz reduces "
                       "presence so the lead stays in front, and a +2 dB shelf at about 11 kHz keeps the backing "
                       "airy.",
           use_case="A starting point for harmonies and backing vocals",
           source_type="Backing vocals",
           expected="Backing vocals that support the lead without crowding it",
           curve=[bell(300, -2.5, 1.2), bell(3000, -2.0, 1.2), high_shelf(11000, 2.0)], hp=(150, 18)),
    Preset("Background Vocal - Choir Stack", SING,
           description="For large stacks of many voices, where low-mid energy accumulates quickly: a higher 200 Hz, "
                       "18 dB/oct high-pass and -3 dB around 400 Hz keep the stack from turning into a thick blur, "
                       "-1.5 dB around 2.5 kHz keeps it behind the lead, and a +2 dB shelf at about 10 kHz adds "
                       "shimmer.",
           use_case="A starting point for gang vocals, choir stacks and big harmony beds",
           source_type="Stacked backing vocals",
           expected="A wide, shimmering stack that does not cloud the mix",
           warnings="Too thin for a single backing voice; use Background Vocal for small parts.",
           curve=[bell(400, -3.0, 1.2), bell(2500, -1.5, 1.2), high_shelf(10000, 2.0)], hp=(200, 18)),
    Preset("Background Vocal - Doubles", SING,
           description="For doubled lead lines: the consonants and sibilants of several takes never line up "
                       "perfectly, so they smear. -2.5 dB around 4 kHz and -3 dB around 7.5 kHz soften the "
                       "consonants and 's' sounds of the doubles so the lead's articulation dominates, while -1.5 dB "
                       "around 250 Hz and a 120 Hz, 18 dB/oct high-pass avoid low-mid build-up.",
           use_case="A starting point for vocal doubles and tight harmonies that sit under the lead",
           source_type="Doubled vocal tracks",
           expected="Doubles that thicken the lead without smeared consonants",
           curve=[bell(250, -1.5, 1.2), bell(4000, -2.5, 1.0), bell(7500, -3.0, 0.8)], hp=(120, 18)),
    Preset("Vocal Bus", SING,
           description="Glue for the vocal group (lead plus backing): one wide dip of about -1.5 dB around 300 Hz and "
                       "one gentle shelf that lifts everything from the presence region to the top octave by about "
                       "+1.5 dB. A 60 Hz, 12 dB/oct high-pass removes the rumble that accumulates from many vocal "
                       "tracks.",
           use_case="A starting point for a vocal group or vocal bus",
           source_type="Vocal group",
           expected="A cohesive, slightly clearer and more open vocal group",
           curve=[bell(300, -1.5, 1.7), high_shelf(2000, 1.5)], hp=(60, 12)),
    Preset("Vocal Bus - Polish", SING,
           description="A more defined polish for the vocal group: -1.5 dB around 250 Hz, a small "
                       "dip around 7 kHz (about -0.5 dB net) to keep the summed sibilance of many voices under "
                       "control, and a +2.5 dB shelf at about 12 kHz for sheen. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for vocal buses in bright, modern productions",
           source_type="Vocal group",
           expected="A cleaner, shinier vocal group",
           warnings="The shelf lifts the combined breath and noise of all vocal tracks.",
           curve=[bell(250, -1.5, 1.2), bell(7000, -1.0, 0.8), high_shelf(12000, 2.5)], hp=(80, 12)),

    # ============================================================================= Podcast & Broadcast
    Preset("Radio Voice", POD,
           description="The big, close, hyped sound of an on-air presenter: +3.5 dB around 110 Hz for chest and "
                       "authority, -3 dB around 400 Hz to remove boxiness, +3 dB near 3.5 kHz for articulation and a "
                       "+2 dB shelf at about 10 kHz for sheen. A steep 50 Hz, 24 dB/oct high-pass stops the low "
                       "boost from lifting rumble and plosive energy.",
           use_case="A starting point for radio presenters, DJs and promo voices",
           source_type="Spoken voice, close-miked",
           expected="A large, warm, upfront radio voice",
           warnings="Strong low and presence boosts exaggerate plosives, proximity effect and sibilance: use a pop "
                    "filter, and lower the Scale for subtler results.",
           curve=[bell(110, 3.5, 1.2), bell(400, -3.0, 1.2), bell(3500, 3.0, 1.2), high_shelf(10000, 2.0)],
           hp=(50, 24)),
    Preset("Radio Voice - FM Smooth", POD,
           description="A smoother late-night music-radio style with less hype than Radio Voice: +2 dB around "
                       "130 Hz, -2 dB around 350 Hz, a softer +1.5 dB presence lift lower down at 2.5 kHz and a "
                       "gentle +1 dB shelf at about 8 kHz. 60 Hz, 18 dB/oct high-pass.",
           use_case="A starting point for relaxed presenting, music radio and late-night shows",
           source_type="Spoken voice",
           expected="A warm, smooth, unforced radio voice",
           curve=[bell(130, 2.0, 1.2), bell(350, -2.0, 1.2), bell(2500, 1.5, 1.2), high_shelf(8000, 1.0)],
           hp=(60, 18)),
    Preset("Radio Voice - Talk Radio", POD,
           description="Speech-first talk radio: filters at 120 Hz (18 dB/oct) and 8 kHz (12 dB/oct) focus the voice "
                       "on the range that matters for intelligibility, -2 dB around 300 Hz removes boxiness and "
                       "+3 dB around 2.5 kHz pushes the words forward. The narrower band also makes studio voices "
                       "easier to match with band-limited phone and remote contributors.",
           use_case="A starting point for talk shows, phone-in programmes and news-talk formats",
           source_type="Spoken voice",
           expected="A direct, intelligible voice with a focused, slightly narrow sound",
           warnings="Removes body and air on purpose; for music radio use the other Radio Voice presets.",
           curve=[bell(300, -2.0, 1.0), bell(2500, 3.0, 1.3)], hp=(120, 18), lp=(8000, 12)),
    Preset("Podcast Intelligibility", POD,
           description="Makes speech easier to follow in typical podcast listening (earbuds, phones, cars, "
                       "background noise): a 100 Hz, 18 dB/oct high-pass, a broad -2.5 dB cut around 300 Hz to "
                       "unmask the words, and lifts of +2 dB around 1.6 kHz and +3 dB around 3.2 kHz that form a "
                       "plateau across the range where hearing is most sensitive and consonants carry much of their "
                       "information.",
           use_case="A starting point for interview and conversation podcasts listened to on the go",
           source_type="Spoken voice",
           expected="Speech that remains intelligible at low volume and over background noise",
           warnings="On already bright voices the 3 kHz lift can become tiring; lower the Scale.",
           curve=[bell(300, -2.5, 1.5), bell(1600, 2.0, 1.0), bell(3200, 3.0, 1.0)], hp=(100, 18)),
    Preset("Podcast Intelligibility - Small Speakers", POD,
           description="For content heard mostly on phone and laptop speakers, which reproduce little below about "
                       "150-200 Hz: a 150 Hz, 18 dB/oct high-pass removes energy those speakers cannot play anyway "
                       "(it only uses headroom), -2 dB around 350 Hz reduces the boxy region small drivers "
                       "exaggerate, and +2 dB around 1.6 kHz with +2.5 dB around 3.2 kHz move the voice's energy to "
                       "where small drivers are efficient and hearing is most sensitive.",
           use_case="A starting point for social-media clips and short-form video voice tracks",
           source_type="Spoken voice",
           expected="A voice that sounds clear and present on small speakers",
           warnings="Sounds thin on full-range headphones and speakers; treat it as a delivery-specific version.",
           curve=[bell(350, -2.0, 1.2), bell(1600, 2.0, 1.0), bell(3200, 2.5, 1.0)], hp=(150, 18)),
    Preset("Podcast Intelligibility - Remote Guest", POD,
           description="For remote guests recorded over video-call software or with laptop and headset microphones. "
                       "Such recordings are often boxy (cut by 2.5 dB around 450 Hz) and dull in the articulation "
                       "range (+3 dB around 2.5 kHz, about +2 dB around 5 kHz), while the extremes carry mostly "
                       "noise and codec artefacts, so a 120 Hz, 18 dB/oct high-pass and a 12 kHz, 12 dB/oct low-pass "
                       "narrow the band.",
           use_case="A starting point for remote interview guests and call-in contributions",
           source_type="Spoken voice, remote or VoIP recording",
           expected="A remote guest who sounds clearer and closer to the studio voices",
           warnings="EQ cannot restore detail removed by low-bitrate codecs; it only rebalances what is there.",
           curve=[bell(450, -2.5, 1.2), bell(2500, 3.0, 1.2), bell(5000, 1.5, 1.0)], hp=(120, 18), lp=(12000, 12)),
    Preset("Speech Warmth", POD,
           description="Adds warmth to speech without losing intelligibility: +2.5 dB around 150 Hz (1.2 octaves "
                       "wide) for body, -1 dB around 400 Hz so the extra warmth does not turn into boxiness, and a "
                       "small +1 dB around 3 kHz so articulation keeps pace with the fuller low end. 60 Hz, "
                       "12 dB/oct high-pass.",
           use_case="A starting point for speakers who sound thin or cold, for example in interviews and lectures",
           source_type="Spoken voice",
           expected="A warmer, fuller voice that remains clear",
           warnings="In boomy rooms or on close-miked voices the low lift adds mud; try Dialogue Cleanup first.",
           curve=[bell(150, 2.5, 1.2), bell(400, -1.0, 1.0), bell(3000, 1.0, 1.5)], hp=(60, 12)),
    Preset("Speech Warmth - Thin Mic", POD,
           description="For thin-sounding sources such as laptop, headset and phone microphones: +3 dB around 180 Hz "
                       "and about +1.5 dB around 400 Hz rebuild some of the body that small capsules miss, and a "
                       "-2 dB shelf at about 8 kHz softens the brittle top they often have. The 80 Hz, 12 dB/oct "
                       "high-pass avoids lifting noise below what such microphones capture.",
           use_case="A starting point for voices recorded on built-in, headset or phone microphones",
           source_type="Spoken voice, small or built-in microphone",
           expected="A rounder, less brittle voice",
           warnings="EQ can only boost what was recorded: if the microphone captured almost nothing below 200 Hz, "
                    "the low lift mainly raises noise.",
           curve=[bell(180, 3.0, 1.5), bell(400, 1.0, 1.0), high_shelf(8000, -2.0)], hp=(80, 12)),
    Preset("Speech Definition", POD,
           description="Sharpens articulation with two separate lifts: +2.5 dB around 2 kHz, where many vowel "
                       "formants and consonant cues sit, and +2 dB around 4.5 kHz for the attack of consonants such "
                       "as t, k and p. -2 dB around 300 Hz removes the low-mid masking that blurs them. 90 Hz, "
                       "18 dB/oct high-pass.",
           use_case="A starting point for mumbled, soft-spoken or fast speech",
           source_type="Spoken voice",
           expected="Crisper, more articulate speech",
           curve=[bell(300, -2.0, 1.0), bell(2000, 2.5, 1.0), bell(4500, 2.0, 1.0)], hp=(90, 18)),
    Preset("Dialogue Cleanup", POD,
           description="Removes what is not dialogue: a 100 Hz, 24 dB/oct high-pass for rumble, wind and handling "
                       "noise, a 12 kHz, 12 dB/oct low-pass for hiss above the useful speech range, and -2.5 dB "
                       "around 250 Hz for room boom and low-mid build-up. No boosts: a neutral cleanup to apply "
                       "before any tonal shaping.",
           use_case="A starting point for location dialogue, interviews and field recordings",
           source_type="Dialogue, location recording",
           expected="Cleaner dialogue with less rumble, boom and hiss",
           curve=[bell(250, -2.5, 1.2)], hp=(100, 24), lp=(12000, 12)),
    Preset("Dialogue Cleanup - HVAC Rumble", POD,
           description="For dialogue recorded with air conditioning, ventilation or distant traffic, whose noise is "
                       "concentrated in the low frequencies: a steep 120 Hz, 36 dB/oct high-pass plus -3 dB around "
                       "140 Hz reduces the rumble region more firmly than the main cleanup preset.",
           use_case="A starting point for interiors with ventilation noise and dialogue near busy roads",
           source_type="Dialogue, location recording",
           expected="Dialogue with much less low-frequency background noise",
           warnings="Steep filtering removes some warmth from deep voices; for bass voices lower the high-pass "
                    "towards 80-90 Hz. Tonal hum (50/60 Hz and harmonics) needs a dedicated notch or de-hum tool.",
           curve=[bell(140, -3.0, 1.0)], hp=(120, 36)),
    Preset("Dialogue Cleanup - Hiss Control", POD,
           description="For hissy recordings (high-gain preamps, older recorders, noisy wireless systems): a 9 kHz, "
                       "24 dB/oct low-pass removes the hiss above the main speech band and -2 dB around 6 kHz "
                       "softens the hiss that overlaps the voice. An 80 Hz, 12 dB/oct high-pass handles rumble.",
           use_case="A starting point for noisy dialogue and archive recordings",
           source_type="Dialogue, noisy recording",
           expected="Less audible hiss, at the cost of some air",
           warnings="Also removes air and some sibilance definition: the voice becomes duller. For strong noise use "
                    "a noise-reduction tool first.",
           curve=[bell(6000, -2.0, 1.0)], hp=(80, 12), lp=(9000, 24)),
    Preset("Telephone Voice", POD,
           description="A realistic narrowband telephone line for scripted calls, voicemails and phone conversations "
                       "in a production: 300 Hz and 3.4 kHz Butterworth filters (24 dB/oct) reproduce the classic "
                       "telephone pass band, and a +2 dB lift around 1.5 kHz adds the forward, slightly nasal "
                       "quality of a handset. Output is raised by 2 dB to roughly compensate the loudness lost to "
                       "band-limiting.",
           use_case="A starting point for phone calls in radio drama, film, games and adverts",
           source_type="Spoken voice",
           expected="A believable telephone voice",
           warnings="Removes most of the voice's body and air by design, which changes the level even with the 2 dB "
                    "output compensation; check it against the rest of the mix.",
           curve=[bell(1500, 2.0, 1.5)], hp=(300, 24), lp=(3400, 24), output_gain=2.0),
    Preset("Telephone Voice - Caller Cleanup", POD,
           description="For real phone-in callers on air: telephone audio contains little useful sound outside "
                       "roughly 300-3400 Hz, so 24 dB/oct filters at 250 Hz and 4 kHz remove hum, rumble and codec "
                       "noise without losing any of the voice. -2 dB around 500 Hz reduces the boxiness of many "
                       "handsets and +2.5 dB around 2 kHz improves intelligibility within the narrow band.",
           use_case="A starting point for phone-in callers and telephone interviews on air",
           source_type="Telephone or narrowband voice",
           expected="Cleaner, more intelligible callers",
           warnings="For band-limited sources only: on a full-range voice this works as a telephone effect.",
           curve=[bell(500, -2.0, 1.0), bell(2000, 2.5, 1.3)], hp=(250, 24), lp=(4000, 24)),
    Preset("Broadcast Presence", POD,
           description="Keeps a presenter on top of music beds, stings and ambience: +2 dB around 2 kHz and +2.5 dB "
                       "around 4 kHz form a broad plateau across the presence range, so the voice stays intelligible "
                       "with less level relative to the music, while -1.5 dB around 250 Hz and a 100 Hz, 18 dB/oct "
                       "high-pass leave the low end to the music.",
           use_case="A starting point for presenters and voice-over that must sit over music and effects",
           source_type="Spoken voice over music",
           expected="A voice that stays clearly on top of the music",
           curve=[bell(250, -1.5, 1.2), bell(2000, 2.0, 1.0), bell(4000, 2.5, 1.0)], hp=(100, 18)),
    Preset("Broadcast Presence - Sports Commentary", POD,
           description="For commentary over crowd noise and stadium ambience: a 150 Hz, 24 dB/oct high-pass and "
                       "-2 dB around 400 Hz remove the low and low-mid region where crowd rumble competes, and +4 dB "
                       "around 2.5 kHz with about +2.5 dB around 5 kHz keep the commentator intelligible over a loud "
                       "background.",
           use_case="A starting point for sports and live-event commentary",
           source_type="Spoken voice over crowd noise",
           expected="A commentator who cuts through a loud crowd",
           warnings="A strong presence boost: on a quiet studio voice it sounds harsh and thin.",
           curve=[bell(400, -2.0, 1.0), bell(2500, 4.0, 1.2), bell(5000, 2.0, 1.0)], hp=(150, 24)),

    # ===================================================================================== Instruments
    Preset("Electric Guitar", INST,
           description="Fits a distorted rhythm guitar into a full mix: a 90 Hz, 18 dB/oct high-pass leaves the low "
                       "end to bass and kick, -2.5 dB around 220 Hz removes mud, +1.5 dB around 1.8 kHz adds pick "
                       "definition, -1.5 dB around 4.5 kHz softens the harsh region of many distorted amps, and a "
                       "12 kHz, 12 dB/oct low-pass trims hiss and fizz above the useful range of a guitar speaker.",
           use_case="A starting point for distorted rhythm guitars in rock and metal mixes",
           source_type="Electric guitar, distorted",
           expected="Tighter, clearer rhythm guitars that leave room for bass and vocals",
           curve=[bell(220, -2.5, 1.0), bell(1800, 1.5, 1.0), bell(4500, -1.5, 1.0)], hp=(90, 18), lp=(12000, 12)),
    Preset("Electric Guitar - Lead", INST,
           description="For solos and lead lines that must sing above the band: +2 dB around 1 kHz and +2 dB around "
                       "2.5 kHz give a vocal-like midrange push, -2 dB around 250 Hz and a 120 Hz, 18 dB/oct "
                       "high-pass remove weight that would compete with the rhythm section, and a 10 kHz, 12 dB/oct "
                       "low-pass smooths the top.",
           use_case="A starting point for guitar solos and melodic lead lines",
           source_type="Electric guitar, lead",
           expected="A singing lead that sits in front without extra level",
           curve=[bell(250, -2.0, 1.0), bell(1000, 2.0, 1.0), bell(2500, 2.0, 1.0)], hp=(120, 18), lp=(10000, 12)),
    Preset("Electric Guitar - Clean Sparkle", INST,
           description="For clean electric guitar (chords, arpeggios, funk rhythm): +2 dB around 5 kHz and a +1.5 dB "
                       "shelf at about 10 kHz bring out string sparkle and pick detail, -1.5 dB around 300 Hz "
                       "removes woolly low mids, and an 80 Hz, 12 dB/oct high-pass cleans the bottom.",
           use_case="A starting point for clean and lightly driven electric guitars",
           source_type="Electric guitar, clean",
           expected="A brighter, more detailed clean guitar",
           curve=[bell(300, -1.5, 1.2), bell(5000, 2.0, 1.2), high_shelf(10000, 1.5)], hp=(80, 12)),
    Preset("Acoustic Guitar", INST,
           description="Strummed acoustic guitar in a band mix: a 100 Hz, 18 dB/oct high-pass and -2.5 dB around "
                       "200 Hz remove the boom of the body (the main air resonance of many acoustic guitars lies "
                       "near 100 Hz, and close microphones exaggerate the low mids), +2 dB around 5 kHz adds pick "
                       "and string definition and a +1.5 dB shelf at about 12 kHz adds sparkle.",
           use_case="A starting point for strummed acoustic guitar in pop, rock and country mixes",
           source_type="Acoustic guitar, strummed",
           expected="A bright, clear acoustic guitar that does not boom",
           warnings="Removes the body that a solo guitar needs; use Solo Fingerstyle for exposed playing.",
           curve=[bell(200, -2.5, 1.2), bell(5000, 2.0, 1.2), high_shelf(12000, 1.5)], hp=(100, 18)),
    Preset("Acoustic Guitar - Solo Fingerstyle", INST,
           description="For solo or exposed fingerstyle playing, where the body of the guitar should stay: only a "
                       "gentle 60 Hz, 12 dB/oct high-pass, -1.5 dB around 300 Hz for clarity, +1 dB around 3 kHz for "
                       "note definition and a +1.5 dB shelf at about 10 kHz for string detail.",
           use_case="A starting point for solo acoustic guitar and guitar-and-voice arrangements",
           source_type="Acoustic guitar, fingerpicked",
           expected="A full, natural guitar with clear note separation",
           curve=[bell(300, -1.5, 1.2), bell(3000, 1.0, 1.2), high_shelf(10000, 1.5)], hp=(60, 12)),
    Preset("Acoustic Guitar - Piezo Pickup", INST,
           description="Piezo under-saddle pickups often sound hard and quacky in the midrange and thin in the body. "
                       "-3 dB around 1.2 kHz reduces the quack region (commonly placed around 1-2 kHz), +2 dB around "
                       "180 Hz adds body, and -1.5 dB around 5 kHz with a 12 kHz, 12 dB/oct low-pass softens the "
                       "brittle, spiky top typical of piezo transducers. 70 Hz, 12 dB/oct high-pass for stage "
                       "rumble.",
           use_case="A starting point for acoustic guitars recorded or amplified through a piezo pickup",
           source_type="Acoustic guitar, piezo pickup",
           expected="A rounder, more natural pickup sound",
           warnings="Pickups and instruments vary widely; listen for where the quack is strongest and move the "
                    "points there.",
           curve=[bell(180, 2.0, 1.2), bell(1200, -3.0, 1.0), bell(5000, -1.5, 1.2)], hp=(70, 12), lp=(12000, 12)),
    Preset("Bass", INST,
           description="A general bass guitar starting point (DI or amplifier): +2 dB around 80 Hz for weight, "
                       "-2.5 dB around 250 Hz to remove the mud that clashes with guitars and keys, and +2 dB around "
                       "800 Hz for the growl and note definition that keep the bass audible on small speakers. A "
                       "35 Hz, 18 dB/oct high-pass removes energy below the low E string (about 41 Hz) that mostly "
                       "uses headroom.",
           use_case="A starting point for electric bass in rock, pop and funk",
           source_type="Bass guitar",
           expected="A solid, defined bass that translates to small speakers",
           warnings="For five-string basses (low B at about 31 Hz) lower the high-pass to about 25 Hz.",
           curve=[bell(80, 2.0, 1.0), bell(250, -2.5, 1.0), bell(800, 2.0, 1.0)], hp=(35, 18)),
    Preset("Bass - Defined Mids", INST,
           description="For a bass that disappears on phones, laptops or in dense mixes: +3 dB around 900 Hz (growl "
                       "and harmonics) and +2 dB around 2.5 kHz (string and pick attack) make the notes readable on "
                       "small speakers, while -2 dB around 250 Hz keeps the low mids clean. 40 Hz, 18 dB/oct "
                       "high-pass.",
           use_case="A starting point for bass that needs more definition rather than more low end",
           source_type="Bass guitar",
           expected="Clearly audible bass notes at any playback size",
           warnings="Brings out fret noise and string clank as well.",
           curve=[bell(250, -2.0, 1.0), bell(900, 3.0, 1.0), bell(2500, 2.0, 1.0)], hp=(40, 18)),
    Preset("Bass - 808 Sub", INST,
           description="For 808-style and synthesized sub basses: +2.5 dB around 50 Hz reinforces the sub "
                       "fundamental, a 25 Hz, 24 dB/oct high-pass removes inaudible energy below it that eats "
                       "headroom, and cuts at 250 Hz (-2.5 dB) and 600 Hz (-1.5 dB) keep the distortion and "
                       "harmonics of the 808 from clouding the low mids.",
           use_case="A starting point for 808 and sub-bass lines in hip-hop, trap and electronic music",
           source_type="808 or synth sub bass",
           expected="A deep, clean sub that leaves the low mids open",
           warnings="Check on full-range monitors or good headphones: small speakers cannot reproduce 50 Hz, and the "
                    "boost raises the peaks and reduces headroom.",
           curve=[bell(50, 2.5, 1.0), bell(250, -2.5, 1.0), bell(600, -1.5, 1.0)], hp=(25, 24)),
    Preset("Piano", INST,
           description="Grand or upright piano in a mix: a 50 Hz, 12 dB/oct high-pass removes rumble (the lowest "
                       "notes lose some fundamental, which on a piano is weak compared with its harmonics), -2 dB "
                       "around 250 Hz reduces the low-mid build-up of the soundboard, +1.5 dB around 3 kHz brings "
                       "out hammer attack and a +1.5 dB shelf at about 12 kHz adds air.",
           use_case="A starting point for acoustic piano in band and pop mixes",
           source_type="Acoustic piano",
           expected="A clearer, more open piano",
           warnings="For solo classical piano lower the high-pass to about 30 Hz or switch it off.",
           curve=[bell(250, -2.0, 1.2), bell(3000, 1.5, 1.2), high_shelf(12000, 1.5)], hp=(50, 12)),
    Preset("Piano - Upright Brighten", INST,
           description="Upright pianos recorded close in small rooms often sound boxy and dull: -3 dB around 400 Hz "
                       "removes boxiness, and +2.5 dB around 5 kHz with a +1 dB shelf at about 12 kHz add brightness "
                       "and clarity. 60 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for upright and home pianos",
           source_type="Upright piano",
           expected="A brighter, more open upright piano",
           curve=[bell(400, -3.0, 1.0), bell(5000, 2.5, 1.2), high_shelf(12000, 1.0)], hp=(60, 12)),
    Preset("Synth - Pad", INST,
           description="Makes room for a pad behind vocals and leads: a 150 Hz, 18 dB/oct high-pass and -2 dB around "
                       "300 Hz remove low and low-mid weight that would muddy the mix, -2 dB around 3 kHz carves "
                       "space for the presence region of the voice, and a +1.5 dB shelf at about 12 kHz keeps the "
                       "pad airy.",
           use_case="A starting point for pads, string patches and ambient beds in a song",
           source_type="Synthesizer pad",
           expected="A pad that fills the space without masking the vocal",
           warnings="Thins the pad when soloed; judge it in the mix. In ambient music where the pad is the main "
                    "element, use less.",
           curve=[bell(300, -2.0, 1.2), bell(3000, -2.0, 1.5), high_shelf(12000, 1.5)], hp=(150, 18)),
    Preset("Synth - Lead", INST,
           description="For monophonic synth leads that must cut through: +2.5 dB around 2 kHz and +1.5 dB around "
                       "5 kHz bring the lead forward, -1.5 dB around 400 Hz removes boxiness and a 200 Hz, 18 dB/oct "
                       "high-pass leaves the low end free.",
           use_case="A starting point for synth leads and hooks in electronic and pop music",
           source_type="Synthesizer lead",
           expected="A forward, cutting lead",
           warnings="Raise the high-pass for high leads and lower it for leads played in the lower octaves.",
           curve=[bell(400, -1.5, 1.0), bell(2000, 2.5, 1.2), bell(5000, 1.5, 1.0)], hp=(200, 18)),
    Preset("Synth - Bass", INST,
           description="For sawtooth and square synth basses, whose strong upper harmonics can sound buzzy against "
                       "vocals and guitars: -2 dB around 2.5 kHz and an 8 kHz, 12 dB/oct low-pass tame the buzz, "
                       "-2 dB around 350 Hz removes boxiness, and +1.5 dB around 70 Hz adds weight. 28 Hz, 24 dB/oct "
                       "high-pass.",
           use_case="A starting point for synth basslines in pop, synthwave and electronic music",
           source_type="Synthesizer bass",
           expected="A weighty synth bass that sits under the mix instead of buzzing over it",
           warnings="If the buzz is what makes the bass audible on small speakers, use less of the 2.5 kHz cut.",
           curve=[bell(70, 1.5, 1.0), bell(350, -2.0, 1.0), bell(2500, -2.0, 1.2)], hp=(28, 24), lp=(8000, 12)),
    Preset("Strings", INST,
           description="For string sections, real or sampled: -2 dB around 3 kHz softens the rosin and bow scratch "
                       "that turns harsh in close recordings and stacked sample layers, -1.5 dB around 300 Hz "
                       "reduces ensemble build-up in the low mids, and a +1.5 dB shelf at about 10 kHz adds air and "
                       "space. A 40 Hz, 12 dB/oct high-pass removes rumble only, keeping cellos and basses intact.",
           use_case="A starting point for orchestral and pop string sections",
           source_type="String section",
           expected="A smoother, airier string section",
           curve=[bell(300, -1.5, 1.2), bell(3000, -2.0, 1.0), high_shelf(10000, 1.5)], hp=(40, 12)),
    Preset("Strings - Solo Violin", INST,
           description="For a close-miked solo violin: about -2 dB around 2.8 kHz tames the nasal, piercing region "
                       "that close microphones exaggerate, +1 dB around 500 Hz supports the body, and a +1.5 dB "
                       "shelf at about 10 kHz keeps the air. A 150 Hz, 18 dB/oct high-pass sits below the violin's "
                       "lowest note (G3, about 196 Hz) to remove rumble and handling noise.",
           use_case="A starting point for solo violin in studio and live recordings",
           source_type="Violin",
           expected="A sweeter, less piercing violin",
           warnings="For viola (lowest note C3, about 131 Hz) lower the high-pass to about 100 Hz.",
           curve=[bell(500, 1.0, 1.0), bell(2800, -2.5, 0.8), high_shelf(10000, 1.5)], hp=(150, 18)),
    Preset("Brass", INST,
           description="For brass sections: -2 dB around 300 Hz for low-mid mud, -1.5 dB around 1.2 kHz for the "
                       "honky region that builds up when several horns play together, and +1.5 dB around 3.5 kHz for "
                       "bite and articulation. 80 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for horn sections in funk, soul, pop and big-band settings",
           source_type="Brass section",
           expected="A tighter, punchier horn section",
           curve=[bell(300, -2.0, 1.2), bell(1200, -1.5, 1.0), bell(3500, 1.5, 1.0)], hp=(80, 12)),
    Preset("Brass - Trumpet Smooth", INST,
           description="Trumpets and other bright brass can become piercing when close-miked or played loud: -3 dB "
                       "around 3 kHz and -1.5 dB around 7 kHz smooth the edge, +1 dB around 400 Hz adds a little "
                       "roundness, and a 150 Hz, 18 dB/oct high-pass removes rumble below the trumpet's range (its "
                       "lowest note sounds at about 165 Hz).",
           use_case="A starting point for solo trumpet, cornet and flugelhorn",
           source_type="Trumpet",
           expected="A rounder, less piercing trumpet",
           curve=[bell(400, 1.0, 1.0), bell(3000, -3.0, 1.0), bell(7000, -1.5, 1.0)], hp=(150, 18)),
    Preset("Brass - Low Brass Warmth", INST,
           description="For trombone, tuba, euphonium and horns: +2 dB around 150 Hz for a warm, solid foundation, "
                       "-1.5 dB around 600 Hz to reduce the honky, closed region and +1 dB around 2 kHz to keep the "
                       "articulation. A gentle 35 Hz, 12 dB/oct high-pass preserves the low notes of the tuba.",
           use_case="A starting point for low brass in orchestral, band and jazz settings",
           source_type="Low brass",
           expected="A warmer, fuller low brass sound",
           curve=[bell(150, 2.0, 1.2), bell(600, -1.5, 1.0), bell(2000, 1.0, 1.0)], hp=(35, 12)),
    Preset("Drums", INST,
           description="A drum bus starting point: +2 dB around 60 Hz for kick weight, -2 dB around 400 Hz to remove "
                       "the boxy low mids that accumulate from many microphones, +1.5 dB around 4 kHz for stick and "
                       "beater attack, and a +1.5 dB shelf at about 12 kHz for cymbal air. A 30 Hz, 12 dB/oct "
                       "high-pass removes sub rumble.",
           use_case="A starting point for a drum bus or a drum group",
           source_type="Drum kit, bus",
           expected="Punchier, clearer drums",
           curve=[bell(60, 2.0, 1.0), bell(400, -2.0, 1.2), bell(4000, 1.5, 1.2), high_shelf(12000, 1.5)],
           hp=(30, 12)),
    Preset("Drums - Vintage Dark", INST,
           description="A darker, rounder kit with an older character: an 8 kHz, 12 dB/oct low-pass removes modern "
                       "cymbal brightness, a broad +2 dB lift around 100 Hz adds roundness, a small +1.5 dB push "
                       "around 800 Hz adds midrange body and a -2 dB dip around 3.5 kHz softens the attack.",
           use_case="A starting point for retro, soul and lo-fi drum sounds",
           source_type="Drum kit, bus or overheads",
           expected="Warm, dark drums with a soft attack",
           warnings="Removes the top end deliberately; cymbals lose shimmer.",
           curve=[bell(100, 2.0, 1.3), bell(800, 1.5, 1.2), bell(3500, -2.0, 1.3)], hp=(40, 12), lp=(8000, 12)),
    Preset("Kick", INST,
           description="A rock or pop kick drum: +3 dB around 60 Hz for the low-end thump, about -3.5 dB around "
                       "350 Hz to remove the cardboard-like boxiness of the shell, +3 dB around 3.5 kHz for beater "
                       "attack so the kick is heard on small speakers, and a 30 Hz, 24 dB/oct high-pass for "
                       "sub-sonic energy.",
           use_case="A starting point for close-miked kick drums in rock and pop",
           source_type="Kick drum",
           expected="A punchy kick with a clear attack",
           curve=[bell(60, 3.0, 1.0), bell(350, -4.0, 1.0), bell(3500, 3.0, 1.0)], hp=(30, 24)),
    Preset("Kick - Sub Heavy", INST,
           description="For electronic and hip-hop kicks with long, deep tails: +3 dB around 45 Hz for sub weight, "
                       "-3 dB around 250 Hz to keep the body tight, and an 8 kHz, 12 dB/oct low-pass that removes "
                       "top-end noise and click such kicks usually do not need. A 22 Hz, 24 dB/oct high-pass "
                       "protects headroom.",
           use_case="A starting point for sampled and synthesized kicks in electronic and hip-hop production",
           source_type="Kick drum, electronic or sampled",
           expected="A deep, heavy kick with a tight body",
           warnings="Needs full-range monitoring to judge; check how the sub interacts with the bass.",
           curve=[bell(45, 3.0, 1.0), bell(250, -3.0, 1.0)], hp=(22, 24), lp=(8000, 12)),
    Preset("Kick - Metal Click", INST,
           description="A tight, clicky kick for fast double-kick playing: -5 dB around 300 Hz removes almost all "
                       "boxiness, about +4.5 dB around 4.5 kHz exaggerates the beater click so each hit is audible "
                       "in a dense mix, and +1 dB around 80 Hz keeps a little weight. A 45 Hz, 24 dB/oct high-pass "
                       "keeps the low end tight.",
           use_case="A starting point for metal and fast rock drumming",
           source_type="Kick drum",
           expected="A very defined, clicky kick that cuts through distorted guitars",
           warnings="Large cut and boost (about 5 dB each): a heavily processed sound that is not natural on its "
                    "own.",
           curve=[bell(80, 1.0, 1.0), bell(300, -5.0, 1.0), bell(4500, 5.0, 1.0)], hp=(45, 24)),
    Preset("Kick - Jazz Natural", INST,
           description="For open, resonant kicks in jazz, folk and acoustic music, where the drum's natural tone "
                       "should stay: light moves only, +1 dB around 80 Hz, -1.5 dB around 500 Hz for slight boxiness "
                       "and +1 dB around 2 kHz for a soft attack. A gentle 35 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for jazz, folk and acoustic kick drums",
           source_type="Kick drum, resonant",
           expected="A natural, round kick with a touch more definition",
           curve=[bell(80, 1.0, 1.2), bell(500, -1.5, 1.0), bell(2000, 1.0, 1.0)], hp=(35, 12)),
    Preset("Snare", INST,
           description="A balanced snare: +2 dB around 200 Hz for body, -2.5 dB around 600 Hz for the boxy, ringing "
                       "region, +2.5 dB around 4 kHz for stick crack and a +1.5 dB shelf at about 10 kHz for the "
                       "sizzle of the snare wires. An 80 Hz, 18 dB/oct high-pass removes kick spill.",
           use_case="A starting point for close-miked snare drums",
           source_type="Snare drum",
           expected="A full, crisp snare",
           curve=[bell(200, 2.0, 1.0), bell(600, -2.5, 1.0), bell(4000, 2.5, 1.0), high_shelf(10000, 1.5)],
           hp=(80, 18)),
    Preset("Snare - Fat Body", INST,
           description="A thicker, heavier snare: +3 dB around 180 Hz for body and depth, -2 dB around 700 Hz to "
                       "remove ring, and only +1 dB around 5 kHz so the attack stays soft. 70 Hz, 18 dB/oct "
                       "high-pass.",
           use_case="A starting point for deep snares, ballads and big-room rock",
           source_type="Snare drum",
           expected="A fat, deep snare",
           curve=[bell(180, 3.0, 1.0), bell(700, -2.0, 1.0), bell(5000, 1.0, 1.0)], hp=(70, 18)),
    Preset("Snare - Crack and Snap", INST,
           description="A tight, cutting snare: -3 dB around 500 Hz removes boxiness, +3.5 dB around 3.5 kHz brings "
                       "out the crack and a +2 dB shelf at about 8 kHz adds snap and wire detail. A 120 Hz, "
                       "18 dB/oct high-pass removes body and kick spill.",
           use_case="A starting point for funk, pop-punk and tight modern snares",
           source_type="Snare drum",
           expected="A bright, snappy snare that cuts through",
           warnings="Thins the drum noticeably; pair it with a fuller bottom or room microphone if the snare loses "
                    "weight.",
           curve=[bell(500, -3.0, 1.0), bell(3500, 3.5, 1.0), high_shelf(8000, 2.0)], hp=(120, 18)),
    Preset("Overheads", INST,
           description="Overheads used together with close microphones: a 100 Hz, 12 dB/oct high-pass leaves the low "
                       "end to the close kick and toms, -2 dB around 400 Hz removes boxiness, -1.5 dB around 3 kHz "
                       "softens cymbal harshness and a +2 dB shelf at about 12 kHz adds air and shimmer.",
           use_case="A starting point for overheads in a multi-microphone drum recording",
           source_type="Drum overheads",
           expected="Clean, airy overheads with smoother cymbals",
           warnings="In minimal setups where the overheads carry the whole kit, lower the high-pass to about 40 Hz.",
           curve=[bell(400, -2.0, 1.2), bell(3000, -1.5, 1.2), high_shelf(12000, 2.0)], hp=(100, 12)),
    Preset("Overheads - Cymbals Only", INST,
           description="Treats the overheads as cymbal microphones: a 300 Hz, 24 dB/oct high-pass removes almost all "
                       "drum body, -2 dB around 2.5 kHz softens harsh crashes and rides, and a +2 dB shelf at about "
                       "10 kHz adds shimmer.",
           use_case="A starting point when close microphones provide the drum sound and the overheads only add "
                    "cymbals",
           source_type="Drum overheads",
           expected="Clean, shimmering cymbals without drum spill",
           warnings="Removes almost all drum body; only for setups where the close microphones supply the drums.",
           curve=[bell(2500, -2.0, 1.0), high_shelf(10000, 2.0)], hp=(300, 24)),
    Preset("Percussion - Hand Drums", INST,
           description="Congas, bongos and djembe: +1.5 dB around 200 Hz brings out the tone of the open strokes, "
                       "-2 dB around 500 Hz removes the boxy shell sound and +2 dB around 5 kHz highlights slaps and "
                       "finger detail. 60 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for hand drums in Latin, African and pop percussion",
           source_type="Hand drums",
           expected="Toneful hand drums with clear slaps",
           curve=[bell(200, 1.5, 1.0), bell(500, -2.0, 1.0), bell(5000, 2.0, 1.2)], hp=(60, 12)),
    Preset("Percussion - Shakers and Tambourine", INST,
           description="Shakers, tambourines and other high percussion: a 400 Hz, 24 dB/oct high-pass removes "
                       "handling noise and low spill they do not need, -2 dB around 5 kHz softens the harsh, spitty "
                       "region and a +1.5 dB shelf at about 12 kHz keeps the shimmer.",
           use_case="A starting point for shakers, tambourines, cabasa and similar percussion",
           source_type="High percussion",
           expected="Smooth, shimmering percussion that sits in the background",
           curve=[bell(5000, -2.0, 1.0), high_shelf(12000, 1.5)], hp=(400, 24)),
    Preset("Percussion - Cajon", INST,
           description="Cajon: +2.5 dB around 90 Hz reinforces the bass tone of the centre hit, -3 dB around 400 Hz "
                       "removes the boxy plywood resonance, and +2 dB around 3.5 kHz brings out the snare-like slap "
                       "at the edge. 40 Hz, 18 dB/oct high-pass.",
           use_case="A starting point for cajon in acoustic and unplugged sets",
           source_type="Cajon",
           expected="A cajon with a deep bass tone and a crisp slap",
           curve=[bell(90, 2.5, 1.0), bell(400, -3.0, 1.0), bell(3500, 2.0, 1.0)], hp=(40, 18)),

    # ========================================================================================== Mixing
    Preset("Mix Clarity", MIX,
           description="A gentle clarity move for a mix bus or a group: wide, smooth changes of about -1.5 dB around "
                       "300 Hz, about +1 dB across the presence range and a light lift above 12 kHz. A 25 Hz, "
                       "12 dB/oct high-pass removes sub-sonic energy.",
           use_case="A starting point for mixes that sound slightly cloudy",
           source_type="Full mix or mix group",
           expected="A slightly clearer, more open mix with no obvious EQ character",
           curve=[bell(300, -1.5, 1.7), bell(3200, 1.0, 2.2), high_shelf(12000, 1.0)], hp=(25, 12)),
    Preset("Mix Clarity - Dense Arrangement", MIX,
           description="For dense arrangements where many parts overlap in the low mids: a firmer -2.5 dB cut "
                       "centred near 250 Hz (1.5 octaves wide), +1.5 dB around 2.5 kHz and a +1.5 dB shelf at about "
                       "8 kHz. 30 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for busy rock, pop and orchestral mixes that lack definition",
           source_type="Full mix or mix group",
           expected="A more defined, less congested mix",
           warnings="On sparse or thin mixes the low-mid cut removes warmth.",
           curve=[bell(250, -2.5, 1.5), bell(2500, 1.5, 1.5), high_shelf(8000, 1.5)], hp=(30, 12)),
    Preset("Mix Warmth", MIX,
           description="Two broad shelves: a smooth warmth of about +2 dB below 100 Hz, easing to +1 dB at 200 Hz, and "
                       "a gentle softening of about -1 dB from 10 kHz up. The result tilts the mix towards a fuller, "
                       "softer balance without an obvious EQ signature. A 20 Hz, 12 dB/oct high-pass keeps the warmth "
                       "from reaching sub-sonic content.",
           use_case="A starting point for mixes that sound cold, thin or slightly harsh",
           source_type="Full mix or mix group",
           expected="A warmer, rounder mix",
           curve=[low_shelf(200, 2.0), high_shelf(6000, -1.0)], hp=(20, 12)),
    Preset("Mix Warmth - Low-Mid Glow", MIX,
           description="Warmth concentrated in the low mids rather than in the bass: +2 dB centred near 250 Hz "
                       "(1.5 octaves wide) for body, and a slight -1 dB dip around 4 kHz so the mix feels fuller and "
                       "less forward. 25 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for lean, bright mixes that need body",
           source_type="Full mix or mix group",
           expected="A fuller, more embracing mix",
           warnings="The 250 Hz region is also where mud builds up: use it on lean mixes, not on thick ones.",
           curve=[bell(250, 2.0, 1.5), bell(4000, -1.0, 1.5)], hp=(25, 12)),
    Preset("Low-End Control", MIX,
           description="Tidies the low end of a mix or bus: a 30 Hz, 24 dB/oct high-pass removes sub-sonic energy, "
                       "-2 dB around 180 Hz (1.5 octaves wide) reduces low-mid build-up, and +1 dB around 60 Hz "
                       "keeps the punch of kick and bass once the build-up is gone.",
           use_case="A starting point for mixes with a woolly or undefined low end",
           source_type="Full mix, bass group or drum group",
           expected="A tighter, more defined low end",
           curve=[bell(60, 1.0, 1.0), bell(180, -2.0, 1.5)], hp=(30, 24)),
    Preset("Low-End Control - Boomy Room Mix", MIX,
           description="Mixes made in rooms with low-frequency problems often end up with a broad excess around "
                       "80-125 Hz, because the room hid it during mixing. A -3 dB cut centred near 100 Hz "
                       "(1.2 octaves wide) brings it back into balance, with a 25 Hz, 18 dB/oct high-pass for "
                       "sub-sonic cleanup.",
           use_case="A starting point for mixes that sound boomy on other systems",
           source_type="Full mix",
           expected="A cleaner low end that translates better",
           warnings="Confirm the problem on headphones or a second system first: if the excess is not in the mix, "
                    "this preset thins it.",
           curve=[bell(100, -3.0, 1.2)], hp=(25, 18)),
    Preset("High-End Detail", MIX,
           description="Adds detail and openness: +1.5 dB around 8 kHz (1.5 octaves wide) brings out texture and "
                       "transients, and a +1.5 dB shelf at about 14 kHz adds air.",
           use_case="A starting point for mixes that sound slightly dull or closed",
           source_type="Full mix or mix group",
           expected="A more detailed, open top end",
           warnings="Brings out hiss, sibilance and cymbal harshness that are already in the mix.",
           curve=[bell(8000, 1.5, 1.5), high_shelf(14000, 1.5)]),
    Preset("High-End Detail - Smooth", MIX,
           description="Detail without harshness: -1.5 dB around 3 kHz takes the edge off the upper mids while a "
                       "+2 dB shelf at about 10 kHz adds air, so the mix sounds more detailed but less aggressive.",
           use_case="A starting point for mixes that are both harsh and lacking air",
           source_type="Full mix or mix group",
           expected="A smoother yet more airy top end",
           curve=[bell(3000, -1.5, 1.2), high_shelf(10000, 2.0)]),
    Preset("Midrange Balance", MIX,
           description="For mixes that sound honky or congested in the middle: a very broad, smooth reduction of about "
                       "1.5 dB from roughly 400 Hz to 2.5 kHz, which recedes the midrange slightly without hollowing "
                       "it.",
           use_case="A starting point for mid-heavy mixes",
           source_type="Full mix or mix group",
           expected="A more relaxed, less congested midrange",
           curve=[bell(1000, -1.6, 3.6, 24)]),
    Preset("Midrange Balance - Hollow Mix Fix", MIX,
           description="The opposite problem: a scooped, hollow mix in which vocals and guitars feel distant. +2 dB "
                       "centred near 1 kHz, two octaves wide, restores body and focus to the midrange.",
           use_case="A starting point for mixes that sound scooped or distant",
           source_type="Full mix or mix group",
           expected="A fuller, more focused midrange",
           curve=[bell(1000, 2.0, 2.0)]),
    Preset("Mud Reduction", MIX,
           description="A focused -3 dB cut centred near 250 Hz (1.2 octaves wide), in the region often called mud "
                       "(roughly 200-400 Hz), where many instruments overlap and a mix loses definition. 30 Hz, "
                       "12 dB/oct high-pass.",
           use_case="A starting point for muddy mixes and groups",
           source_type="Full mix or mix group",
           expected="A clearer, more defined mix",
           curve=[bell(250, -3.0, 1.2)], hp=(30, 12)),
    Preset("Mud Reduction - Gentle Wide", MIX,
           description="The same goal with a softer hand: a smooth, wide reduction of about 2 dB at 250-400 Hz that "
                       "tapers to about -1 dB near 160 and 550 Hz, less noticeable than the focused version, which "
                       "suits mix buses and groups. 30 Hz, 12 dB/oct high-pass.",
           use_case="A starting point for slightly muddy mixes on the mix bus",
           source_type="Full mix or mix group",
           expected="A subtly cleaner mix",
           curve=[bell(300, -2.0, 1.8)], hp=(30, 12)),
    Preset("Presence", MIX,
           description="A broad +1.5 dB lift around 3.2 kHz (1.5 octaves wide) brings the whole mix forward, as if "
                       "the listener had moved closer.",
           use_case="A starting point for mixes that sound slightly distant",
           source_type="Full mix or mix group",
           expected="A more forward, immediate mix",
           warnings="Also brings forward harshness; avoid it on mixes that are already bright.",
           curve=[bell(3200, 1.5, 1.5)]),
    Preset("Presence - Forward Mix", MIX,
           description="For mixes that sound veiled or far away: +2.5 dB around 2.5 kHz and about +1.5 dB around "
                       "5 kHz lift presence more firmly, while -1 dB around 300 Hz removes some of the low-mid "
                       "weight that masks it.",
           use_case="A starting point for dull, distant or overly warm mixes",
           source_type="Full mix or mix group",
           expected="A noticeably more forward mix",
           warnings="A firm presence lift is tiring at high volume; check at different listening volumes.",
           curve=[bell(300, -1.0, 1.5), bell(2500, 2.5, 1.2), bell(5000, 1.0, 1.0)]),
    Preset("Stereo Bus - Mono Bass", MIX,
           description="Side-only high-pass at 120 Hz (18 dB/oct): the low frequencies of the side (stereo "
                       "difference) signal are removed, so content below roughly 100 Hz becomes mono while the "
                       "stereo image above is untouched. This keeps the low end focused and centred, and avoids the "
                       "problems wide bass causes on mono playback systems and in vinyl cutting.",
           use_case="A starting point for mix buses, wide synth basses and stereo sources with a wide low end",
           source_type="Stereo mix or stereo group",
           expected="A centred, focused low end with the same stereo width above it",
           warnings="Mid/side processing: only the side signal is filtered, so wide low-frequency effects (pads, "
                    "reverbs) narrow in the bass. A mono track has no side signal: the preset does nothing "
                    "there.",
           curve=[], hp=(120, 18), stereo="Side"),
    Preset("Stereo Bus - Mid Presence", MIX,
           description="Mid-only processing: +2 dB around 3.5 kHz and -1.5 dB around 250 Hz on the mid (sum) signal, "
                       "where the lead vocal, snare, bass and kick usually sit. Centre elements gain presence and "
                       "clarity while the sides are unchanged.",
           use_case="A starting point for mixes where the centre (usually the vocal) sounds buried",
           source_type="Stereo mix or stereo group",
           expected="A clearer, more present centre image",
           warnings="Mid/side processing: raising the mid presence makes the image slightly narrower in that range. "
                    "On a mono track the whole signal is processed.",
           curve=[bell(250, -1.5, 1.2), bell(3500, 2.0, 1.0)], stereo="Mid"),
    Preset("Stereo Bus - Side Air", MIX,
           description="Side-only +3 dB shelf at about 8 kHz: brightening only the stereo difference signal makes "
                       "the top of the mix sound wider and more open without changing centre elements such as the "
                       "lead vocal.",
           use_case="A starting point for mixes that sound narrow at the top",
           source_type="Stereo mix or stereo group",
           expected="A wider, more open top end with a stable centre",
           warnings="Mid/side processing: exaggerated side brightness can sound phasey, and the added width "
                    "disappears on mono playback. On a mono track the whole signal is brightened.",
           curve=[high_shelf(8000, 3.0)], stereo="Side"),

    # ======================================================================================= Mastering
    Preset("Gentle Tilt - Brighter", MAST,
           description="A very gentle spectral tilt around 1 kHz: +0.4 dB per octave, about +1.2 dB at 8 kHz and "
                       "about -1.3 dB at 100 Hz, a straight line over the whole spectrum. Tilting everything changes "
                       "the overall brightness of a master without emphasising any particular region.",
           use_case="A starting point for masters that sound slightly dark or heavy overall",
           source_type="Stereo master",
           expected="A slightly brighter, lighter overall balance",
           curve=[tilt(0.4, 1000)]),
    Preset("Gentle Tilt - Darker", MAST,
           description="The mirror image: -0.4 dB per octave around 1 kHz, about -1.2 dB at 8 kHz and about +1.3 dB at "
                       "100 Hz. It makes a master feel warmer and less bright without targeting any single region.",
           use_case="A starting point for masters that sound slightly bright, thin or fatiguing",
           source_type="Stereo master",
           expected="A slightly warmer, darker overall balance",
           warnings="The low end rises slightly; check that bass-heavy material does not become boomy.",
           curve=[tilt(-0.4, 1000)]),
    Preset("Air Enhancement", MAST,
           description="Adds a little air to a master: a +1.5 dB high shelf with its midpoint near 12 kHz "
                       "(two-octave transition).",
           use_case="A starting point for masters that sound slightly closed at the top",
           source_type="Stereo master",
           expected="A slightly more open, airy master",
           warnings="Lifts hiss and sibilance along with the air; small amounts work best.",
           curve=[high_shelf(12000, 1.5, 2.0)]),
    Preset("Air Enhancement - Silky Top", MAST,
           description="Extends only the very top octave: a steep high shelf centred near 16 kHz adds about +1 dB at "
                       "16 kHz and +1.5 dB at 20 kHz, and about -1 dB around 6-8 kHz makes the lift read as "
                       "silkiness rather than extra sibilance or hi-hat edge.",
           use_case="A starting point for masters that need air but are already present or slightly edgy",
           source_type="Stereo master",
           expected="A silkier, more extended top end without added edge",
           warnings="Content above 16 kHz is quiet in most material and inaudible to many listeners; judge it on "
                    "accurate monitoring.",
           curve=[high_shelf(16000, 2.5, 1.5), bell(7000, -1.0, 1.0)]),
    Preset("Low-End Balance - Add Weight", MAST,
           description="Adds weight to a lean master: a +1.5 dB low shelf with its midpoint near 90 Hz (two-octave "
                       "transition), and an 18 Hz, 12 dB/oct high-pass so the shelf does not also lift sub-sonic "
                       "content that only costs headroom.",
           use_case="A starting point for masters that sound thin or lack bass weight",
           source_type="Stereo master",
           expected="A fuller, weightier low end",
           warnings="Raises the low-frequency peaks and reduces headroom before a limiter.",
           curve=[low_shelf(90, 1.5, 2.0)], hp=(18, 12)),
    Preset("Low-End Balance - Tighten", MAST,
           description="For masters with an excessive or woolly low end: a -1.5 dB low shelf with its midpoint near "
                       "110 Hz and a 25 Hz, 18 dB/oct high-pass remove sub-sonic energy and some low-frequency "
                       "excess, which also frees headroom for the limiter.",
           use_case="A starting point for boomy or overly bass-heavy masters",
           source_type="Stereo master",
           expected="A tighter, cleaner low end with more headroom",
           curve=[low_shelf(110, -1.5, 2.0)], hp=(25, 18)),
    Preset("Midrange Correction - Honky", MAST,
           description="A broad -1.5 dB dip centred near 1 kHz (1.5 octaves wide) for masters with a honky, nasal or "
                       "congested midrange.",
           use_case="A starting point for masters whose midrange is too prominent",
           source_type="Stereo master",
           expected="A more relaxed midrange",
           curve=[bell(1000, -1.5, 1.5)]),
    Preset("Midrange Correction - Boxy", MAST,
           description="A -1.5 dB dip centred near 400 Hz (1.2 octaves wide) for masters with a boxy, cardboard-like "
                       "low midrange, often caused by many tracks sharing the same region.",
           use_case="A starting point for masters that sound boxy or closed",
           source_type="Stereo master",
           expected="A more open low midrange",
           curve=[bell(400, -1.5, 1.2)]),
    Preset("Midrange Correction - Harsh", MAST,
           description="A -1.5 dB dip centred near 3 kHz (1.2 octaves wide), in the range where hearing is most "
                       "sensitive and harshness is most tiring, for masters that are fatiguing at high volume.",
           use_case="A starting point for harsh or fatiguing masters",
           source_type="Stereo master",
           expected="A smoother, less tiring master",
           curve=[bell(3000, -1.5, 1.2)]),
    Preset("High-End Softening", MAST,
           description="A -1.5 dB high shelf with its midpoint near 8 kHz (two-octave transition) softens a bright "
                       "or edgy top end.",
           use_case="A starting point for masters that sound bright, brittle or sibilant",
           source_type="Stereo master",
           expected="A softer, smoother top end",
           curve=[high_shelf(8000, -1.5, 2.0)]),
    Preset("High-End Softening - Brittle Top", MAST,
           description="For a brittle, glassy top end: -1.5 dB around 4.5 kHz smooths the upper presence region, and "
                       "a steeper -2 dB shelf at about 12 kHz removes the glassy sheen while the range between them "
                       "is touched less than with the plain High-End Softening preset.",
           use_case="A starting point for masters with glassy or brittle highs",
           source_type="Stereo master",
           expected="A smoother, less brittle top end",
           curve=[bell(4500, -1.5, 1.0), high_shelf(12000, -2.0, 1.5)]),
    Preset("Broad Tonal Balance - Smile", MAST,
           description="Two gentle shelves make a smooth smile contour of about +1.2 dB in the bass and in the top "
                       "octaves relative to the midrange. A gentle version of the loudness-style curve for masters "
                       "that sound flat or mid-heavy at low listening volume.",
           use_case="A starting point for masters intended for quiet listening or that sound mid-heavy",
           source_type="Stereo master",
           expected="A fuller, brighter, more exciting balance",
           warnings="The bass part raises the peaks; leave headroom for the limiter.",
           curve=[low_shelf(110, 1.2), high_shelf(7000, 1.2)]),
    Preset("Broad Tonal Balance - Warm", MAST,
           description="Two broad shelves that meet in the midrange: about +2.5 dB below 120 Hz and about -2 dB "
                       "from 6 kHz up, with a smooth transition through the middle.",
           use_case="A starting point for masters that should sound warmer and softer overall",
           source_type="Stereo master",
           expected="A warmer, softer master",
           curve=[low_shelf(220, 2.6), high_shelf(3200, -2.2)]),
    Preset("Broad Tonal Balance - Mid Forward", MAST,
           description="A broad, smooth lift of about +1.5 dB at 2 kHz that stays above +0.5 dB from roughly 700 Hz to "
                       "5 kHz, bringing vocals and lead instruments forward in the master.",
           use_case="A starting point for masters where vocals and leads sit too far back",
           source_type="Stereo master",
           expected="A more forward, focused midrange",
           warnings="Can make dense masters more tiring; compare at matched loudness.",
           curve=[bell(2000, 1.5, 2.4)]),

    # ======================================================================================== Creative
    Preset("Telephone", CRE,
           description="An exaggerated cheap-handset telephone effect: very steep 48 dB/oct filters at 450 Hz and "
                       "2.8 kHz leave a narrow band, and a peak of about +4.5 dB around 1.1 kHz adds the honky, "
                       "resonant colour of a small earpiece. Output is raised 2.5 dB to compensate part of the lost "
                       "loudness.",
           use_case="A starting point for telephone and intercom effects on vocals, intros and breakdowns",
           source_type="Voice or any source",
           expected="A thin, honky, unmistakable telephone sound",
           warnings="Removes most of the spectrum by design, so the level drops even with the 2.5 dB output "
                    "compensation; check it against the mix.",
           curve=[bell(1100, 4.5, 1.2)], hp=(450, 48), lp=(2800, 48), output_gain=2.5),
    Preset("Telephone - Smartphone Speaker", CRE,
           description="A voice or sound played through a phone's loudspeaker: a 350 Hz, 24 dB/oct high-pass (little "
                       "below it survives a tiny driver), a 7 kHz, 24 dB/oct low-pass, +3 dB around 2.5 kHz for the "
                       "forward, slightly harsh resonance of small speakers, and -1.5 dB around 800 Hz. Wider and "
                       "more modern than the classic Telephone preset; output is raised 2.5 dB.",
           use_case="A starting point for video calls, voice messages and phones playing in a scene",
           source_type="Voice or music",
           expected="A small, thin, modern phone-speaker sound",
           warnings="Removes the low end by design, which lowers the level; output gain is raised 2.5 dB to "
                    "compensate partly.",
           curve=[bell(800, -1.5, 1.0), bell(2500, 3.0, 1.0)], hp=(350, 24), lp=(7000, 24), output_gain=2.5),
    Preset("Vintage Radio", CRE,
           description="Evokes an old valve radio heard through a small cabinet speaker: 24 dB/oct filters at 200 Hz "
                       "and 4.5 kHz narrow the band, and a broad midrange bump of about +3.5 dB at 1 kHz (still about "
                       "+2.5 dB at 600 Hz and 1.6 kHz) adds the boxy, nasal colour. Output is raised 1 dB.",
           use_case="A starting point for period radio effects in film, games, podcasts and music",
           source_type="Voice or music",
           expected="A warm, boxy, old-radio sound",
           warnings="Band-limiting lowers the level, mostly on bass-heavy music; output gain is raised 1 dB to "
                    "compensate partly.",
           curve=[bell(1000, 3.5, 2.1)], hp=(200, 24), lp=(4500, 24), output_gain=1.0),
    Preset("Vintage Radio - Distant AM", CRE,
           description="A weaker, more distant medium-wave broadcast: a narrower band (300 Hz to 3 kHz, 36 dB/oct) "
                       "and a stronger, narrower peak of +4 dB around 900 Hz, with +1.5 dB around 2 kHz for a little "
                       "extra nasal edge. Output is raised 2 dB.",
           use_case="A starting point for distant broadcasts, old newsreels and archive-style voice effects",
           source_type="Voice or music",
           expected="A thin, nasal, far-away radio sound",
           warnings="Removes most of the spectrum, so the level drops; output gain is raised 2 dB to compensate "
                    "partly.",
           curve=[bell(900, 4.0, 1.0), bell(2000, 1.5, 0.8)], hp=(300, 36), lp=(3000, 36), output_gain=2.0),
    Preset("Lo-Fi", CRE,
           description="A general lo-fi texture: a 6 kHz, 18 dB/oct low-pass removes the top, "
                       "a gentle 100 Hz, 12 dB/oct high-pass thins the bottom and +2 dB around 800 Hz gives a warm, "
                       "mid-forward, slightly dusty tone. Combine it with saturation or noise for a stronger effect.",
           use_case="A starting point for lo-fi beats, demo-style textures and background elements",
           source_type="Drums, keys, loops or full mix",
           expected="A softer, darker, nostalgic tone",
           curve=[bell(800, 2.0, 1.5)], hp=(100, 12), lp=(6000, 18)),
    Preset("Lo-Fi - Dusty Record", CRE,
           description="Suggests an old, worn record: a 150 Hz, 18 dB/oct high-pass and a 5 kHz, 24 dB/oct low-pass "
                       "narrow the band, +2.5 dB around 1.2 kHz adds a forward midrange and +1 dB around 250 Hz "
                       "keeps some warmth. Output is raised 1.5 dB.",
           use_case="A starting point for sample-based production and old-record intros",
           source_type="Music, loops or samples",
           expected="A narrow, warm, dusty sound",
           warnings="Removes much of the top and bottom, so the level drops noticeably; output gain is raised 1.5 dB "
                    "to compensate partly.",
           curve=[bell(250, 1.0, 1.0), bell(1200, 2.5, 1.2)], hp=(150, 18), lp=(5000, 24), output_gain=1.5),
    Preset("Lo-Fi - Worn Cassette", CRE,
           description="Suggests a worn cassette copy: the top is rolled off gradually (a -2 dB shelf at about 5 kHz "
                       "plus a 9 kHz, 12 dB/oct low-pass), and +1.5 dB around 100 Hz adds the slightly thick low end "
                       "often associated with tape. Subtler than the other Lo-Fi presets.",
           use_case="A starting point for nostalgic, softened textures on drums, keys and mixes",
           source_type="Any source",
           expected="A softer, slightly thick, dulled sound",
           curve=[bell(100, 1.5, 1.0), high_shelf(5000, -2.0, 2.0)], hp=(40, 12), lp=(9000, 12)),
    Preset("Narrow Band", CRE,
           description="Only one octave survives: very steep 48 dB/oct filters at 700 Hz and 1.4 kHz isolate the "
                       "core midrange, with a +2 dB lift at 1 kHz. Useful for filtered "
                       "intros, transitions and breakdowns, or to make a part sound remote. Output is raised 5 dB.",
           use_case="A starting point for filtered sections and transition effects (automate it in and out)",
           source_type="Any source",
           expected="A thin, focused, radio-like slice of the midrange",
           warnings="Removes most of the signal, so the level drops a lot (about 8 dB on pink noise); output gain is "
                    "raised 5 dB to compensate partly. Check the level when switching it in.",
           curve=[bell(1000, 2.0, 1.0)], hp=(700, 48), lp=(1400, 48), output_gain=5.0),
    Preset("Narrow Band - Upper Mids", CRE,
           description="Keeps only about two octaves of upper midrange: 48 dB/oct filters at 1 kHz and 4 kHz with "
                       "+3 dB around 2.5 kHz. Brighter and more piercing than Narrow Band, it suits risers, filtered "
                       "vocals and percussion effects. Output is raised 4 dB.",
           use_case="A starting point for risers, filtered vocals and percussion effects",
           source_type="Any source",
           expected="A thin, bright, piercing slice of sound",
           warnings="Removes most of the signal, so the level drops (about 5 dB on pink noise, more on bass-heavy "
                    "material); output gain is raised 4 dB. The 2.5 kHz lift can be harsh at high volume.",
           curve=[bell(2500, 3.0, 1.0)], hp=(1000, 48), lp=(4000, 48), output_gain=4.0),
    Preset("Thin Sound", CRE,
           description="Deliberately thin: a 400 Hz, 24 dB/oct high-pass removes body and weight, -2 dB around "
                       "800 Hz hollows the remaining low mids, and +2 dB around 3 kHz makes what is left edgy. "
                       "Useful to push a part into the background of a busy arrangement or for a small-sounding "
                       "contrast section. Output is raised 3 dB.",
           use_case="A starting point for contrast sections, background layers and lo-fi vocal effects",
           source_type="Any source",
           expected="A small, thin, edgy sound",
           warnings="Removes the low end almost completely, so the level drops noticeably; output gain is raised "
                    "3 dB to compensate partly.",
           curve=[bell(800, -2.0, 1.0), bell(3000, 2.0, 1.2)], hp=(400, 24), output_gain=3.0),
    Preset("Thin Sound - Gentle Lift-Off", CRE,
           description="A softer thinning designed as the starting position of a high-pass build-up: a 300 Hz "
                       "high-pass with a gentle 12 dB/oct slope and a small +1.5 dB lift around 2 kHz, so the part "
                       "keeps its energy while losing weight. Automate the high-pass frequency upwards for risers "
                       "and pre-drop build-ups. Output is raised 2 dB.",
           use_case="A starting point for build-ups and transitions in electronic and pop music",
           source_type="Full mix, drums or music groups",
           expected="A lighter, lifted sound that still feels energetic",
           warnings="Thinning a full mix lowers its level; output gain is raised 2 dB to compensate partly. The "
                    "gentle slope leaves some bass audible; use Thin Sound for a harder cut.",
           curve=[bell(2000, 1.5, 1.5)], hp=(300, 12), output_gain=2.0),
    Preset("Dark Sound", CRE,
           description="Very dark and muffled: a 3 kHz, 24 dB/oct low-pass removes brightness and air, and +2 dB "
                       "around 250 Hz thickens the low mids. Good for verses before a "
                       "bright chorus, for distant or behind-a-wall parts, or as the start of a filter sweep "
                       "(automate the low-pass frequency).",
           use_case="A starting point for muffled sections, intros and filter sweeps",
           source_type="Any source",
           expected="A dark, thick, muffled sound",
           warnings="Removes almost everything above about 4 kHz: not for parts that must stay intelligible or "
                    "bright.",
           curve=[bell(250, 2.0, 1.5)], lp=(3000, 24)),
    Preset("Dark Sound - Next Room", CRE,
           description="Music heard through a wall from the next room: walls block high frequencies far more than "
                       "low ones, so a steep 1 kHz, 36 dB/oct low-pass leaves only the bass and low mids, and +3 dB "
                       "around 120 Hz emphasises the thumping low end that carries through.",
           use_case="A starting point for party-next-door, outside-the-club and behind-the-door effects",
           source_type="Full mix or music",
           expected="A muffled, bass-heavy, distant sound",
           warnings="Removes almost everything above 1 kHz. On full mixes the bass lift keeps the loudness roughly "
                    "similar, but voices and leads become unintelligible by design.",
           curve=[bell(120, 3.0, 1.0)], lp=(1000, 36)),
    Preset("Bright Sound", CRE,
           description="An unmistakably bright tone: a +5 dB high shelf with its midpoint near 4 kHz (two-octave "
                       "transition), with a gentle 120 Hz, 12 dB/oct high-pass to lighten the bottom.",
           use_case="A starting point for bright effect parts, thin pads and contrast sections",
           source_type="Any source",
           expected="A much brighter, lighter sound",
           warnings="A +5 dB shelf lifts noise, sibilance and harshness; lower the Scale on sources that are "
                    "already bright.",
           curve=[high_shelf(4000, 5.0, 2.0)], hp=(120, 12)),
    Preset("Bright Sound - Crisp Edge", CRE,
           description="Crisp and cutting rather than just bright: +4 dB around 3 kHz for edge, a +4 dB shelf at "
                       "about 10 kHz for sizzle, and -3 dB around 250 Hz with a 150 Hz, 18 dB/oct high-pass to "
                       "remove weight.",
           use_case="A starting point for aggressive guitars, synths and effect vocals that must cut",
           source_type="Any source",
           expected="A crisp, edgy, cutting sound",
           warnings="Large boosts (4 dB): harsh on bright sources and at high volume.",
           curve=[bell(250, -3.0, 1.5), bell(3000, 4.0, 1.0), high_shelf(10000, 4.0)], hp=(150, 18)),
    Preset("Extreme Midrange", CRE,
           description="A drastic midrange focus: +8 dB centred near 1 kHz (1.2 octaves wide) with -6 dB shelves at "
                       "about 150 Hz (low) and 8 kHz (high). Everything outside the midrange recedes and the mids "
                       "honk forward. Output is lowered by 1.5 dB because on voices, whose energy is concentrated in "
                       "the midrange, the boost raises the loudness by about that much.",
           use_case="A starting point for special effects, sound design and exaggerated contrast sections",
           source_type="Any source",
           expected="A honky, aggressive, midrange-only sound",
           warnings="Very large moves (+8 dB, -6 dB): the character changes drastically and midrange peaks rise by up "
                    "to 8 dB, so watch the level when switching it in. Use with care at high volume.",
           curve=[bell(1000, 8.0, 1.2), low_shelf(150, -6.0, 2.0), high_shelf(8000, -6.0, 2.0)], output_gain=-1.5),
    Preset("Extreme Midrange - Megaphone", CRE,
           description="A megaphone or bullhorn voice: a 500 Hz, 48 dB/oct high-pass and a 4 kHz, 36 dB/oct low-pass "
                       "leave only the core speech band, and +7 dB around 2 kHz adds the hard, horn-like resonance. "
                       "Output is raised 2 dB because the band-limiting lowers the loudness of a voice.",
           use_case="A starting point for megaphone, loudspeaker-announcement and protest-crowd effects",
           source_type="Voice",
           expected="A harsh, horn-like megaphone voice",
           warnings="Large boost (+7 dB) and steep filters: the tone changes drastically and peaks around 2 kHz rise "
                    "by up to 7 dB, so check the level against the mix. Combine it with distortion for a more "
                    "convincing megaphone.",
           curve=[bell(2000, 7.0, 1.0)], hp=(500, 48), lp=(4000, 36), output_gain=2.0),

    # ======================================================================================= Technical
    Preset("High-Pass Cleanup - Subsonic 20 Hz", TECH,
           description="A very gentle 20 Hz, 12 dB/oct high-pass that removes sub-sonic energy (offset drift, "
                       "rumble, very low synthesis artefacts) while changing the lowest musical notes by less than "
                       "1 dB (about -0.7 dB at 31 Hz, -0.2 dB at 41 Hz). A safe default on almost any track or bus.",
           use_case="A starting point for any track, bus or master that may contain sub-sonic energy",
           source_type="Any source",
           expected="A cleaner low end and more headroom with no audible change to the music",
           curve=[], hp=(20, 12)),
    Preset("High-Pass Cleanup - Voice 80 Hz", TECH,
           description="An 80 Hz, 18 dB/oct high-pass, the usual starting point for speech and most singing: it "
                       "removes rumble, stand thumps, plosive energy and proximity build-up below the fundamental "
                       "range of most voices.",
           use_case="A starting point for vocals and speech",
           source_type="Voice",
           expected="Cleaner, tighter vocals without loss of body",
           warnings="For very deep voices lower the frequency to 60-70 Hz.",
           curve=[], hp=(80, 18)),
    Preset("High-Pass Cleanup - Non-Bass 150 Hz", TECH,
           description="A 150 Hz, 24 dB/oct high-pass for parts that have no role in the bass range of a dense mix "
                       "(many rhythm guitars, pads, backing vocals, percussion, effect returns). Removing their "
                       "low-frequency spill and rumble leaves the low end clear for kick and bass.",
           use_case="A starting point for non-bass parts in busy mixes",
           source_type="Guitars, keys, pads, backing vocals, percussion, effects",
           expected="A clearer low end in the full mix",
           warnings="Judge it in the mix, not solo: some parts sound thin on their own but better in context.",
           curve=[], hp=(150, 24)),
    Preset("Low-Pass Cleanup - Hiss 16 kHz", TECH,
           description="A 16 kHz, 12 dB/oct low-pass that gently removes hiss, preamp noise and high-frequency junk "
                       "above the range most instruments and voices need, while keeping the top octave largely "
                       "intact.",
           use_case="A starting point for noisy recordings, older samples and synth noise",
           source_type="Any source",
           expected="Slightly less hiss with minimal tonal change",
           curve=[], lp=(16000, 12)),
    Preset("Low-Pass Cleanup - Guitars 10 kHz", TECH,
           description="A 10 kHz, 18 dB/oct low-pass for sources whose useful content ends well below the top "
                       "octave, such as guitar amplifiers, amp simulations and many keys. It removes fizz, hiss and "
                       "harsh high-frequency artefacts and leaves room at the top for cymbals and vocal air.",
           use_case="A starting point for electric guitars, amp simulations and keys in a mix",
           source_type="Electric guitar, keys",
           expected="Smoother parts and a cleaner top end in the mix",
           curve=[], lp=(10000, 18)),
    Preset("Low-Pass Cleanup - Bass and Kick 5 kHz", TECH,
           description="A 5 kHz, 24 dB/oct low-pass for bass instruments and kick drums whose upper range only adds "
                       "string noise, hiss or spill: it focuses them on the low end and leaves the upper range to "
                       "other parts.",
           use_case="A starting point for bass guitar, synth bass and kick drums in dense mixes",
           source_type="Bass, kick drum",
           expected="A focused low end with less clutter at the top",
           warnings="Removes pick attack and beater click; skip it if the part relies on them to be heard.",
           curve=[], lp=(5000, 24)),
    Preset("Rumble Removal", TECH,
           description="A steep 40 Hz, 36 dB/oct high-pass that removes floor rumble, traffic, wind and stand "
                       "vibration below the musical range while leaving everything above about 55 Hz practically "
                       "unchanged (less than 0.1 dB).",
           use_case="A starting point for any recording with low-frequency rumble",
           source_type="Any source except sub-bass parts",
           expected="No rumble and no audible loss of music",
           warnings="Not for kick drums, bass, organ or synth parts that use content below 40 Hz.",
           curve=[], hp=(40, 36)),
    Preset("Rumble Removal - Handling Noise", TECH,
           description="For handheld microphones, boom poles and lavaliers, whose handling and cable noise extends "
                       "higher than room rumble: a 90 Hz, 24 dB/oct high-pass plus -2 dB around 125 Hz reduces "
                       "thumps and rubbing noise.",
           use_case="A starting point for handheld interviews, boom recordings and stage vocals",
           source_type="Voice, handheld or body-worn microphone",
           expected="Fewer thumps and less low-frequency handling noise",
           warnings="Thins deep voices; for bass voices lower the high-pass to about 70 Hz.",
           curve=[bell(125, -2.0, 1.0)], hp=(90, 24)),
    Preset("Rumble Removal - Traffic and HVAC", TECH,
           description="For recordings near traffic, lifts, ventilation or machinery, whose noise reaches up into "
                       "the low mids: a steep 70 Hz, 36 dB/oct high-pass plus -3 dB around 125 Hz (one octave wide) "
                       "reduces the rumble while keeping most of the source's body.",
           use_case="A starting point for location recordings of voices and instruments with low-frequency "
                    "background noise",
           source_type="Any source recorded on location",
           expected="Noticeably less rumble with most of the body kept",
           warnings="Bass instruments lose weight; for dialogue specifically see Dialogue Cleanup - HVAC Rumble.",
           curve=[bell(125, -3.0, 1.0)], hp=(70, 36)),
    Preset("Resonance Control - Low-Mid Ring", TECH,
           description="A single narrow cut, -5 dB at 250 Hz and about a third of an octave wide, as a template for "
                       "taming a ringing resonance such as a tom or snare ring, a room mode or a boxy cabinet. Hold "
                       "Alt and sweep the empty graph to hear where the ring is loudest, then drag the point there.",
           use_case="A starting point for narrow low-mid resonances in drums, rooms and cabinets",
           source_type="Any source with a ringing resonance",
           expected="A less ringy, more controlled sound",
           warnings="The 250 Hz position is only an example: resonances depend on the source and the room. Do not "
                    "apply it unchanged.",
           curve=[bell(250, -5.0, 0.35)]),
    Preset("Resonance Control - Harsh Upper Mids", TECH,
           description="Two neighbouring narrow cuts, about -4 dB at 3.15 kHz and -2.5 dB at 2.5 kHz, as a template for "
                       "upper-mid resonances that make a source piercing: microphone presence peaks, cymbal ring, "
                       "strained vocals or small-speaker resonances captured in a recording. The brightness around "
                       "them stays.",
           use_case="A starting point for narrow harshness in vocals, cymbals, guitars and strings",
           source_type="Any source with a harsh resonance",
           expected="A less piercing sound with the overall brightness kept",
           warnings="An example position only: find the actual resonance by ear (hold Alt and sweep the empty graph) "
                    "and move the points there.",
           curve=[bell(2512, -1.7, 0.35), bell(3162, -3.6, 0.35)]),
    Preset("Feedback Assistance - Vocal Monitor", TECH,
           description="Prepares a vocal monitor wedge for ringing out; it does not find feedback by itself. A "
                       "120 Hz, 18 dB/oct high-pass removes low-frequency energy that wedges reproduce poorly and "
                       "that feeds stage boom, and two narrow cuts of about -2.5 dB at 2.5 and 3.15 kHz sit where "
                       "vocal-microphone presence peaks and wedge horns often coincide. Raise the monitor gain until "
                       "a tone starts to ring, pull the peak that appears in the spectrum down by 3-6 dB, then "
                       "repeat.",
           use_case="A starting point for ringing out vocal monitor wedges",
           source_type="Vocal microphone into a monitor wedge",
           expected="More gain before feedback once the ringing tones have been pulled down",
           warnings="Feedback frequencies depend on the room, the microphone, the wedge and their positions: always "
                    "identify them by ear or on the spectrum. Cut narrowly and only as much as needed, since every "
                    "cut also changes the vocal sound.",
           curve=[bell(2512, -2.2, 0.35), bell(3162, -2.2, 0.35)], hp=(120, 18)),
    Preset("Feedback Assistance - Lectern Mic", TECH,
           description="Prepares a lectern or gooseneck speech microphone in a reverberant room for ringing out. "
                       "Speech needs little below about 150 Hz, so a 150 Hz, 24 dB/oct high-pass removes the "
                       "low-frequency room boom that often rings first with distant loudspeakers, and a cut of about "
                       "-2.5 dB from 250 to 315 Hz gives extra margin in the low-mid region where large rooms often "
                       "build up. Then ring out by ear: raise the gain, find the ringing tone, pull it down 3-6 dB.",
           use_case="A starting point for conference, church, school and lecture-hall speech microphones",
           source_type="Speech microphone in a reverberant room",
           expected="More usable gain for speech before feedback",
           warnings="Feedback frequencies are specific to each room and system; identify them by ear or on the "
                    "spectrum. Not for music sources.",
           curve=[bell(281, -2.6, 0.75, 24)], hp=(150, 24)),
    Preset("Feedback Assistance - Acoustic Guitar", TECH,
           description="Amplified acoustic guitars tend to feed back at the body's air resonance, usually somewhere "
                       "around 80-125 Hz, and in the low mids. Narrow cuts at 100 Hz (-4 dB) and 200 Hz (-2 dB) give "
                       "margin there, with a 60 Hz, 18 dB/oct high-pass for stage rumble. A soundhole cover is often "
                       "more effective than EQ at the main resonance.",
           use_case="A starting point for acoustic guitars with pickups or microphones on loud stages",
           source_type="Acoustic guitar, amplified",
           expected="More gain before low-frequency feedback",
           warnings="The resonance frequency differs from guitar to guitar; find the ringing tone by ear and move the "
                    "points. The cuts also thin the guitar's body.",
           curve=[bell(100, -3.8, 0.4), bell(200, -1.9, 0.4)], hp=(60, 18)),
    Preset("Room Correction - Bass Build-Up", TECH,
           description="A starting point for monitor correction in small rooms, which usually show strong "
                       "low-frequency build-up somewhere between roughly 40 and 120 Hz from room modes and boundary "
                       "gain: a broad -3 dB cut centred near 70 Hz. Real rooms have narrow peaks and dips at "
                       "room-specific frequencies, so measure the listening position (measurement microphone and "
                       "analysis software) and move the points to the measured peaks.",
           use_case="A starting point for studio and home-listening monitor chains",
           source_type="Monitor chain (not the mix)",
           expected="A less boomy monitoring low end, pending measurement",
           warnings="For the monitoring chain only, never on the mix itself. EQ can reduce peaks but cannot fill "
                    "room nulls: boosting a null only wastes amplifier power and headroom.",
           curve=[bell(70, -3.0, 1.0)]),
    Preset("Room Correction - Near-Wall Speakers", TECH,
           description="Loudspeakers placed close to a wall or in a corner gain low-frequency level from the "
                       "boundaries (in theory up to about +6 dB for one wall, more in a corner). A -3 dB low shelf "
                       "with its midpoint near 150 Hz compensates, similar in intent to the boundary (half-space) "
                       "settings found on many studio monitors.",
           use_case="A starting point for monitors that must stand close to a wall",
           source_type="Monitor chain (not the mix)",
           expected="A more neutral low end from speakers placed against or near a wall",
           warnings="For the monitoring chain only. Use the monitors' own boundary setting first if they have one, "
                    "and verify with a measurement.",
           curve=[low_shelf(150, -3.0, 2.0)]),
    Preset("Room Correction - Bright Room", TECH,
           description="Rooms with hard, reflective surfaces (or bright tweeters aimed straight at the listener) "
                       "make the top end sound exaggerated at the listening position: a -2 dB shelf with its "
                       "midpoint near 6 kHz as a starting point. Acoustic treatment is the real fix for reflections; "
                       "EQ only rebalances the overall tone.",
           use_case="A starting point for listening in untreated, reflective rooms",
           source_type="Monitor chain (not the mix)",
           expected="A less fatiguing high-frequency balance while monitoring",
           warnings="For the monitoring chain only: mixing through it makes mixes brighter to compensate. Verify "
                    "with a measurement.",
           curve=[high_shelf(6000, -2.0, 2.0)]),
]

# ================================================================================= Dynamic presets
# Dynamic bands act only while their condition holds (docs/MATHEMATICAL_MODEL.md section 9):
# - Auto: the band against its own level over the last seconds. Nothing to set: right for what comes in bursts
#   (sibilants, booming notes) at any recording level;
# - Relative: the band against its surroundings an octave away on either side, in dB, whatever the level: right
#   for resonances. A +12 dB resonance reads about +10 dB, ordinary material spreads by a few dB, so these
#   presets start 4 dB above and act fully at 10 dB;
# - Fixed: the level of the band in dBFS (a full-scale sine reads 0 dB). The threshold depends on the recording:
#   the value in a preset is a starting point and the warnings say how to set it.
# A band reaches its range at its centre frequency.
SET_THRESHOLD = ("The threshold is a level (dBFS) and only a starting point: drag its line on the spectrum so the band "
                 "acts on the problem only; the ring around the point shows when it does.")
DYNAMIC_PRESETS = [
    Preset("De-Esser - Male Voice", VOC,
           description="A dynamic cut centred at 5.5 kHz (Q 2.5) that acts when that band surges above its usual level, "
                       "as sibilants do, at any recording level; it reaches at most -6 dB at 5.5 kHz. Its times follow "
                       "single consonants by themselves. The region where sibilance sits differs from voice to voice "
                       "(roughly 4 to 7 kHz for many male voices).",
           use_case="Spoken or sung male voice with sharp 's' and 'sh' sounds",
           source_type="Male voice",
           expected="Sibilants reduced only while they occur; the rest of the voice untouched",
           warnings="Tune the frequency by ear (hold the middle button on the point to hear the band): a band below the "
                    "sibilance makes the voice lisp.",
           dynamics=[dynamic(5500, 2.5, -6.0, offset=4.0)]),
    Preset("De-Esser - Female Voice", VOC,
           description="A dynamic cut centred at 7.5 kHz (Q 2.5) that acts when that band surges above its usual level; "
                       "at most -6 dB at 7.5 kHz, with times that follow single consonants. Sibilance of higher voices "
                       "often sits higher (roughly 6 to 9 kHz) than that of male voices.",
           use_case="Spoken or sung female voice with sharp sibilants",
           source_type="Female voice",
           expected="Sibilants softened only while they occur",
           warnings="With heavy settings the voice can sound dull on every 's'.",
           dynamics=[dynamic(7500, 2.5, -6.0, offset=4.0)]),
    Preset("Vocal Clarity + De-Ess", VOC,
           description="A static clarity curve (about -2 dB at 250 Hz, one octave wide, and a broad +2 dB lift near "
                       "3.5 kHz) with a de-esser at 6.5 kHz (Q 2) that cuts up to 6 dB while that band surges, so the "
                       "presence lift does not make sibilants harsher.",
           use_case="Lead voice that needs clarity without extra sibilance",
           source_type="Voice",
           expected="Clearer articulation; sibilants held back while they occur",
           curve=[bell(250, -2.0, 1.0), bell(3500, 2.0, 1.4)], hp=(80, 18),
           dynamics=[dynamic(6500, 2.0, -6.0, offset=4.0)]),
    Preset("De-Esser - Gentle Wide", SING,
           description="A wide (Q 1.2), gentle sibilance control at 6.5 kHz: up to -4 dB while that band surges above "
                       "its usual level, at a soft ratio (2.5:1) and a little slower than usual, for a less audible action "
                       "on sustained singing.",
           use_case="Sung vocals where a narrow de-esser is too audible",
           source_type="Singing voice",
           expected="A smoother top end on bright passages without obvious ducking",
           dynamics=[dynamic(6500, 1.2, -4.0, offset=3.0, ratio=2.5, speed=0.7)]),
    Preset("Singer Harshness Tamer", SING,
           description="A dynamic cut at 3 kHz (Q 2), the region often called harsh or piercing in loud sung notes: up "
                       "to -4 dB while that band rises more than the rest of the voice does. Notes that are merely loud "
                       "are left as they are.",
           use_case="Belted or loud sung notes that turn piercing",
           source_type="Singing voice",
           expected="Piercing notes softened; the rest of the singing unchanged",
           dynamics=[dynamic(3000, 2.0, -4.0, offset=2.0)]),
    Preset("Nasal Resonance Control", SING,
           description="A narrow dynamic cut at 1 kHz (Q 4), a region often associated with a nasal tone: up to -4 dB "
                       "while the band stands more than 3 dB above its surroundings, whatever the level. A static cut "
                       "would thin the voice on every note; this one acts on the notes that ring.",
           use_case="Voices or instruments with a recurring nasal or honky resonance",
           source_type="Voice",
           expected="Less honk on the notes that excite it",
           warnings="Move the point to the actual frequency: hold the middle button on it to hear the band.",
           dynamics=[dynamic(1000, 4.0, -4.0, "Relative", 3.0)]),
    Preset("Podcast Sibilance Control", POD,
           description="A gentle speech curve (high-pass at 70 Hz, about -1.5 dB at 300 Hz, +1.5 dB near 4 kHz) with a "
                       "de-esser at 6 kHz (Q 2) that cuts up to 6 dB while that band surges above its usual level.",
           use_case="Podcast and voice-over speech",
           source_type="Spoken voice",
           expected="Intelligible speech with controlled sibilants",
           curve=[bell(300, -1.5, 1.2), bell(4000, 1.5, 1.5)], hp=(70, 18),
           dynamics=[dynamic(6000, 2.0, -6.0, offset=4.0)]),
    Preset("Broadcast Dynamic Mud Control", POD,
           description="A broad dynamic cut at 300 Hz (Q 1.5): up to -4 dB while the low mids rise more than the rest "
                       "of the voice, as they do when a speaker leans into the microphone (proximity effect). It moves "
                       "at half the usual speed, so the action stays smooth.",
           use_case="Speech with a varying distance to the microphone",
           source_type="Spoken voice",
           expected="A steadier low-mid balance as the speaker moves",
           hp=(60, 12),
           dynamics=[dynamic(300, 1.5, -4.0, offset=1.0, speed=0.5)]),
    Preset("Room Boom Control", POD,
           description="A narrow dynamic cut at 120 Hz (Q 4) for a room resonance (a mode) that makes some words or "
                       "notes boom: up to -6 dB while that band stands more than 2 dB above its surroundings. The "
                       "frequency of a room mode depends on the room's dimensions.",
           use_case="Voice or instruments recorded in a small room with a booming note",
           source_type="Room recordings",
           expected="The booming frequency tamed while it is excited",
           warnings="Move the point to the measured resonance; 120 Hz is only a common starting point.",
           dynamics=[dynamic(120, 4.0, -6.0, "Relative", 2.0)]),
    Preset("Acoustic Guitar Boom Control", INST,
           description="A dynamic cut at 110 Hz (Q 3), around the body resonance that close-miked acoustic guitars "
                       "often boom at: up to -6 dB while that band stands more than 2 dB above its surroundings, with a "
                       "gentle high-pass at 60 Hz.",
           use_case="Close-miked or piezo acoustic guitar",
           source_type="Acoustic guitar",
           expected="Low notes and strums without the body boom",
           hp=(60, 12),
           dynamics=[dynamic(110, 3.0, -6.0, "Relative", 2.0)]),
    Preset("Drum Ring Control", INST,
           description="A narrow dynamic cut at 220 Hz (Q 6) for a snare or tom that rings after each hit: up to -6 dB "
                       "while the ring stands more than 2 dB above its surroundings; the release follows the decay. Drum "
                       "tuning sets the actual ring frequency.",
           use_case="Snare or toms with a sustained ring",
           source_type="Drums",
           expected="Shorter ring, attack of the hit preserved",
           warnings="Tune the frequency on the ring itself: hold the middle button on the point to hear the band.",
           dynamics=[dynamic(220, 6.0, -6.0, "Relative", 2.0)]),
    Preset("Electric Guitar Fizz Control", INST,
           description="A wide dynamic cut at 5 kHz (Q 1.5) for the fizz of distorted guitars: up to -4 dB while that "
                       "band is louder than the rest of the guitar makes likely, so palm-muted parts keep their bite and "
                       "sustained chords lose the fizz.",
           use_case="Distorted electric guitars",
           source_type="Electric guitar",
           expected="Less fizz on sustained chords",
           dynamics=[dynamic(5000, 1.5, -4.0, offset=1.0)]),
    Preset("Piano Low-Mid Resonance", INST,
           description="A dynamic cut at 250 Hz (Q 4) for the low-mid notes of a piano that build up in a small room or "
                       "a close microphone: up to -4 dB while the band stands more than 3 dB above its surroundings.",
           use_case="Upright or close-miked piano",
           source_type="Piano",
           expected="An even low-mid balance across the keyboard",
           dynamics=[dynamic(250, 4.0, -4.0, "Relative", 3.0)]),
    Preset("Mix Bus Harshness Control", MIX,
           description="A broad, gentle dynamic cut at 3.2 kHz (Q 1.5): up to -3 dB at 2:1 while that band rises more "
                       "than the rest of the mix, at half the usual speed, for dense sections that turn harsh while "
                       "merely loud ones stay as they are.",
           use_case="Mix bus or group bus",
           source_type="Full mix",
           expected="Harsh sections eased, the others untouched",
           dynamics=[dynamic(3200, 1.5, -3.0, ratio=2.0, offset=2.0, speed=0.5)]),
    Preset("Mix Bus Low-End Boom Control", MIX,
           description="A broad dynamic cut at 90 Hz (Q 1.2): up to -3 dB while the low end surges above its usual level "
                       "(bass notes or kicks that boom).",
           use_case="Mix bus with an uneven low end",
           source_type="Full mix",
           expected="Booming notes held back, the rest of the low end kept",
           dynamics=[dynamic(90, 1.2, -3.0, offset=1.0)]),
    Preset("De-Esser - Mid Only (Stereo Bus)", MIX,
           description="A de-esser at 7 kHz (Q 2) on the mid signal only: it detects and cuts the centre of a stereo bus, "
                       "where a lead voice usually sits, so wide cymbals and reverbs in the sides are not ducked by the "
                       "voice's sibilants. Up to -5 dB while that band of the mid surges above its usual level.",
           use_case="Stereo vocal bus, or a mix with a centred lead voice",
           source_type="Stereo bus",
           expected="Sibilants of the centred voice reduced; the sides untouched",
           dynamics=[dynamic(7000, 2.0, -5.0, offset=4.0, placement="Mid")]),
    Preset("Sidechain Vocal Unmasking", MIX,
           description="For a music or instrument bus with the lead vocal routed to the sidechain input: a broad "
                       "cut at 3 kHz (Q 1) of up to 4 dB while the vocal's own 3 kHz band is above -27 dBFS, so the "
                       "music makes room in the presence region only while the singer sings.",
           use_case="Music bed or instrument bus under a lead vocal",
           source_type="Music bus with vocal sidechain",
           expected="The vocal stays clear without a static cut in the music",
           warnings="Needs the vocal on the sidechain input. Set the threshold just below the vocal's usual level in "
                    "that band: drag its line on the spectrum until the ring around the point follows the voice.",
           dynamics=[dynamic(3000, 1.0, -4.0, "Fixed", -27.0, speed=0.5, sidechain=True)]),
    Preset("Sidechain Kick Over Bass", MIX,
           description="For a bass track with the kick drum routed to the sidechain input: a cut at 60 Hz (Q 1.5) of "
                       "up to 6 dB while the kick's 60 Hz band is above -21 dBFS (1 ms attack, 100 ms release), so the "
                       "kick's low end is not masked by the bass on every hit.",
           use_case="Bass guitar or synth bass under a kick drum",
           source_type="Bass with kick sidechain",
           expected="A clearer kick; the bass dips only while the kick sounds",
           warnings="Needs the kick on the sidechain input; set the threshold to the kick's level.",
           dynamics=[dynamic(60, 1.5, -6.0, "Fixed", -21.0, times=(1.0, 100.0), sidechain=True)]),
    Preset("Mastering Dynamic Harshness", MAST,
           description="A subtle, wide dynamic cut at 3.5 kHz (Q 1.2): at most -2 dB, at a very soft ratio and slowly, "
                       "while that band rises more than the rest of the master, so harsh moments are eased without a "
                       "static tonal change.",
           use_case="Final stereo mix that gets harsh in loud passages",
           source_type="Stereo master",
           expected="Harsh passages eased; tonal balance otherwise unchanged",
           dynamics=[dynamic(3500, 1.2, -2.0, ratio=1.7, offset=2.0, speed=0.4)]),
    Preset("Mastering Dynamic Sibilance (Mid)", MAST,
           description="A gentle de-esser for a finished mix on the mid signal: 7 kHz, Q 2, at most -2.5 dB while that "
                       "band of the mid surges above its usual level. The sides, where cymbals and reverbs often "
                       "spread, are not touched.",
           use_case="Masters with prominent sibilance in the lead voice",
           source_type="Stereo master",
           expected="Sibilance eased without dulling the stereo top end",
           dynamics=[dynamic(7000, 2.0, -2.5, offset=4.0, ratio=2.5, placement="Mid")]),
    Preset("Mastering Side Low-End Control", MAST,
           description="A wide dynamic cut at 100 Hz (Q 0.8) on the side signal: up to -4 dB while the low end of the "
                       "sides exceeds -27 dBFS, keeping low frequencies mostly in the centre (a common practice for mono "
                       "compatibility and for vinyl) without a static side high-pass.",
           use_case="Stereo masters with wide, uneven low end",
           source_type="Stereo master",
           expected="A steadier, more centred low end",
           warnings=SET_THRESHOLD,
           dynamics=[dynamic(100, 0.8, -4.0, "Fixed", -27.0, placement="Side")]),
    Preset("Feedback Ring Guard", TECH,
           description="A very narrow (Q 12), deep dynamic cut at 2.5 kHz for a known ring frequency of a live speech "
                       "system: up to -9 dB while that band stands more than 6 dB above its surroundings, as a ringing "
                       "tone does.",
           use_case="Live speech reinforcement with one known ring frequency",
           source_type="Live microphone",
           expected="The ring caught as it starts, speech otherwise unchanged",
           warnings="It protects one frequency only: set it to the ring frequency found while ringing out the system "
                    "(the spectrum shows it). It is not a substitute for proper gain structure.",
           dynamics=[dynamic(2500, 12.0, -9.0, "Relative", 6.0)]),
    Preset("Dynamic Air Boost", CRE,
           description="Air only where it is missing: a wide band at 12 kHz (Q 1) lifts by up to 3 dB while that band "
                       "lies well below its surroundings and gives the lift back as it catches up with them, so dull "
                       "passages get air and bright ones are left alone.",
           use_case="Material whose top end varies from dull to bright",
           source_type="Voice, instruments or mix",
           expected="More consistent air across passages",
           dynamics=[dynamic(12000, 1.0, -3.0, "Relative", -7.0, times=(20.0, 300.0), gain=3.0)]),
    Preset("Dynamic Presence Boost", CRE,
           description="Presence only where it is missing: a band at 3 kHz (Q 1.2) lifts by up to 3 dB while it lies "
                       "well below its surroundings (for example when a singer turns away from the microphone) and "
                       "gives the lift back as it returns, with slow ballistics.",
           use_case="Voices or instruments whose presence comes and goes",
           source_type="Voice or instruments",
           expected="Steadier presence without boosting passages that already have it",
           dynamics=[dynamic(3000, 1.2, -3.0, "Relative", -7.0, times=(20.0, 300.0), gain=3.0)]),
]
PRESETS += DYNAMIC_PRESETS

# ================================================================================ Spectral presets
# Inside the band only the frequencies that stand out from the octave around them move, each on its own.
SPECTRAL_PRESETS = [
    Preset("Smooth Voice - Spectral", VOC,
           description="A wide region around 3.2 kHz (Q 0.5) in which only the frequencies that stand at least 7 dB above "
                       "the octave around them are held back, a sixth of an octave wide each, by up to 5 dB. The presence "
                       "of the voice stays; the single edges that sting come down.",
           use_case="Spoken or sung voices with an edge that moves with every vowel",
           source_type="Voice",
           expected="A smoother voice that is not duller",
           dynamics=[dynamic(3200, 0.5, -5.0, offset=3.0, spectral="1/6 Octave")]),
    Preset("Whistling S - Spectral", VOC,
           description="For the whistle inside a sibilant: around 7 kHz (Q 1), a narrow tone that rises out of the noise of "
                       "an 's' is cut by up to 10 dB, a sixth of an octave around it, wherever it appears. The noise of "
                       "the 's' itself is left alone; an ordinary de-esser does the opposite.",
           use_case="Voices that whistle on 's', gaps between the teeth, some condenser microphones",
           source_type="Voice",
           expected="No whistle, sibilants otherwise as they were",
           warnings="If the whole 's' is too loud, use one of the de-essers instead, or both.",
           dynamics=[dynamic(7000, 1.0, -10.0, offset=1.0, spectral="1/6 Octave")]),
    Preset("Singer Resonances - Spectral", SING,
           description="From about 500 Hz to 5 kHz (centre 1.6 kHz, Q 0.4), notes on which one overtone stands more than "
                       "10 dB above the octave around it are evened by up to 5 dB, a sixth of an octave around that "
                       "overtone only.",
           use_case="Close-miked singing with notes that ring in the nose, the room or the microphone",
           source_type="Singing voice",
           expected="Notes that sit at the same distance; the timbre unchanged",
           dynamics=[dynamic(1600, 0.4, -5.0, offset=6.0, spectral="1/6 Octave")]),
    Preset("Room Resonances - Spectral", POD,
           description="Between about 100 and 600 Hz (centre 250 Hz, Q 0.5), the narrow resonances of a small room are "
                       "held back while they ring, a twelfth of an octave wide each, by up to 6 dB. Nothing has to be "
                       "measured first.",
           use_case="Voices recorded in an untreated small room",
           source_type="Room recordings",
           expected="Less boxiness and boom, with the body of the voice kept",
           hp=(60, 12),
           dynamics=[dynamic(250, 0.5, -6.0, offset=5.0, spectral="1/12 Octave")]),
    Preset("Guitar Resonances - Spectral", INST,
           description="For the whistling and rattling overtones of guitars around 2.5 kHz (Q 0.5): each one that stands "
                       "out is reduced by up to 5 dB, a twelfth of an octave wide.",
           use_case="Acoustic or distorted guitars with overtones that poke out",
           source_type="Guitar",
           expected="An even top register without losing the pick",
           dynamics=[dynamic(2500, 0.5, -5.0, offset=3.0, spectral="1/12 Octave")]),
    Preset("Cymbal Smoother - Spectral", INST,
           description="Around 8 kHz (Q 0.6), the ringing pitches inside cymbals and hi-hats are reduced by up to 5 dB "
                       "while they stand out, a sixth of an octave around each; the noise that makes the shimmer stays.",
           use_case="Overheads, hi-hats, bright drum loops",
           source_type="Cymbals",
           expected="Less metallic ringing, the same air",
           dynamics=[dynamic(8000, 0.6, -5.0, offset=1.0, spectral="1/6 Octave")]),
    Preset("Room for the Voice - Spectral", MIX,
           description="For a music bus with the voice routed to the sidechain input: from about 700 Hz to 7 kHz (centre "
                       "2.2 kHz, Q 0.35), the music gives way by up to 5 dB only at the frequencies where the voice is at "
                       "that moment, a third of an octave wide.",
           use_case="Music under a voice that has to be understood",
           source_type="Music bus with vocal sidechain",
           expected="The voice in front, the music almost as full as before",
           warnings="Needs the voice on the sidechain input. Drag the line over the spectrum to just below the level of the "
                    "voice.",
           dynamics=[dynamic(2200, 0.35, -5.0, "Fixed", -48.0, spectral="1/3 Octave", sidechain=True)]),
    Preset("Mix Smoother - Spectral", MIX,
           description="A very wide region (centre 2.8 kHz, Q 0.35) in which whatever stands out is eased by up to 3 dB at "
                       "2:1, a third of an octave around it.",
           use_case="Dense mixes with something always poking out",
           source_type="Full mix",
           expected="A calmer upper midrange at the same brightness",
           dynamics=[dynamic(2800, 0.35, -3.0, offset=3.0, ratio=2.0, spectral="1/3 Octave")]),
    Preset("Master Polish - Spectral", MAST,
           description="The gentlest of them: from 500 Hz up (centre 3 kHz, Q 0.3), at most 2 dB at a soft ratio on "
                       "frequencies that stand at least 8 dB above their surroundings.",
           use_case="A finished mix that is a little rough",
           source_type="Stereo master",
           expected="The same master with its edges rounded",
           dynamics=[dynamic(3000, 0.3, -2.0, ratio=1.7, offset=4.0, spectral="1/3 Octave")]),
    Preset("Feedback Guard - Spectral", TECH,
           description="From about 300 Hz to 8 kHz (centre 1.6 kHz, Q 0.3): a tone that stands more than 16 dB above "
                       "everything around it, as feedback does when it starts, is cut by up to 12 dB, a twelfth of an "
                       "octave wide, wherever it appears.",
           use_case="Live speech with ring frequencies that are not known in advance",
           source_type="Live microphone",
           expected="Rings caught as they start; speech almost untouched",
           warnings="Held notes of singing or instruments look like feedback to it: use it on speech. It is not a "
                    "substitute for proper gain structure.",
           dynamics=[dynamic(1600, 0.3, -12.0, "Relative", 16.0, spectral="1/12 Octave")]),
]
PRESETS += SPECTRAL_PRESETS

if __name__ == "__main__":
    write_all(PRESETS)
