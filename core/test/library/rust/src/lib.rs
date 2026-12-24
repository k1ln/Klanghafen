//! See core/test/library/c/kit.c: the same blocks, the same way.
use hafen_dsp::*;

struct Kit {
    output: [[f32; 1024]; 2],
    rate: f32,
    block: i32,
    t: i32,
    noise: Noise,
    source: Osc,
    osc: Osc,
    adsr: Adsr,
    onepole: OnePole,
    dcblock: DcBlock,
    biquad: Biquad,
    svf: Svf,
    delay: Delay<4096>,
    echo: Echo,
    chorus: Chorus,
    pitch: PitchShift,
    compressor: Compressor,
    prcrev: PrcRev,
    jcrev: JcRev,
    nrev: NRev,
    freeverb: Freeverb,
    pluck: Pluck,
    clarinet: Clarinet,
    flute: Flute,
    ladder: Ladder,
}

static mut KIT: Kit = Kit {
    output: [[0.0; 1024]; 2],
    rate: 0.0,
    block: 0,
    t: 0,
    noise: Noise::new(),
    source: Osc::new(),
    osc: Osc::new(),
    adsr: Adsr::new(),
    onepole: OnePole::new(),
    dcblock: DcBlock::new(),
    biquad: Biquad::new(),
    svf: Svf::new(),
    delay: Delay::new(),
    echo: Echo::new(),
    chorus: Chorus::new(),
    pitch: PitchShift::new(),
    compressor: Compressor::new(),
    prcrev: PrcRev::new(),
    jcrev: JcRev::new(),
    nrev: NRev::new(),
    freeverb: Freeverb::new(),
    pluck: Pluck::new(),
    clarinet: Clarinet::new(),
    flute: Flute::new(),
    ladder: Ladder::new(),
};

fn kit() -> &'static mut Kit {
    unsafe { &mut *std::ptr::addr_of_mut!(KIT) }
}

const KINDS: [Kind; 7] =
    [Kind::Lowpass, Kind::Highpass, Kind::Bandpass, Kind::Notch, Kind::Peak, Kind::Lowshelf, Kind::Highshelf];

impl Kit {
    fn start(&mut self) {
        self.t = 0;
        self.noise.init();
        self.source.init(self.rate);
        self.source.freq(110.0);
        self.osc.init(self.rate);
        self.osc.freq(1234.0);
        let rate = self.rate;
        match self.block {
            4 => {
                self.adsr.init(rate);
                self.adsr.set(0.01, 0.05, 0.5, 0.1);
                self.adsr.on();
            }
            5 => {
                self.onepole.init(rate);
                self.onepole.set(800.0);
            }
            6 => self.dcblock.init(),
            7..=13 => {
                self.biquad.init(rate);
                self.biquad.set(KINDS[(self.block - 7) as usize], 900.0, 2.0, 6.0);
            }
            14..=16 => {
                self.svf.init(rate);
                self.svf.set(700.0, 4.0);
            }
            17 => self.delay.init(),
            18 => {
                self.echo.init(rate);
                self.echo.set(0.11, 0.5, 0.5);
            }
            19 => {
                self.chorus.init(rate);
                self.chorus.set(15.0, 1.5, 0.3, 0.5);
            }
            20 => {
                self.pitch.init(rate);
                self.pitch.set(1.5, 0.8);
            }
            22 => self.compressor.init(rate),
            23 => {
                self.prcrev.init(rate);
                self.prcrev.set(1.5, 0.4);
            }
            24 => {
                self.jcrev.init(rate);
                self.jcrev.set(1.5, 0.4);
            }
            25 => {
                self.nrev.init(rate);
                self.nrev.set(1.5, 0.4);
            }
            26 => {
                self.freeverb.init(rate);
                self.freeverb.set(0.6, 0.4, 0.5);
            }
            27 => {
                self.pluck.init(rate);
                self.pluck.note_on(220.0, 0.8);
            }
            28 => {
                self.clarinet.init(rate);
                self.clarinet.note_on(220.0, 0.8);
            }
            29 => {
                self.flute.init(rate);
                self.flute.note_on(440.0, 0.8);
            }
            30 => {
                self.ladder.init(rate);
                self.ladder.set(700.0, 0.8, 2.0);
            }
            _ => {}
        }
    }

    fn sample(&mut self) -> (f32, f32) {
        let mut x = 0.0;
        if self.t < 4800 {
            x = 0.4 * self.source.saw();
            x += 0.1 * self.noise.tick();
        }
        let release = self.t == 12000;
        match self.block {
            0 => (self.osc.sine(), 0.0),
            1 => (self.osc.saw(), 0.0),
            2 => (self.osc.square(), 0.0),
            3 => (self.osc.triangle(), 0.0),
            4 => {
                if release {
                    self.adsr.off();
                }
                (self.adsr.tick(), 0.0)
            }
            5 => (x.pipe(&mut self.onepole), 0.0),
            6 => ((x + 0.2).pipe(&mut self.dcblock), 0.0),
            7..=13 => (x.pipe(&mut self.biquad), 0.0),
            14 => (self.svf.tick(x), 0.0),
            15 => {
                self.svf.tick(x);
                (self.svf.band, 0.0)
            }
            16 => {
                self.svf.tick(x);
                (self.svf.high, 0.0)
            }
            17 => {
                self.delay.write(x);
                (self.delay.read(1000.25), self.delay.tap(7))
            }
            18 => (x.pipe(&mut self.echo), 0.0),
            19 => {
                let left = self.chorus.tick(x);
                (left, self.chorus.right)
            }
            20 => (x.pipe(&mut self.pitch), 0.0),
            21 => (x.pipe(&mut Drive(0.6)), 0.0),
            22 => (x.pipe(&mut self.compressor), 0.0),
            23 => {
                let left = self.prcrev.tick(x);
                (left, self.prcrev.right)
            }
            24 => {
                let left = self.jcrev.tick(x);
                (left, self.jcrev.right)
            }
            25 => {
                let left = self.nrev.tick(x);
                (left, self.nrev.right)
            }
            26 => {
                let left = self.freeverb.tick(x);
                (left, self.freeverb.right)
            }
            27 => {
                if release {
                    self.pluck.note_off();
                }
                (self.pluck.tick(), 0.0)
            }
            28 => {
                if release {
                    self.clarinet.note_off();
                }
                (self.clarinet.tick(), 0.0)
            }
            29 => {
                if release {
                    self.flute.note_off();
                }
                (self.flute.tick(), 0.0)
            }
            30 => (self.ladder.tick(x), 0.0),
            _ => (0.0, 0.0),
        }
    }
}

#[no_mangle]
pub extern "C" fn hafen_prepare(sample_rate: f32) {
    let k = kit();
    k.rate = sample_rate;
    k.block = 0;
    k.start();
}
#[no_mangle]
pub extern "C" fn hafen_output(_bus: i32, channel: i32) -> *mut f32 {
    kit().output[channel as usize].as_mut_ptr()
}
#[no_mangle]
pub extern "C" fn hafen_set_param(_id: i32, value: f32) {
    let k = kit();
    k.block = value as i32;
    k.start();
}
#[no_mangle]
pub extern "C" fn hafen_process(frames: i32) {
    let k = kit();
    for i in 0..frames as usize {
        let (left, right) = k.sample();
        k.output[0][i] = left;
        k.output[1][i] = right;
        k.t += 1;
    }
}
