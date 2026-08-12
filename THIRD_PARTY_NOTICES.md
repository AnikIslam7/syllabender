# Third-party notices

Syllabender's original source, Bright Singer performance/processed assets, and Paper Robot assets are MIT licensed. A build also incorporates the following pinned dependencies, whose own terms continue to apply.

## iPlug2

Copyright (c) the iPlug2 developers. iPlug2 is distributed under a permissive zlib-style license. The complete notice is available in the pinned checkout at `third_party/iPlug2/LICENSE.txt` and at the upstream iPlug2 repository.

iPlug2 includes or integrates additional libraries such as WDL, RtAudio, RtMidi, NanoVG, Metal rendering support, and prebuilt graphics dependencies. Their notices are retained in the dependency checkout and release bundle/build provenance where required.

## Steinberg VST3 SDK

VST is a trademark of Steinberg Media Technologies GmbH. The VST3 SDK is used under Steinberg's VST3 SDK license; see the `LICENSE.txt` and `LICENSES/` content in the pinned SDK checkout. The VST3 SDK is not relicensed under Syllabender's MIT license.

Exact upstream URLs, revisions, and the prebuilt archive checksum are recorded in `dependencies.lock`.

## Roboto Regular

The interface embeds Roboto Regular, Copyright 2011 Google Inc., licensed under the Apache License 2.0. The complete license is included at `resources/fonts/LICENSE.txt`.

## Signalsmith Stretch and Signalsmith Linear

The offline Bright Singer preparation tool uses Signalsmith Stretch and Signalsmith Linear, Copyright Signalsmith Audio Ltd., under the MIT License. Exact revisions are recorded in `dependencies.lock`; complete notices are retained in `third_party/signalsmith-stretch/LICENSE.txt` and `third_party/signalsmith-linear/LICENSE.txt`. These tools are not linked into the real-time plug-in binary.

## PyWORLD and WORLD

The optional offline vocal-resynthesis script uses PyWORLD 0.3.5, Copyright 2016 PyWORLD contributors, under the MIT License, and the bundled WORLD vocoder by M. Morise under its permissive three-clause license. Versions are pinned in `tools/requirements-voice.txt`. These Python dependencies are installed separately by voice-pack authors and are not linked into or distributed with the real-time plug-in binaries.
