# Wake-word trainer

`train.sh` trains one [microWakeWord](https://github.com/OHF-Voice/micro-wake-word) model for a bot's name on the
Mac; the relay runs it for every new bot (`relay/src/wakeword.ts`, docs in
[relay/README.md](../../relay/README.md#bots-and-wake-words)). By hand:

```sh
tools/wakeword/train.sh --home /tmp/ww --name Kira --lang de --out /tmp/ww/out          # train
tools/wakeword/train.sh --home /tmp/ww --name Kira --lang de --out /tmp/ww/eval \
  --evaluate /tmp/ww/out/model.tflite                                                    # measure a model again
```

`model.json` in `--out` holds the operating point the device uses (`probability_cutoff`, `sliding_window_size`), the
measured quality and the full tables per window and cutoff.

## The stop word

The minis' "Stopp"/"stop" (firmware/openhomehub/README_BUILD.md, "Stop word") is trained with this recipe as a German
name; the English voices among the training voices say it in their own phonemes, so it learns "stop" too. A word
that listens only while the device speaks or rings gets looser limits than a wake word:

```sh
tools/wakeword/train.sh --home /tmp/ww --name Stopp --lang de --out /tmp/ww/stop --max-fa 2 --max-near 0.2
python3 tools/wakeword/embed_stop.py /tmp/ww/stop/model.tflite /tmp/ww/stop/model.json > firmware/openhomehub/stop_model.h
```

`embed_stop.py` writes the model and its operating point as a C header; the boards with echo cancelling build it in.
Measured on the held-out sets (December 2026): 57 % recall, 32 % in noise, 18 of 27 Mac voices, 1.9 false accepts per
hour, 18.5 % of near misses (window 20, cutoff 0.44). At the default limits the same model kept 40 % recall and 1 of 27
Mac voices.

## The recipe

Built on the microWakeWord training notebook (`notebooks/basic_training_notebook.ipynb` at the pinned commit
4665173) and the shape of the published models in
[esphome/micro-wake-word-models](https://github.com/esphome/micro-wake-word-models) (okay_nabu, hey_jarvis: MixedNet,
cutoff 0.97, window 5, 10 ms features). Kept from upstream: the MixedNet of okay_nabu's size, 3.2 s augmented clips
with the word ending 0.2 s before the end, 10-frame sliding copies of every positive, batch 128, learning rate 0.001
(for the first stage), negative class weight 20, best weights by `average_viable_recall`. The published models were trained by their
author on data this project cannot use (the notebook's negative feature sets, AudioSet, FMA and the MIT impulse
responses are non-commercial or unlicensed), so everything below is generated or permissively licensed.

| Part | What | Why |
| --- | --- | --- |
| Positives | 5,000 clips: Thorsten and Thorsten emotional (German), the LibriTTS-R generator (904 speakers, two mixed per clip) and VCTK (109); each voice says the name in its own espeak phonemes; speed 0.7-1.45, VITS noise 0.4-0.9 | a voice given another language's phonemes says something else (below) |
| Near misses | 3,000 clips of 100 variants with one or two sounds changed; a variant a listener would still hear as the name is left out (`synth.heard`) | the old generator trained the model to ignore "kˈiːʁaː" for Kira |
| Negatives | 9 h of LibriSpeech (dev-clean, dev-other) and 9 h of MLS German (dev) in 1.5 s pieces, random German and English sentences from the same voices, noise and music | |
| Augmentation | rooms by the image method (pyroomacoustics) with a decaying tail, 200 for training and 50 for the test; noise, synthetic music and babble at -5 to 15 dB; random microphone high/low-pass; pitch shift, EQ, gain | a desk device hears the name across a room |
| Training | 20,000 steps at 0.001, then 10,000 at 0.0001; SpecAugment (2 masks of 5 frames and 5 channels); the best step by its recall at up to 2 false accepts per hour on 1 h of other speakers' speech, run as continuous streams | a constant rate never settled; the per-file validation counted frontend start-up artefacts |
| Operating point | windows 3 to 20 (30 to 600 ms) and cutoffs 0.30-0.995: the highest recall with at most 0.5 false accepts per hour and at most 10 % of near misses | okay_nabu's fixed 0.97/5 is tuned for its own model |
| Personal recordings | `--personal <dir>`: the household's real wakes (every fifth held out) and near misses | see relay/README.md |

## The test

`evaluate()` runs the quantised model the way the firmware does (pymicro-features, int8, a probability every 30 ms,
the mean of the last `window`, a 2 s refractory after a detection) on what no training saw:

- **recall**: 500 clips of the name from speakers no training hears (one in ten of the generator's and VCTK's
  speakers) and from Kerstin, a German voice kept for the test as a whole; **recall_noisy**: the same clips in test
  rooms and noise; **recall_mac**: the Mac's own voices (`say`, three speaking rates), another speech engine.
- **fa_per_hour**: 10 h of real read speech (5 h each of LibriSpeech test-clean and MLS German test), other speakers
  than training and validation, run in parallel processes. With the first version's 3 h one false accept was 0.33 per
  hour and the 0.5 target allowed exactly one, so which single sentence a model happened to fire on decided between
  two runs of the same recipe; 10 h allow five.
- **near_miss_accepts**: 200 clips of 20 other near-miss variants from the test voices.

The test sets of a name are made once and kept in `<home>/eval`, so retrains with other settings are measured on the
same clips.

## What was wrong, and the numbers

Measured in December 2026 on a MacBook (24 GB) for one German name (Kira) and one English one (Nova). The target was
90 % recall at no more than 0.5 false accepts per hour. **The trainer does not reach it:** a model of the final recipe
finds 71-78 % of the held-out Kira clips and 66-74 % of the Nova clips at that false-accept rate (tables below).
Allowing up to 20 % of the near misses, it is 77-93 % and 79-83 %.

What was wrong in the first version, worst first:

1. **The test was not held out.** Its positives came from the same voices and speakers as the training, so the
   first version reported 73 % (Kira) and 68 % (Nova). Measured on unheard speakers and voices, the same models find
   43 % and 44 %.
2. **A third of the positives were not the name.** Every voice was given the name in the *name's* language's
   phonemes: the English LibriTTS-R generator given German IPA says "Q" or "Y'all", VCTK (British) given American IPA
   says "Never". The MLS and M-AILABS German voices babble whatever they get (heard with a speech recogniser, Hex).
   Now each voice says the name in its own language's espeak phonemes (the accents a household has too), and the
   broken voices are gone: the largest single gain (row 3).
3. **Near misses taught the model to ignore the name.** The variants included ones a listener hears as the name
   (only stress, length or the kind of r changed). They are left out now (`synth.heard`).
4. **False accepts were measured on 10 s pieces, each from a fresh frontend.** The microphone frontend starts with
   no noise estimate and lifts the first second of speech far above anything the device, which listens all the
   time, sees: most "false accepts" were sentence starts ("John Wesley", "He refused at first"). The test now runs
   the speech as continuous streams; so does the validation that picks the training step. With 3 h of test speech
   the 0.5/h target allowed exactly one false accept; now 10 h allow five.
5. **The training never settled.** At a constant learning rate of 0.001 the validation false accepts of
   neighbouring checkpoints jumped between 1 and 24 per hour, so the "best" step was luck. A second stage at a tenth
   of it fixes that.

All rows are measured on the same final test (500 clips of held-out speakers and Kerstin, the same clips in test
rooms and noise ("noisy"), 27 or 72 Mac `say` clips, 200 near misses, 10 h of real speech), at the operating point
the trainer would pick (highest recall with at most 0.5 false accepts per hour and 10 % near misses accepted).
Each row adds one change to the row above (rows 1 and 2 are the first version's model and recipe); "run time" is a whole `train.sh` run with the shared data already there
(the first run of a version also prepares the shared data: 3-12 min more), "training" the microWakeWord part of it,
peak memory the largest process (`/usr/bin/time -l`).

**Kira** (German)

| Run | Change | Recall | Noisy | Mac voices | FA/h | Near misses | Cutoff / window | Run time (training) | Peak memory |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | model from main, measured again | 43 % | 28 % | 0 % | 0.5 | 6 % | 0.54 / 20 | 20 min (6.0 min) | 5.9 GB |
| 2 | old recipe trained again | 34 % | 19 % | 7 % | 0.5 | 8 % | 0.36 / 15 | 10 min (5.4 min) | 7.0 GB |
| 3 | each voice in its own phonemes, VCTK in, MLS/M-AILABS out, wider prosody | 72 % | 25 % | 0 % | 0.4 | 10 % | 0.96 / 7 | 8 min (4.9 min) | 7.5 GB |
| 4 | + generated rooms, music, microphone EQ | 73 % | 32 % | 0 % | 0.4 | 10 % | 0.4 / 15 | 10 min (5.1 min) | 7.1 GB |
| 5 | + near misses that are not the name | 64 % | 39 % | 0 % | 0.3 | 10 % | 0.83 / 20 | 8 min (4.5 min) | 8.2 GB |
| 6 | + second stage at a tenth of the learning rate | 80 % | 44 % | 4 % | 0.5 | 10 % | 0.86 / 20 | 11 min (6.8 min) | 8.2 GB |
| 7 | + 9 h instead of 3 h of real speech per language | 67 % | 42 % | 0 % | 0.1 | 10 % | 0.77 / 15 | 19 min (6.9 min) | 8.6 GB |
| 8 | + SpecAugment | 69 % | 32 % | 0 % | 0.4 | 6 % | 0.63 / 20 | 11 min (7.2 min) | 8.7 GB |
| 9 | + continuous validation speech, 1 h per language | 71 % | 35 % | 4 % | 0.3 | 10 % | 0.66 / 20 | 16 min (7.8 min) | 9.2 GB |
| 10 | the same, run 2 | 67 % | 28 % | 0 % | 0.5 | 8 % | 0.54 / 20 | 11 min (7.4 min) | 9.8 GB |
| 11 | **final**: validation 0.5 h per language | 71 % | 34 % | 0 % | 0.1 | 10 % | 0.67 / 20 | 14 min (7.3 min) | 9.1 GB |
| 12 | **final**, run 2 | 78 % | 41 % | 0 % | 0.4 | 8 % | 0.95 / 15 | 11 min (7.3 min) | 9.1 GB |

**Nova** (English)

| Run | Change | Recall | Noisy | Mac voices | FA/h | Near misses | Cutoff / window | Run time (training) | Peak memory |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | model from main, measured again | 44 % | 12 % | 3 % | 0.4 | 10 % | 0.85 / 3 | 9 min (5.6 min) | 6.8 GB |
| 2 | old recipe trained again | 41 % | 16 % | 15 % | 0.4 | 10 % | 0.7 / 7 | 9 min (5.8 min) | 7.3 GB |
| 3 | each voice in its own phonemes, VCTK in, MLS/M-AILABS out, wider prosody | 65 % | 22 % | 3 % | 0.2 | 10 % | 0.99 / 3 | 9 min (5.9 min) | 7.3 GB |
| 4 | + generated rooms, music, microphone EQ | 60 % | 21 % | 7 % | 0.1 | 10 % | 0.76 / 15 | 8 min (4.8 min) | 7.6 GB |
| 5 | + near misses that are not the name | 65 % | 22 % | 17 % | 0.4 | 10 % | 0.7 / 20 | 8 min (4.5 min) | 8.0 GB |
| 6 | + second stage at a tenth of the learning rate | 60 % | 23 % | 0 % | 0.5 | 6 % | 0.78 / 15 | 10 min (6.7 min) | 8.1 GB |
| 7 | + 9 h instead of 3 h of real speech per language | 62 % | 24 % | 6 % | 0.5 | 10 % | 0.89 / 10 | 10 min (6.7 min) | 8.9 GB |
| 8 | + SpecAugment | 65 % | 31 % | 4 % | 0.3 | 10 % | 0.98 / 7 | 11 min (7.2 min) | 9.0 GB |
| 9 | + continuous validation speech, 1 h per language | 66 % | 20 % | 10 % | 0.3 | 10 % | 0.91 / 7 | 14 min (9.8 min) | 8.5 GB |
| 10 | the same, run 2 | 66 % | 24 % | 17 % | 0.5 | 6 % | 0.87 / 15 | 11 min (7.5 min) | 9.8 GB |
| 11 | **final**: validation 0.5 h per language | 74 % | 28 % | 6 % | 0.4 | 10 % | 0.95 / 7 | 11 min (7.3 min) | 9.1 GB |
| 12 | **final**, run 2 | 66 % | 25 % | 28 % | 0.3 | 10 % | 0.87 / 10 | 11 min (7.2 min) | 9.3 GB |

How sure these are: the same recipe trained twice differs by up to 8 points (final runs 1 and 2), and the single
runs above differ from each other by about as much after row 3. The changes after row 3 (rooms and music, the
second learning-rate stage, more speech, SpecAugment) are each standard practice and sound, but their gains are
inside that spread and not proven by these numbers; the voices (row 3) and the sound test (row 1 vs the old 73 %)
are. Training 3 h instead of 9 h of speech (two runs) gave the same recall (Kira 75 %, Nova 62 %): 9 h stay for the
false accepts a real home has and this test does not.

What still keeps recall low:

- **Other speech engines.** The Mac's voices (another engine, mostly formant synthesis) are found at 0-17 %. Anna,
  the Mac's natural German voice, says "Kira" clearly (Hex hears "Kira") and scores 0.02-0.3 on every model
  trained here, alone or in a sentence. The models learn the name as the Piper voices say it; how far real people
  differ from them is unknown until recordings exist. That is what the personal recordings are for (the relay side
  exists; the firmware does not send recordings yet), and why a new
  name should be tried on the device (`WAKE?` shows each model's score).
- **Noise.** In test rooms and noise, recall falls to 25-41 %.
- **Real speech scores high.** Recall rises to 80-90 % at 1-2 false accepts per hour: the limit is how well the model
  rejects ordinary speech, which wants far more varied negatives than the 18 h of read audiobooks used here.

Compared with upstream (microWakeWord's training notebook at 4665173; the published models in
[esphome/micro-wake-word-models](https://github.com/esphome/micro-wake-word-models)):

| | Upstream | Here |
| --- | --- | --- |
| Positives | about 1,000 clips of one Piper generator | 5,000 clips of four Piper voices (about 1,000 speakers), each in its own phonemes |
| Negatives | precomputed feature sets of speech, a dinner party and no speech, from AudioSet, FMA and others (thousands of hours, non-commercial licences) | 18 h of LibriSpeech and MLS (CC BY 4.0), generated sentences, noise and music |
| Rooms | MIT impulse response survey (no licence) | generated with pyroomacoustics (MIT) |
| Augmentation | background noise 0.75, RIR 0.5, -5..10 dB | the same, plus music, microphone EQ, RIR 0.7, up to 15 dB |
| Training | 10,000 steps at 0.001, negative weight 20, batch 128, SpecAugment off | 20,000 at 0.001 and 10,000 at 0.0001, the same weights and batch, SpecAugment on (microWakeWord's code default) |
| Operating point | okay_nabu and hey_jarvis: cutoff 0.97, window 5 | measured per name: windows 3-20, cutoffs 0.30-0.995 |

The release notes ([micro-wake-word releases](https://github.com/OHF-Voice/micro-wake-word/releases)) give the
v2 models at most 0.16 false accepts per hour on the DiPCo dinner-party corpus, and say the Okay Nabu models of
November 2024 were made with samples collected through the
[wake-word-collective](https://ohf-voice.github.io/wake-word-collective/) site and have fewer false rejections:
recordings of people are what the published models have and this trainer does not. A community model trained the same way with held-out speakers
([jasonmadigan/alexa-microwakeword](https://github.com/jasonmadigan/alexa-microwakeword)) ships with cutoff 0.52 and
window 10, also far from okay_nabu's 0.97/5. Not used: the MIT impulse responses
([survey page](https://mcdermottlab.mit.edu/Reverb/IR_Survey.html), no licence), M-AILABS (its German voices babble;
[licence question](https://github.com/i-celeste-aurora/m-ailabs-dataset/issues/10)), and upstream's negative
features (non-commercial sources).
