/* Aether Drift — generative ambient score.
 * Pure Web Audio: a slowly breathing pad, sub drone, filtered air, a
 * convolution reverb and a sparse arpeggio that changes with each act.
 * Nothing is streamed or bundled; every sound is synthesised in the browser. */

(() => {
  'use strict';

  // MIDI chord tones per act (index matches the C++ act numbering).
  const CHORDS = [
    [38, 45, 50, 57, 64], // D  A  D  A  E   (D add9)
    [34, 41, 46, 53, 57], // Bb F  Bb F  A   (Bbmaj7)
    [36, 43, 48, 55, 62], // C  G  C  G  D   (Csus2)
    [38, 45, 50, 53, 57], // D  A  D  F  A   (Dm)
    [41, 48, 53, 60, 64], // F  C  F  C  E   (Fmaj7)
    [36, 43, 48, 55, 62], // C  G  C  G  D   (Csus2, wider)
  ];

  const ARP_PATTERNS = [
    [0, 2, 4, 2, 1, 3, 2, 3, 0, 2, 4, 3, 1, 2, 4, 2],
    [0, 2, 4, 3, 1, 4, 2, 4, 0, 1, 3, 4, 2, 4, 3, 1],
    [0, 1, 2, 4, 3, 2, 4, 2, 0, 1, 3, 4, 2, 3, 4, 2],
    [0, 2, 1, 3, 2, 4, 3, 2, 4, 1, 3, 2, 0, 2, 4, 3],
    [0, 2, 4, 2, 3, 1, 4, 2, 0, 3, 2, 4, 1, 2, 4, 3],
    [0, 1, 3, 2, 4, 2, 1, 3, 0, 2, 3, 4, 1, 3, 2, 1],
  ];

  const STEP_MS = [640, 470, 400, 250, 520, 320];
  const FILTER_HZ = [520, 640, 760, 1500, 700, 1150];
  const NOISE_LEVEL = [0.018, 0.022, 0.032, 0.115, 0.026, 0.090];
  const NOISE_HZ = [520, 600, 700, 1500, 760, 1250];
  const SUB_LEVEL = [0.13, 0.13, 0.14, 0.12, 0.13, 0.12];

  const hz = (midi) => 440 * Math.pow(2, (midi - 69) / 12);

  function makeNoiseBuffer(ctx) {
    const len = ctx.sampleRate * 3;
    const buffer = ctx.createBuffer(2, len, ctx.sampleRate);
    for (let ch = 0; ch < 2; ch++) {
      const data = buffer.getChannelData(ch);
      let b0 = 0, b1 = 0, b2 = 0;
      for (let i = 0; i < len; i++) {
        const white = Math.random() * 2 - 1;
        // Cheap pink-ish filtering so the air feels soft, not hissy.
        b0 = 0.99765 * b0 + white * 0.0990460;
        b1 = 0.96300 * b1 + white * 0.2965164;
        b2 = 0.57000 * b2 + white * 1.0526913;
        data[i] = (b0 + b1 + b2 + white * 0.1848) * 0.16;
      }
    }
    return buffer;
  }

  function makeImpulse(ctx) {
    const seconds = 3.2;
    const len = Math.floor(ctx.sampleRate * seconds);
    const buffer = ctx.createBuffer(2, len, ctx.sampleRate);
    for (let ch = 0; ch < 2; ch++) {
      const data = buffer.getChannelData(ch);
      for (let i = 0; i < len; i++) {
        const t = i / len;
        const fadeIn = Math.min(1, i / (ctx.sampleRate * 0.012));
        data[i] = (Math.random() * 2 - 1) * Math.pow(1 - t, 3.4) * fadeIn * (ch === 0 ? 0.85 : 0.92);
      }
    }
    return buffer;
  }

  window.AetherAudio = function AetherAudio(options = {}) {
    const getAct = typeof options.getAct === 'function' ? options.getAct : () => 0;
    let ctx = null;
    let master = null;
    let reverb = null;
    let padFilter = null;
    let padVoices = [];
    let subOsc = null;
    let subGain = null;
    let noiseGain = null;
    let noiseFilter = null;
    let active = false;
    let schedulerId = 0;
    let lastAct = -1;
    let step = 0;
    let nextNoteTime = 0;
    let fadeTimer = 0;

    function init() {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) throw new Error('Web Audio is unavailable');
      ctx = new AC();

      const limiter = ctx.createDynamicsCompressor();
      limiter.threshold.value = -18;
      limiter.knee.value = 22;
      limiter.ratio.value = 4;
      limiter.attack.value = 0.02;
      limiter.release.value = 0.25;
      limiter.connect(ctx.destination);

      master = ctx.createGain();
      master.gain.value = 0.0001;
      master.connect(limiter);

      // Lush convolution space.
      reverb = ctx.createConvolver();
      reverb.buffer = makeImpulse(ctx);
      const wet = ctx.createGain();
      wet.gain.value = 0.42;
      reverb.connect(wet);
      wet.connect(master);
      const dry = ctx.createGain();
      dry.gain.value = 1.0;
      dry.connect(master);

      // Pads ----------------------------------------------------------------
      padFilter = ctx.createBiquadFilter();
      padFilter.type = 'lowpass';
      padFilter.frequency.value = 600;
      padFilter.Q.value = 0.7;
      const padBus = ctx.createGain();
      padBus.gain.value = 0.52;
      padFilter.connect(padBus);
      padBus.connect(dry);
      const padSend = ctx.createGain();
      padSend.gain.value = 0.30;
      padBus.connect(padSend);
      padSend.connect(reverb);

      for (let v = 0; v < 5; v++) {
        const g = ctx.createGain();
        g.gain.value = 0.050;
        const panner = ctx.createStereoPanner();
        panner.pan.value = (v - 2) * 0.22;
        g.connect(panner);
        panner.connect(padFilter);

        const oscA = ctx.createOscillator();
        oscA.type = v < 2 ? 'sine' : 'sawtooth';
        oscA.detune.value = -5 - v * 0.7;
        oscA.frequency.value = 110;
        const oscB = ctx.createOscillator();
        oscB.type = 'triangle';
        oscB.detune.value = 7 + v * 0.6;
        oscB.frequency.value = 110;
        const voiceGainA = ctx.createGain();
        voiceGainA.gain.value = 0.55;
        const voiceGainB = ctx.createGain();
        voiceGainB.gain.value = 0.8;
        oscA.connect(voiceGainA);
        oscB.connect(voiceGainB);
        voiceGainA.connect(g);
        voiceGainB.connect(g);
        oscA.start();
        oscB.start();
        padVoices.push({ oscA, oscB, gain: g, panner });
      }

      // Slow filter breathing.
      const filterLfo = ctx.createOscillator();
      filterLfo.type = 'sine';
      filterLfo.frequency.value = 0.055;
      const filterLfoGain = ctx.createGain();
      filterLfoGain.gain.value = 140;
      filterLfo.connect(filterLfoGain);
      filterLfoGain.connect(padFilter.frequency);
      filterLfo.start();

      // Sub drone -----------------------------------------------------------
      subOsc = ctx.createOscillator();
      subOsc.type = 'sine';
      subOsc.frequency.value = hz(26);
      subGain = ctx.createGain();
      subGain.gain.value = 0.0001;
      subOsc.connect(subGain);
      subGain.connect(dry);
      subOsc.start();

      // Air / warp whoosh ---------------------------------------------------
      const noiseSrc = ctx.createBufferSource();
      noiseSrc.buffer = makeNoiseBuffer(ctx);
      noiseSrc.loop = true;
      noiseFilter = ctx.createBiquadFilter();
      noiseFilter.type = 'bandpass';
      noiseFilter.frequency.value = 600;
      noiseFilter.Q.value = 0.7;
      noiseGain = ctx.createGain();
      noiseGain.gain.value = 0.0001;
      noiseSrc.connect(noiseFilter);
      noiseFilter.connect(noiseGain);
      noiseGain.connect(dry);
      noiseSrc.start();

      // A slow panning wobble on the air layer.
      const noiseLfo = ctx.createOscillator();
      noiseLfo.frequency.value = 0.13;
      const noiseLfoGain = ctx.createGain();
      noiseLfoGain.gain.value = 180;
      noiseLfo.connect(noiseLfoGain);
      noiseLfoGain.connect(noiseFilter.frequency);
      noiseLfo.start();

      schedulerId = setInterval(scheduler, 90);
      setAct(getAct(), 0.01);
    }

    function setAct(act, ramp = 2.4) {
      if (!ctx) return;
      const a = Math.max(0, Math.min(CHORDS.length - 1, act | 0));
      lastAct = a;
      const now = ctx.currentTime;
      const chord = CHORDS[a];
      padVoices.forEach((v, i) => {
        const f = hz(chord[i % chord.length]);
        v.oscA.frequency.cancelScheduledValues(now);
        v.oscB.frequency.cancelScheduledValues(now);
        v.oscA.frequency.setTargetAtTime(f, now, ramp);
        v.oscB.frequency.setTargetAtTime(f, now, ramp);
        v.gain.gain.setTargetAtTime(i === 0 ? 0.065 : 0.050, now, 0.8);
      });
      subOsc.frequency.setTargetAtTime(hz(chord[0] - 12), now, ramp);
      padFilter.frequency.cancelScheduledValues(now);
      padFilter.frequency.setTargetAtTime(FILTER_HZ[a], now, ramp);
      noiseFilter.frequency.cancelScheduledValues(now);
      noiseFilter.frequency.setTargetAtTime(NOISE_HZ[a], now, ramp);
      noiseFilter.Q.setTargetAtTime(a === 3 || a === 5 ? 1.1 : 0.75, now, ramp);
      if (active) {
        subGain.gain.setTargetAtTime(SUB_LEVEL[a], now, 0.9);
        noiseGain.gain.setTargetAtTime(NOISE_LEVEL[a], now, 0.9);
      }
      step = 0;
    }

    function playNote(act, index, when) {
      if (!ctx) return;
      const chord = CHORDS[act];
      const pattern = ARP_PATTERNS[act];
      const degree = pattern[index % pattern.length];
      let midi = chord[degree] + 12;
      // Lift every fourth note into a higher register for a sense of flight.
      if (index % 4 === 2) midi += 12;
      if (index % 8 === 6) midi += 7;
      const freq = hz(midi);
      const dur = act === 3 || act === 5 ? 1.15 : 1.9;
      const level = (act === 3 || act === 5 ? 0.085 : 0.070) * (index % 4 === 0 ? 1.0 : 0.8);

      const osc = ctx.createOscillator();
      osc.type = 'triangle';
      osc.frequency.value = freq;
      const shimmer = ctx.createOscillator();
      shimmer.type = 'sine';
      shimmer.frequency.value = freq * 2.003;
      const g = ctx.createGain();
      g.gain.setValueAtTime(0.0001, when);
      g.gain.exponentialRampToValueAtTime(level, when + 0.02);
      g.gain.exponentialRampToValueAtTime(0.0001, when + dur);
      const g2 = ctx.createGain();
      g2.gain.setValueAtTime(0.0001, when);
      g2.gain.exponentialRampToValueAtTime(level * 0.22, when + 0.02);
      g2.gain.exponentialRampToValueAtTime(0.0001, when + dur * 0.7);
      const pan = ctx.createStereoPanner();
      pan.pan.value = ((index % 4) - 1.5) * 0.28;
      const filter = ctx.createBiquadFilter();
      filter.type = 'lowpass';
      filter.frequency.value = Math.min(5200, freq * 5.5);
      filter.Q.value = 0.6;
      osc.connect(g);
      shimmer.connect(g2);
      g.connect(filter);
      g2.connect(filter);
      filter.connect(pan);
      pan.connect(master);
      const send = ctx.createGain();
      send.gain.value = 0.65;
      pan.connect(send);
      send.connect(reverb);
      osc.start(when);
      shimmer.start(when);
      osc.stop(when + dur + 0.1);
      shimmer.stop(when + dur + 0.1);
    }

    function scheduler() {
      if (!ctx || !active) return;
      const act = Math.max(0, Math.min(CHORDS.length - 1, getAct() | 0));
      if (act !== lastAct) setAct(act);
      const now = ctx.currentTime;
      if (nextNoteTime < now) nextNoteTime = now + 0.08;
      while (nextNoteTime < now + 0.30) {
        playNote(act, step, nextNoteTime);
        nextNoteTime += STEP_MS[act] / 1000;
        step++;
      }
    }

    async function toggle() {
      if (!ctx) init();
      clearTimeout(fadeTimer);
      active = !active;
      const now = ctx.currentTime;
      master.gain.cancelScheduledValues(now);
      if (active) {
        await ctx.resume();
        master.gain.setValueAtTime(Math.max(master.gain.value, 0.0001), now);
        master.gain.setTargetAtTime(0.52, now, 0.5);
        nextNoteTime = now + 0.15;
        setAct(getAct(), 1.2);
        subGain.gain.setTargetAtTime(SUB_LEVEL[lastAct], now, 1.0);
        noiseGain.gain.setTargetAtTime(NOISE_LEVEL[lastAct], now, 1.0);
      } else {
        master.gain.setTargetAtTime(0.0001, now, 0.35);
        subGain.gain.setTargetAtTime(0.0001, now, 0.4);
        noiseGain.gain.setTargetAtTime(0.0001, now, 0.4);
        fadeTimer = setTimeout(() => {
          if (!active && ctx) ctx.suspend().catch(() => {});
        }, 1500);
      }
      return active;
    }

    return { toggle };
  };
})();
