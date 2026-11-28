#include "audio/channel_mix.hpp"

#include <tegu/layouts.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <numbers>

namespace tegu {

namespace {

using namespace layouts; // the speakers' short names

constexpr double r = 0.70710678118654752;          // -3 dB, the square root of 1/2
constexpr double third = 0.57735026918962576;      // the square root of 1/3
constexpr double two_thirds = 0.81649658092772603; // the square root of 2/3

// Speaker numbers below this have a bit of their own in the masks below
constexpr int position_count = 64;

using position_mask = uint64_t;

constexpr bool has(position_mask mask, int position) {
	return position >= 0 && position < position_count && (mask & (position_mask(1) << position)) != 0;
}

// The factors from input position to output position
using position_matrix = std::array<std::array<double, position_count>, position_count>;

// A position's left and right pair, as the rules below go through each side
struct side {
	tegu_speaker front, back, side_speaker, of_center, top_front;
};
constexpr side sides[2] = {{FL, BL, SL, FLC, TFL}, {FR, BR, SR, FRC, TFR}};

bool is_matrix_surround(tegu_speaker s) {
	return s == BL || s == BR || s == SL || s == SR || s == BC;
}

// Finds the left and right channels of a 2-channel stereo or downmix input. Returns false for
// binaural or any other layout.
bool stereo_pair(std::span<const tegu_speaker> input, size_t& left, size_t& right, bool& is_downmix) {
	if (input.size() != 2)
		return false;
	if ((input[0] == FL && input[1] == FR) || (input[0] == FR && input[1] == FL)) {
		left = input[0] == FL ? 0 : 1;
		right = 1 - left;
		is_downmix = false;
		return true;
	}
	if ((input[0] == DL && input[1] == DR) || (input[0] == DR && input[1] == DL)) {
		left = input[0] == DL ? 0 : 1;
		right = 1 - left;
		is_downmix = true;
		return true;
	}
	return false;
}

bool output_has_upmix_targets(std::span<const tegu_speaker> output) {
	for (tegu_speaker s : output) {
		if (s == FC || is_matrix_surround(s))
			return true;
	}
	return false;
}

// swresample's swr_build_matrix2 in libswresample/rematrix.c of FFmpeg 9.0, for the positions it
// knows, with its matrix encoding none. Each side goes on its own here, where swresample takes a
// layout's left and right together, which gives the same factors for layouts with both.
void mix_classic(position_matrix& m, position_mask in, position_mask out, const downmix_levels& levels) {
	auto missing = [&](int p) { return has(in, p) && !has(out, p); };
	double clev = levels.center, slev = levels.surround, hlev = levels.height;

	if (missing(FC) && has(out, FL) && has(out, FR)) {
		double level = has(in, FL) && has(in, FR) ? clev : r;
		m[FL][FC] += level;
		m[FR][FC] += level;
	}
	if ((missing(FL) || missing(FR)) && has(out, FC)) {
		for (const side& s : sides) {
			if (missing(s.front))
				m[FC][s.front] += r;
		}
		if (has(in, FC))
			m[FC][FC] = clev * std::numbers::sqrt2;
	}
	if (missing(BC)) {
		if (has(out, BL) || has(out, BR)) {
			m[BL][BC] += r;
			m[BR][BC] += r;
		} else if (has(out, SL) || has(out, SR)) {
			m[SL][BC] += r;
			m[SR][BC] += r;
		} else if (has(out, FL) || has(out, FR)) {
			m[FL][BC] += slev * r;
			m[FR][BC] += slev * r;
		} else if (has(out, FC)) {
			m[FC][BC] += slev * r;
		}
	}
	for (const side& s : sides) {
		if (missing(s.back)) {
			if (has(out, BC))
				m[BC][s.back] += r;
			else if (has(out, s.side_speaker))
				m[s.side_speaker][s.back] += has(in, s.side_speaker) ? r : 1.0;
			else if (has(out, s.front))
				m[s.front][s.back] += slev;
			else if (has(out, FC))
				m[FC][s.back] += slev * r;
		}
		if (missing(s.side_speaker)) {
			if (has(out, s.back))
				m[s.back][s.side_speaker] += has(in, s.back) ? r : 1.0;
			else if (has(out, BC))
				m[BC][s.side_speaker] += r;
			else if (has(out, s.front))
				m[s.front][s.side_speaker] += slev;
			else if (has(out, FC))
				m[FC][s.side_speaker] += slev * r;
		}
		if (missing(s.of_center)) {
			if (has(out, s.front))
				m[s.front][s.of_center] += 1.0;
			else if (has(out, FC))
				m[FC][s.of_center] += r;
		}
		if (missing(s.top_front)) {
			if (has(out, TFC)) {
				m[TFC][s.top_front] += hlev;
				if (has(in, TFC))
					m[TFC][TFC] = clev * std::numbers::sqrt2;
			} else if (has(out, s.front)) {
				m[s.front][s.top_front] += has(in, s.front) ? hlev : 1.0;
			} else if (has(out, FC)) {
				m[FC][s.top_front] += hlev;
			}
		}
	}
	if (missing(LFE)) {
		if (has(out, FC)) {
			m[FC][LFE] += levels.lfe;
		} else if (has(out, FL) || has(out, FR)) {
			m[FL][LFE] += levels.lfe * r;
			m[FR][LFE] += levels.lfe * r;
		}
	}
}

// An output speaker of a rule, with its gain. A speaker of -1 is one the output lacks.
struct target {
	int speaker;
	double gain;
};

// The positions swresample leaves out, by the DirectSpeakers mapping rules of ITU-R BS.2127-1,
// Table 16: the first rule whose speakers the output has applies. Surround direct left and right
// have no rule of their own there, and mix as the side surround speakers, where ETSI TS 102 366
// Table I.1.1 places E-AC-3's surround direct pair. A height channel that moves down to the speakers
// below takes the height level on top of the rule's gains, as the top front pair does in swresample.
void mix_other(position_matrix& m, position_mask in, position_mask out, const downmix_levels& levels) {
	auto missing = [&](int p) { return has(in, p) && !has(out, p); };
	auto speaker = [&](int p) { return has(out, p) ? p : -1; };
	double down = levels.height;

	// What the output's speakers stand for in BS.2051's terms. FFmpeg's back pair is at 110 degrees
	// in 5.1, and at 135 degrees in 7.1, whose side pair is at 90 degrees.
	bool back = has(out, BL), sides_too = has(out, SL);
	int m110[2] = {back && !sides_too ? BL : !back && sides_too ? speaker(SL) : -1, back && !sides_too ? speaker(BR) : !back && sides_too ? speaker(SR) : -1};
	int m135[2] = {back && sides_too ? BL : -1, back && sides_too ? speaker(BR) : -1};
	int m090[2] = {back && sides_too ? SL : -1, back && sides_too ? speaker(SR) : -1};
	int m030[2] = {speaker(FL), speaker(FR)};
	int m000 = speaker(FC);
	int u030[2] = {speaker(TFL), speaker(TFR)};
	int u110[2] = {speaker(TEGU_SPEAKER_TOP_SURROUND_LEFT), speaker(TEGU_SPEAKER_TOP_SURROUND_RIGHT)};
	int u135[2] = {speaker(TBL), speaker(TBR)};
	int uh180 = speaker(TBC);

	// Applies the rule when the output has each of its speakers
	auto fold = [&](int from, std::initializer_list<target> to) {
		for (const target& t : to) {
			if (t.speaker < 0)
				return false;
		}
		for (const target& t : to)
			m[size_t(t.speaker)][size_t(from)] += t.gain;
		return true;
	};

	for (int s = 0; s < 2; s++) {
		int wide = s == 0 ? WL : WR;
		if (missing(wide))
			fold(wide, {{m110[s], third}, {m030[s], two_thirds}}) || fold(wide, {{m030[s], r}, {m090[s], r}}) || fold(wide, {{m030[s], 1}});

		for (int side_surround : {s == 0 ? TEGU_SPEAKER_SIDE_SURROUND_LEFT : TEGU_SPEAKER_SIDE_SURROUND_RIGHT, s == 0 ? TEGU_SPEAKER_SURROUND_DIRECT_LEFT : TEGU_SPEAKER_SURROUND_DIRECT_RIGHT}) {
			if (missing(side_surround))
				fold(side_surround, {{m090[s], 1}}) || fold(side_surround, {{m030[s], r}, {m110[s], r}}) || fold(side_surround, {{m030[s], r}});
		}

		int top_side = s == 0 ? TSL : TSR;
		if (missing(top_side)) {
			fold(top_side, {{u030[s], r}, {u110[s], r}}) || fold(top_side, {{u030[s], r}, {u135[s], r}}) || fold(top_side, {{m090[s], down}}) ||
				fold(top_side, {{u030[s], r}, {m110[s], down * r}}) || fold(top_side, {{m030[s], down * r}, {m110[s], down * r}}) || fold(top_side, {{m030[s], down * r}});
		}

		int top_surround = s == 0 ? TEGU_SPEAKER_TOP_SURROUND_LEFT : TEGU_SPEAKER_TOP_SURROUND_RIGHT;
		if (missing(top_surround)) {
			fold(top_surround, {{u135[s], 1}}) || fold(top_surround, {{u030[s], r}, {uh180, r}}) || fold(top_surround, {{m110[s], down}}) ||
				fold(top_surround, {{m135[s], down}}) || fold(top_surround, {{m030[s], down * r}});
		}

		int top_back = s == 0 ? TBL : TBR;
		if (missing(top_back)) {
			fold(top_back, {{u110[s], 1}}) || fold(top_back, {{u030[s], r}, {uh180, r}}) || fold(top_back, {{m135[s], down}}) ||
				fold(top_back, {{m110[s], down}}) || fold(top_back, {{m030[s], down * r}});
		}

		int bottom = s == 0 ? BFL : BFR;
		if (missing(bottom))
			fold(bottom, {{m030[s], 1}});
	}

	if (missing(TFC))
		fold(TFC, {{u030[0], r}, {u030[1], r}}) || fold(TFC, {{m000, down}}) || fold(TFC, {{m030[0], down * r}, {m030[1], down * r}});
	if (missing(TBC)) {
		fold(TBC, {{u135[0], r}, {u135[1], r}}) || fold(TBC, {{u110[0], r}, {u110[1], r}}) || fold(TBC, {{m135[0], down * r}, {m135[1], down * r}}) ||
			fold(TBC, {{m110[0], down * r}, {m110[1], down * r}}) || fold(TBC, {{m030[0], down * 0.5}, {m030[1], down * 0.5}});
	}
	if (missing(TC)) {
		fold(TC, {{u030[0], 0.5}, {u030[1], 0.5}, {u135[0], 0.5}, {u135[1], 0.5}}) || fold(TC, {{u030[0], 0.5}, {u030[1], 0.5}, {u110[0], 0.5}, {u110[1], 0.5}}) ||
			fold(TC, {{u030[0], third}, {u030[1], third}, {uh180, third}}) ||
			fold(TC, {{u030[0], 0.5}, {u030[1], 0.5}, {m135[0], down * 0.5}, {m135[1], down * 0.5}}) ||
			fold(TC, {{u030[0], 0.5}, {u030[1], 0.5}, {m110[0], down * 0.5}, {m110[1], down * 0.5}}) ||
			fold(TC, {{m030[0], down * 0.5}, {m030[1], down * 0.5}, {m135[0], down * 0.5}, {m135[1], down * 0.5}}) ||
			fold(TC, {{m030[0], down * 0.5}, {m030[1], down * 0.5}, {m110[0], down * 0.5}, {m110[1], down * 0.5}}) ||
			fold(TC, {{m030[0], down * 0.5}, {m030[1], down * 0.5}});
	}
	if (missing(BFC))
		fold(BFC, {{m000, 1}}) || fold(BFC, {{m030[0], r}, {m030[1], r}});

	// A second low frequency channel shares the first's speaker, both at -3 dB, as BS.2127-1 has it
	// for 22.2. Without that speaker, it mixes in as the first does.
	if (missing(LFE2)) {
		if (has(out, LFE)) {
			m[LFE][LFE2] += r;
			if (has(in, LFE))
				m[LFE][LFE] = r;
		} else if (has(out, FC)) {
			m[FC][LFE2] += levels.lfe;
		} else if (has(out, FL) || has(out, FR)) {
			m[FL][LFE2] += levels.lfe * r;
			m[FR][LFE2] += levels.lfe * r;
		}
	}
}

// Where a channel plays when the output has no speaker of its own for it: downmix left and right
// carry stereo, and binaural left and right are already rendered for headphones
int playing_position(tegu_speaker s, position_mask out) {
	switch (s) {
	case TEGU_SPEAKER_DOWNMIX_LEFT:
	case TEGU_SPEAKER_BINAURAL_LEFT:
		return has(out, s) ? int(s) : int(FL);
	case TEGU_SPEAKER_DOWNMIX_RIGHT:
	case TEGU_SPEAKER_BINAURAL_RIGHT:
		return has(out, s) ? int(s) : int(FR);
	default:
		return has_position(s) && int(s) < position_count ? int(s) : -1;
	}
}

std::vector<double> base_mix_matrix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const downmix_levels& levels) {
	position_mask out = 0;
	for (tegu_speaker s : output) {
		if (has_position(s) && int(s) < position_count)
			out |= position_mask(1) << unsigned(s);
	}

	// The position each input channel plays at. One channel is mono wherever it is, as swresample
	// takes it.
	std::vector<int> playing;
	position_mask in = 0;
	for (tegu_speaker s : input) {
		int p = playing_position(s, out);
		if (input.size() == 1 && p >= 0)
			p = FC;
		playing.push_back(p);
		if (p >= 0)
			in |= position_mask(1) << unsigned(p);
	}

	auto m = std::make_unique<position_matrix>();
	for (int p = 0; p < position_count; p++) {
		if (has(in & out, p))
			(*m)[size_t(p)][size_t(p)] = 1;
	}
	mix_classic(*m, in, out, levels);
	mix_other(*m, in, out, levels);

	std::vector<double> matrix(output.size() * input.size(), 0.0);
	for (size_t o = 0; o < output.size(); o++) {
		int to = playing_position(output[o], out);
		if (to < 0)
			continue; // a speaker of unknown position
		for (size_t i = 0; i < input.size(); i++) {
			if (playing[i] >= 0)
				matrix[o * input.size() + i] = (*m)[size_t(to)][size_t(playing[i])];
		}
	}
	return matrix;
}

}

double downmix_factor(double decibels) {
	return std::exp2(decibels / 6);
}

double downmix_decibels(double factor) {
	return 6 * std::log2(factor);
}

std::pair<double, double> balance_gains(int balance) {
	int clamped = std::clamp(balance, -100, 100);
	double left = clamped > 0 ? 1.0 - double(clamped) / 100.0 : 1.0;
	double right = clamped < 0 ? 1.0 + double(clamped) / 100.0 : 1.0;
	return {left, right};
}

upmix_mode effective_upmix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, upmix_mode mode, bool to_mono) {
	if (to_mono || mode == upmix_mode::off)
		return upmix_mode::off;
	size_t left = 0, right = 0;
	bool is_downmix = false;
	if (!stereo_pair(input, left, right, is_downmix) || !output_has_upmix_targets(output))
		return upmix_mode::off;
	return is_downmix ? upmix_mode::matrix : mode;
}

std::vector<double> mix_matrix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const mix_options& options) {
	std::vector<double> matrix;
	if (options.mono) {
		std::vector<double> base = base_mix_matrix(input, output, options.levels);
		std::vector<double> mono_row = base_mix_matrix(input, layouts::mono, options.levels);
		matrix.assign(output.size() * input.size(), 0.0);
		for (size_t o = 0; o < output.size(); o++) {
			if (!has_position(output[o]))
				continue;
			if (is_lfe(output[o])) {
				for (size_t i = 0; i < input.size(); i++)
					matrix[o * input.size() + i] = base[o * input.size() + i];
			} else {
				for (size_t i = 0; i < input.size(); i++)
					matrix[o * input.size() + i] = mono_row[i];
			}
		}
	} else if (upmix_mode upmix = effective_upmix(input, output, options.upmix, false); upmix != upmix_mode::off) {
		size_t left = 0, right = 0;
		bool is_downmix = false;
		stereo_pair(input, left, right, is_downmix);
		matrix.assign(output.size() * input.size(), 0.0);
		if (upmix == upmix_mode::copy) {
			for (size_t o = 0; o < output.size(); o++) {
				switch (output[o]) {
				case FL: case BL: case SL: case FLC: case WL:
					matrix[o * input.size() + left] = 1.0;
					break;
				case FR: case BR: case SR: case FRC: case WR:
					matrix[o * input.size() + right] = 1.0;
					break;
				case FC: case BC:
					matrix[o * input.size() + left] = 0.5;
					matrix[o * input.size() + right] = 0.5;
					break;
				default:
					break;
				}
			}
		} else {
			// Passive Dolby Surround decoder: L' = Lt, R' = Rt, C' = r * (Lt + Rt),
			// S' = r * (Lt - Rt) split at constant power across all surround speakers.
			size_t surround_count = 0;
			for (tegu_speaker s : output) {
				if (is_matrix_surround(s))
					surround_count++;
			}
			double surround_weight = surround_count > 0 ? r / std::sqrt(double(surround_count)) : 0.0;
			for (size_t o = 0; o < output.size(); o++) {
				if (output[o] == FL) {
					matrix[o * input.size() + left] = 1.0;
				} else if (output[o] == FR) {
					matrix[o * input.size() + right] = 1.0;
				} else if (output[o] == FC) {
					matrix[o * input.size() + left] = r;
					matrix[o * input.size() + right] = r;
				} else if (is_matrix_surround(output[o])) {
					matrix[o * input.size() + left] = surround_weight;
					matrix[o * input.size() + right] = -surround_weight;
				}
			}
		}
	} else {
		matrix = base_mix_matrix(input, output, options.levels);
	}

	if (options.prevent_clipping && !input.empty()) {
		// With the crossover, each LFE also gets its share of the summed bass of the other speakers
		size_t lfe_count = 0;
		std::vector<double> main_sum(input.size(), 0.0);
		if (options.bass_to_lfe) {
			for (size_t o = 0; o < output.size(); o++) {
				if (is_lfe(output[o]))
					lfe_count++;
				else if (has_position(output[o])) {
					for (size_t i = 0; i < input.size(); i++)
						main_sum[i] += matrix[o * input.size() + i];
				}
			}
		}

		double max_sum = 0;
		for (size_t o = 0; o < output.size(); o++) {
			bool gets_bass = lfe_count > 0 && is_lfe(output[o]);
			double sum = 0;
			for (size_t i = 0; i < input.size(); i++) {
				sum += std::fabs(matrix[o * input.size() + i]);
				if (gets_bass)
					sum += std::fabs(main_sum[i]) / double(lfe_count);
			}
			max_sum = std::max(max_sum, sum);
		}
		if (max_sum > 1.0) {
			double scale = 1.0 / max_sum;
			for (double& weight : matrix)
				weight *= scale;
		}
	}

	if (options.balance != 0) {
		auto [left_gain, right_gain] = balance_gains(options.balance);
		for (size_t o = 0; o < output.size(); o++) {
			int side_dir = speaker_side(output[o]);
			if (side_dir == 0)
				continue;
			double gain = side_dir < 0 ? left_gain : right_gain;
			for (size_t i = 0; i < input.size(); i++)
				matrix[o * input.size() + i] *= gain;
		}
	}
	return matrix;
}

levels_in_use downmix_levels_in_use(std::span<const tegu_speaker> output, bool to_mono) {
	// Every speaker of the named layouts at once, which takes each fold that uses a level, as each
	// fold applies to a channel the output lacks. Downmix and binaural pairs play as they are.
	speaker_layout every;
	for (const layouts::named_layout& l : layouts::named) {
		for (tegu_speaker s : l.speakers) {
			bool as_is = s == DL || s == DR || s == TEGU_SPEAKER_BINAURAL_LEFT || s == TEGU_SPEAKER_BINAURAL_RIGHT;
			if (!as_is && std::ranges::find(every, s) == every.end())
				every.push_back(s);
		}
	}

	// A level counts when another value of it changes the mix
	mix_options options;
	options.mono = to_mono;
	std::vector<double> base = mix_matrix(every, output, options);
	auto changes = [&](double downmix_levels::*level) {
		mix_options other = options;
		other.levels.*level += 0.5;
		return mix_matrix(every, output, other) != base;
	};
	return {changes(&downmix_levels::center), changes(&downmix_levels::surround), changes(&downmix_levels::height), changes(&downmix_levels::lfe)};
}

channel_mix::channel_mix(std::span<const tegu_speaker> input, std::span<const tegu_speaker> output, const mix_options& options, int sample_rate)
	: m_inputs(int(input.size())), m_outputs(int(output.size())) {
	std::vector<double> matrix = mix_matrix(input, output, options);

	if (effective_upmix(input, output, options.upmix, options.mono) == upmix_mode::matrix && sample_rate > 0) {
		bool is_downmix = false;
		stereo_pair(input, m_left_in, m_right_in, is_downmix);
		for (size_t o = 0; o < output.size(); o++) {
			if (!is_matrix_surround(output[o]))
				continue;
			// The matrix already carries surround_weight * clip_scale * balance_gain
			double gain = matrix[o * input.size() + m_left_in] / r;
			m_surround_targets.push_back({o, float(gain)});
			matrix[o * input.size() + m_left_in] = 0;
			matrix[o * input.size() + m_right_in] = 0;
		}
		if (!m_surround_targets.empty()) {
			m_matrix_surround = true;
			if (matrix_surround_highpass_hz < 0.45 * double(sample_rate)) {
				m_surround_hp = biquad::highpass(matrix_surround_highpass_hz, double(sample_rate));
				m_use_hp = true;
			}
			if (matrix_surround_lowpass_hz < 0.45 * double(sample_rate)) {
				m_surround_lp = biquad::lowpass(matrix_surround_lowpass_hz, double(sample_rate));
				m_use_lp = true;
			}
			auto delay_samples = size_t(std::max<long long>(0, std::llround(matrix_surround_delay_seconds * double(sample_rate))));
			m_delay_ring.assign(delay_samples, 0.0f);
		}
	}

	m_matrix.reserve(matrix.size());
	for (double f : matrix)
		m_matrix.push_back(float(f));

	// Each output channel taken whole from one input channel, or silent, copies instead of mixing
	if (!m_matrix_surround) {
		m_copies = true;
		m_source.assign(size_t(m_outputs), -1);
		for (int o = 0; o < m_outputs && m_copies; o++) {
			for (int i = 0; i < m_inputs; i++) {
				double f = matrix[size_t(o * m_inputs + i)];
				if (f == 0)
					continue;
				if (f != 1 || m_source[size_t(o)] >= 0)
					m_copies = false;
				m_source[size_t(o)] = i;
			}
		}
		if (m_copies && m_inputs == m_outputs) {
			m_identity = true;
			for (int o = 0; o < m_outputs; o++) {
				if (m_source[size_t(o)] != o)
					m_identity = false;
			}
		}
	}
}

void channel_mix::apply(const float* input, size_t frames, float* output) {
	auto ins = size_t(m_inputs);
	auto outs = size_t(m_outputs);
	if (m_identity) {
		std::memcpy(output, input, frames * outs * sizeof(float));
		return;
	}
	if (m_copies) {
		for (size_t f = 0; f < frames; f++) {
			for (size_t o = 0; o < outs; o++) {
				int from = m_source[o];
				output[f * outs + o] = from >= 0 ? input[f * ins + size_t(from)] : 0.0f;
			}
		}
		return;
	}
	for (size_t f = 0; f < frames; f++) {
		const float* in = input + f * ins;
		float* out = output + f * outs;
		for (size_t o = 0; o < outs; o++) {
			const float* row = m_matrix.data() + o * ins;
			float sum = 0;
			for (size_t i = 0; i < ins; i++)
				sum += row[i] * in[i];
			out[o] = sum;
		}
		if (m_matrix_surround) {
			double s = r * (double(in[m_left_in]) - double(in[m_right_in]));
			if (m_use_hp)
				s = m_surround_hp.process(s);
			if (m_use_lp)
				s = m_surround_lp.process(s);
			float delayed = float(s);
			if (!m_delay_ring.empty()) {
				delayed = m_delay_ring[m_delay_pos];
				m_delay_ring[m_delay_pos] = float(s);
				if (++m_delay_pos == m_delay_ring.size())
					m_delay_pos = 0;
			}
			for (const surround_target& target : m_surround_targets)
				out[target.channel] = delayed * target.gain;
		}
	}
}

void channel_mix::reset() {
	m_surround_hp.reset();
	m_surround_lp.reset();
	std::ranges::fill(m_delay_ring, 0.0f);
	m_delay_pos = 0;
}

}
