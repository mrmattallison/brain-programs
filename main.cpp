#include <pico/stdlib.h>
#include <stdio.h>

#include <cmath>
#include <cstdint>

#include "brain-io/audio-cv-in.h"
#include "brain-io/audio-cv-out.h"
#include "brain-io/pulse.h"
#include "brain-ui/leds.h"
#include "brain-ui/pots.h"

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr uint32_t kControlSampleRateHz = 20000;  // 20 kHz update rate
constexpr uint32_t kControlPeriodUs = 1000000u / kControlSampleRateHz;

constexpr float kMinRateHz = 20.0f;
constexpr float kMaxRateHz = 2000.0f;
constexpr float kMaxBipolarVolts = 5.0f;
constexpr float kCvInMaxAbsVolts = 5.0f;

constexpr uint16_t kPotMax = 4095;

enum class Waveform : uint8_t {
	kSine = 0,
	kTriangle = 1,
	kSaw = 2,
	kSquare = 3,
	kSteppedRandom = 4,
	kSmoothRandom = 5,
	kCount = 6
};

uint32_t rng_state = 0x12345678u;
inline uint32_t rng_u32() {
	// LCG (Numerical Recipes)
	rng_state = rng_state * 1664525u + 1013904223u;
	return rng_state;
}
inline float rng_bipolar() {
	// [0,1)
	const float u = static_cast<float>(rng_u32()) * (1.0f / 4294967296.0f);
	return (u * 2.0f) - 1.0f;
}

template <typename T>
inline T clamp(T v, T lo, T hi) {
	return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float pot_to_norm(uint16_t pot) {
	return static_cast<float>(pot) / static_cast<float>(kPotMax);
}

inline float cv_to_norm(float v) {
	// Map -5..+5V to -0.5..+0.5 for additive modulation in normalized knob space.
	return clamp(v, -kCvInMaxAbsVolts, kCvInMaxAbsVolts) / (2.0f * kCvInMaxAbsVolts);
}

Waveform pot_to_waveform(uint16_t pot) {
	const uint32_t scaled = static_cast<uint32_t>(pot) * static_cast<uint32_t>(Waveform::kCount);
	uint32_t idx = scaled / (static_cast<uint32_t>(kPotMax) + 1u);  // 0..5
	if (idx >= static_cast<uint32_t>(Waveform::kCount)) idx = static_cast<uint32_t>(Waveform::kCount) - 1u;
	return static_cast<Waveform>(idx);
}

float pot_to_rate_hz(uint16_t pot) {
	// Exponential mapping feels more usable across 20..2000 (100x span).
	const float x = pot_to_norm(pot);  // 0..1
	const float ratio = kMaxRateHz / kMinRateHz;
	return kMinRateHz * powf(ratio, x);
}

float pot_to_amplitude(uint16_t pot) {
	// Amplitude: CCW=0, CW=1.
	return clamp(pot_to_norm(pot), 0.0f, 1.0f);
}

float tri_from_phase(float phase) {
	// phase in [0,1)
	const float x = phase - floorf(phase);
	const float v = 1.0f - 4.0f * fabsf(x - 0.5f);  // -1..+1
	return v;
}

float saw_from_phase(float phase) {
	const float x = phase - floorf(phase);
	return (2.0f * x) - 1.0f;
}

float square_from_phase(float phase) {
	const float x = phase - floorf(phase);
	return (x < 0.5f) ? 1.0f : -1.0f;
}

struct SineLut {
	static constexpr int kSize = 1024;
	float table[kSize];
	bool initialized = false;

	void init() {
		if (initialized) return;
		for (int i = 0; i < kSize; i++) {
			const float p = static_cast<float>(i) / static_cast<float>(kSize);
			table[i] = sinf(2.0f * kPi * p);
		}
		initialized = true;
	}

	float sample(float phase) const {
		const float x = phase - floorf(phase);
		const int idx = clamp(static_cast<int>(x * static_cast<float>(kSize)), 0, kSize - 1);
		return table[idx];
	}
};

}  // namespace

int main() {
	stdio_init_all();

	brain::ui::Leds leds(false);
	leds.init();
	leds.startup_animation();

	brain::ui::Pots pots;
	{
		brain::ui::PotsConfig cfg = brain::ui::create_default_config(3, 12);
		cfg.simple = false;
		cfg.change_threshold = 2;
		pots.init(cfg);
	}

	brain::io::AudioCvIn cv_in;
	cv_in.init();

	brain::io::AudioCvOut out;
	out.init();
	out.set_coupling(brain::io::AudioCvOutChannel::kChannelA, brain::io::AudioCvOutCoupling::kDcCoupled);
	out.set_coupling(brain::io::AudioCvOutChannel::kChannelB, brain::io::AudioCvOutCoupling::kDcCoupled);

	brain::io::Pulse pulse;
	pulse.begin();
	pulse.set_input_glitch_filter_us(1000);

	SineLut sine;
	sine.init();

	printf("lfo started\n");

	Waveform waveform = Waveform::kSine;
	Waveform last_waveform = Waveform::kCount;

	float phase = 0.0f;
	float stepped_value = 0.0f;
	float smooth_prev = 0.0f;
	float smooth_next = 0.0f;

	// Pulse-in clock sync.
	uint64_t last_pulse_in_us = 0;
	uint64_t prev_pulse_in_us = 0;
	float synced_rate_hz = 0.0f;

	// Pulse-out (short gate).
	constexpr uint32_t kPulseOutWidthUs = 2000;  // 2ms
	uint64_t pulse_out_until_us = 0;
	float last_a_bipolar_v = 0.0f;

	uint64_t next_tick_us = time_us_64();

	while (true) {
		// Keep pot readings fresh (ADC is relatively slow; do it in the main loop).
		pots.scan();
		cv_in.update();
		pulse.poll();

		// Compute clock from Pulse In rising edges.
		const bool pulse_in = pulse.read();
		static bool last_pulse_in = false;
		if (pulse_in && !last_pulse_in) {
			prev_pulse_in_us = last_pulse_in_us;
			last_pulse_in_us = time_us_64();
			if (prev_pulse_in_us != 0 && last_pulse_in_us > prev_pulse_in_us) {
				const uint64_t period_us = last_pulse_in_us - prev_pulse_in_us;
				// Accept ~0.5ms..5s to avoid nonsense.
				if (period_us >= 500 && period_us <= 5000000) {
					synced_rate_hz = 1000000.0f / static_cast<float>(period_us);
					// Phase-reset for tight sync.
					phase = 0.0f;
				}
			}
		}
		last_pulse_in = pulse_in;

		const uint16_t pot_wave = pots.get_buffered(0);
		const uint16_t pot_rate = pots.get_buffered(1);
		const uint16_t pot_level = pots.get_buffered(2);

		waveform = pot_to_waveform(pot_wave);

		// CV modulation uses the SDK's canonical channel mapping:
		// - AudioCvInChannel::kChannelA (GPIO 27 / ADC1)
		// - AudioCvInChannel::kChannelB (GPIO 28 / ADC2)
		const float in1_v = cv_in.get_voltage(brain::io::AudioCvInChannel::kChannelA);
		const float in3_v = cv_in.get_voltage(brain::io::AudioCvInChannel::kChannelB);

		const float rate_norm = clamp(pot_to_norm(pot_rate) + cv_to_norm(in1_v), 0.0f, 1.0f);
		const float amp = clamp(pot_to_amplitude(pot_level) + cv_to_norm(in3_v), 0.0f, 1.0f);
		const float ratio = kMaxRateHz / kMinRateHz;
		float rate_hz = kMinRateHz * powf(ratio, rate_norm);

		// If pulse-in clock is active recently, override rate with synced rate.
		// (Timeout: if no pulse for ~2 seconds, fall back to knob+CV.)
		const uint64_t now_us_for_sync = time_us_64();
		if (synced_rate_hz > 0.0f && last_pulse_in_us != 0 && (now_us_for_sync - last_pulse_in_us) < 2000000u) {
			rate_hz = clamp(synced_rate_hz, kMinRateHz, kMaxRateHz);
		}

		// LED 1..6 indicate waveform 0..5.
		if (waveform != last_waveform) {
			const uint8_t idx = static_cast<uint8_t>(waveform);
			const uint8_t mask = static_cast<uint8_t>(1u << idx);
			leds.set_from_mask(mask);
			last_waveform = waveform;
		}

		// Wait for next control tick.
		const uint64_t now_us = time_us_64();
		if (static_cast<int64_t>(now_us - next_tick_us) < 0) {
			tight_loop_contents();
			continue;
		}
		next_tick_us += kControlPeriodUs;

		// Advance phase.
		const float phase_inc = rate_hz / static_cast<float>(kControlSampleRateHz);
		float new_phase = phase + phase_inc;
		bool wrapped = false;
		if (new_phase >= 1.0f) {
			new_phase -= floorf(new_phase);
			wrapped = true;
		}

		// Update random sources on wrap.
		if (wrapped) {
			stepped_value = rng_bipolar();
			smooth_prev = smooth_next;
			smooth_next = rng_bipolar();
		}

		float wave = 0.0f;
		switch (waveform) {
			case Waveform::kSine:
				wave = sine.sample(new_phase);
				break;
			case Waveform::kTriangle:
				wave = tri_from_phase(new_phase);
				break;
			case Waveform::kSaw:
				wave = saw_from_phase(new_phase);
				break;
			case Waveform::kSquare:
				wave = square_from_phase(new_phase);
				break;
			case Waveform::kSteppedRandom:
				wave = stepped_value;
				break;
			case Waveform::kSmoothRandom: {
				const float t = new_phase;  // 0..1 over the cycle
				wave = smooth_prev + (smooth_next - smooth_prev) * t;
				break;
			}
			case Waveform::kCount:
				wave = 0.0f;
				break;
		}

		phase = new_phase;

		// CV Out A: bipolar -5..+5VDC (implemented by shifting to DAC 0..10V).
		const float a_bipolar_v =
			clamp(wave * (kMaxBipolarVolts * amp), -kMaxBipolarVolts, kMaxBipolarVolts);
		const float a_dac_v = clamp(a_bipolar_v + kMaxBipolarVolts, 0.0f, 2.0f * kMaxBipolarVolts);
		out.set_voltage(brain::io::AudioCvOutChannel::kChannelA, a_dac_v);

		// CV Out B: unipolar 0..10VDC.
		const float b_unipolar_norm = clamp((wave * 0.5f) + 0.5f, 0.0f, 1.0f);  // 0..1
		const float b_v = clamp(b_unipolar_norm * (2.0f * kMaxBipolarVolts) * amp, 0.0f, 2.0f * kMaxBipolarVolts);
		out.set_voltage(brain::io::AudioCvOutChannel::kChannelB, b_v);

		// Pulse Out: +5V pulse on every 0V crossing of the bipolar output.
		// We trigger on any sign change (both rising and falling crossings).
		const bool crossed = (a_bipolar_v >= 0.0f && last_a_bipolar_v < 0.0f) ||
			(a_bipolar_v < 0.0f && last_a_bipolar_v >= 0.0f);
		last_a_bipolar_v = a_bipolar_v;
		const uint64_t now_us_for_pulse = now_us;
		if (crossed) {
			pulse_out_until_us = now_us_for_pulse + kPulseOutWidthUs;
		}
		pulse.set(now_us_for_pulse < pulse_out_until_us);
	}
}
