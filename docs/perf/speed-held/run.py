#!/usr/bin/env python3
"""A/B speed of two commits on four loads:  run.py [BASE [HEAD]] [--runs N] [--seconds S] [--cpu N]

Repo root, Linux with gcc, clang and taskset. Builds pt-bench for each commit with two flag sets and runs
base and head in turn (AB BA) on one core. The loads are added to a copy of bench.cpp; the product does
not change. Output: Markdown on stdout, files under agent-out/speed-held/.
"""
import argparse
import json
import pathlib
import platform
import shutil
import statistics
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[3]
WORK = ROOT / "agent-out" / "speed-held"
LOADS = (("standard", "standard"), ("mono", "MONO x8"), ("sf", "SoundFont song"), ("chorus", "CHORUS song"))

SPECS = '''
// A SoundFont song: the factory font on 8 tracks, a preset each, four-note chords.
Spec sf_load() {
    using namespace songcore;
    Spec spec;
    spec.name = "sf";
    Project& p = spec.project = make_default_project();
    p.tempo = TEMPO;
    set_song_effects(p);
    const int presets[TRACKS] = {48, 0, 4, 16, 33, 61, 73, 89};
    for (int t = 0; t < TRACKS; ++t) {
        Instrument& ins = p.instruments[t];
        ins.volume = 0xA0;
        ins.reverbSend = 0x60;
        ins.instrumentType = InstrumentType::SOUNDFONT;
        ins.soundfontPath = SF2;
        ins.sfPreset = presets[t];
    }
    spec.chords = 0xFF;   // no voice check: the engine's count leaves out SoundFont voices
    return spec;
}

// A CHORUS song: 8 sampler tracks that all feed a CHORUS bus, reverb, delay and the master chain.
Spec chorus_load() {
    using namespace songcore;
    Spec spec;
    spec.name = "chorus";
    Project& p = spec.project = make_default_project();
    p.tempo = TEMPO;
    set_song_effects(p);
    add_bus(p, BUS_EXTRA_FIRST, BUS_CHORUS);
    for (int t = 0; t < TRACKS; ++t) {
        Instrument& ins = p.instruments[t];
        ins.volume = 0xA0;
        ins.reverbSend = 0x60;
        ins.delaySend = 0x40;
        ins.fxSends[0] = 0xC0;
        set_sampler(ins);
    }
    spec.minVoices = 7.5;
    spec.needSends = true;
    spec.fxBuses = 1;
    return spec;
}

// ─── Parts: one new thing at a time'''


def sh(*args, **kw):
    return subprocess.run([str(a) for a in args], check=True, **kw)


def sub(text, old, new):
    assert text.count(old) == 1, old
    return text.replace(old, new)


def harness(text):
    text = sub(text, "\n// ─── Parts: one new thing at a time", SPECS.replace("SF2", f'"{ROOT}/sounds/Soundfonts/Factory.sf2"'))
    text = sub(text, "        const songcore::Routing routing;\n", "        songcore::Routing routing;\n")
    text = sub(text, "        songcore::push_live_params(",
               "        for (int t = 0; t < TRACKS; ++t)\n"
               "            if (project.instruments[t].soundfontPath)\n"
               "                routing.sfSlot[t] = engine->loadSoundfont(t, project.instruments[t].soundfontPath->c_str(),\n"
               "                                                          0, project.instruments[t].sfPreset);\n"
               "        for (int t = 0; t < TRACKS; ++t)\n"
               "            if (project.instruments[t].soundfontPath && routing.sfSlot[t] < 0) std::exit(3);\n"
               "        songcore::push_live_params(")
    text = sub(text, 'load != "report") {', 'load != "report" && load != "mono" && load != "sf" && load != "chorus") {')
    return sub(text, "    std::vector<Result> results;\n",
               "    std::vector<Result> results;\n"
               '    if (load == "mono") results.push_back(run_spec(synth_part(songcore::InstrumentType::MONO, synth::va::mono_engine(), 8), opt));\n'
               '    if (load == "sf") results.push_back(run_spec(sf_load(), opt));\n'
               '    if (load == "chorus") results.push_back(run_spec(chorus_load(), opt));\n')


def build(rev, cfg):
    src = WORK / f"{cfg}-{rev}"
    shutil.rmtree(src, ignore_errors=True)
    src.mkdir(parents=True)
    tar = sh("git", "-C", ROOT, "archive", rev, "native", "tools/bench", "tools/tests", stdout=subprocess.PIPE).stdout
    sh("tar", "-x", "-C", src, input=tar)
    bench = src / "tools/bench/bench.cpp"
    bench.write_text(harness(bench.read_text()))
    flags = []
    if cfg == "phone":   # as audio-diff's: clang, the engine's aarch64 -ffast-math, multiply-add
        cmake = src / "native/CMakeLists.txt"
        cmake.write_text(sub(cmake.read_text(), 'if (CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm")', "if (TRUE)"))
        flags = ["-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++",
                 "-DCMAKE_C_FLAGS=-march=haswell", "-DCMAKE_CXX_FLAGS=-march=haswell"]
    with open(src / "build.log", "w") as log:
        sh("cmake", "-S", src / "tools/bench", "-B", src / "build", "-DCMAKE_BUILD_TYPE=Release", *flags,
           stdout=log, stderr=log)
        sh("cmake", "--build", src / "build", "--target", "pt-bench", "-j", "4", stdout=log, stderr=log)
    return src / "build" / "pt-bench"


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("base", nargs="?", default="5461e09d")
    ap.add_argument("head", nargs="?", default="HEAD")
    ap.add_argument("--runs", type=int, default=12)
    ap.add_argument("--seconds", type=int, default=20)
    ap.add_argument("--cpu", type=int, default=2)
    a = ap.parse_args()
    for cfg, title in (("gcc", "gcc, desktop flags"), ("phone", "clang, phone flags (x86-64, not ARM)")):
        sides = {"base": build(a.base, cfg), "head": build(a.head, cfg)}
        results = {(load, side): [] for load, _ in LOADS for side in sides}
        for run in range(a.runs):
            order = list(sides) if run % 2 == 0 else list(sides)[::-1]
            for load, _ in LOADS:
                for side in order:
                    out = WORK / "run.json"
                    sh("taskset", "-c", a.cpu, sides[side], "--load", load, "--seconds", a.seconds, "--runs", "1",
                       "--warmup", "2", "--json", out, stdout=subprocess.DEVNULL)
                    results[load, side].append(json.loads(out.read_text())["loads"][0])
        (WORK / f"{cfg}.json").write_text(json.dumps({f"{l}/{s}": r for (l, s), r in results.items()}))
        print(f"\n### {title}\n")
        print("| load | n | value | base µs | head µs | change of median | ranges |")
        print("|---|---|---|---|---|---|---|")
        for load, name in LOADS:
            for key, label in (("mean_us", "mean"), ("p99_us", "p99")):
                b, h = ([r[key] for r in results[load, side]] for side in sides)
                spread = lambda v: f"{statistics.median(v):.1f} ({min(v):.1f} to {max(v):.1f})"
                change = 100 * (statistics.median(h) / statistics.median(b) - 1)
                apart = "apart" if max(h) < min(b) or min(h) > max(b) else "overlap"
                print(f"| {name} | {a.runs} | {label} | {spread(b)} | {spread(h)} | {change:+.1f} % | {apart} |")
    print(f"\n{platform.machine()}, core {a.cpu}.")


if __name__ == "__main__":
    main()
