#include "audio/hrtf.hpp"

#include "audio/resampler.hpp"
#include "resource.h"
#include "util/file_bytes.hpp"

#include <mysofa.h>
#include <pffft/pffft.h>
#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>

namespace tegu {

namespace {

// The equalization boosts no frequency by more than this, so the bass the measurement's speaker
// couldn't play and the deepest notches don't become noise
constexpr double max_boost = 10; // 20 dB

// Width of the smoothing of the average power spectrum, in octaves
constexpr double smoothing_octaves = 1.0 / 3;

// pffft takes buffers aligned to 16 bytes, which operator new gives
static_assert(__STDCPP_DEFAULT_NEW_ALIGNMENT__ >= 16);

std::string mysofa_error_message(int err) {
	switch (err) {
	case MYSOFA_OK: return {};
	case MYSOFA_INVALID_FORMAT: return "Not a valid SOFA file.";
	case MYSOFA_UNSUPPORTED_FORMAT: return "Unsupported SOFA format (only SimpleFreeFieldHRIR is supported).";
	case MYSOFA_NO_MEMORY: return "Out of memory while reading SOFA file.";
	case MYSOFA_READ_ERROR: return "Could not read SOFA file.";
	case MYSOFA_INVALID_ATTRIBUTES: return "SOFA file has invalid attributes.";
	case MYSOFA_INVALID_DIMENSIONS: return "SOFA file has invalid dimensions.";
	case MYSOFA_INVALID_DIMENSION_LIST: return "SOFA file has an invalid dimension list.";
	case MYSOFA_INVALID_COORDINATE_TYPE: return "SOFA file uses an unsupported coordinate type.";
	case MYSOFA_ONLY_EMITTER_WITH_ECI_SUPPORTED:
	case MYSOFA_ONLY_DELAYS_WITH_IR_OR_MR_SUPPORTED:
	case MYSOFA_ONLY_THE_SAME_SAMPLING_RATE_SUPPORTED:
	case MYSOFA_RECEIVERS_WITH_RCI_SUPPORTED:
	case MYSOFA_RECEIVERS_WITH_CARTESIAN_SUPPORTED:
	case MYSOFA_INVALID_RECEIVER_POSITIONS:
	case MYSOFA_ONLY_SOURCES_WITH_MC_SUPPORTED:
		return "SOFA file layout is not supported for headphone virtualization.";
	default:
		return "Could not load SOFA file (error " + std::to_string(err) + ").";
	}
}

// Bakes a non-negative fractional sample delay into an impulse response using linear interpolation
std::vector<float> apply_delay(std::span<const float> ir, double delay_samples) {
	double clamped = std::max(0.0, delay_samples);
	auto int_delay = size_t(std::floor(clamped));
	float frac = float(clamped - double(int_delay));
	size_t out_len = ir.size() + int_delay + (frac > 0.0f ? 1 : 0);
	std::vector<float> out(out_len, 0.0f);
	if (frac == 0.0f) {
		std::copy(ir.begin(), ir.end(), out.begin() + ptrdiff_t(int_delay));
	} else {
		float w0 = 1.0f - frac;
		float w1 = frac;
		for (size_t i = 0; i < ir.size(); i++) {
			out[int_delay + i] += w0 * ir[i];
			out[int_delay + i + 1] += w1 * ir[i];
		}
	}
	return out;
}

// Real FFTs of one size, with spectra in pffft's ordered layout: bin 0 and the Nyquist bin first,
// then the real and imaginary parts of each bin in between
class real_fft {
public:
	explicit real_fft(size_t size) : m_size(size), m_setup(pffft_new_setup(int(size), PFFFT_REAL)), m_work(size) {}
	~real_fft() { pffft_destroy_setup(m_setup); }
	real_fft(const real_fft&) = delete;
	real_fft& operator=(const real_fft&) = delete;

	void forward(const float* in, float* out) { pffft_transform_ordered(m_setup, in, out, m_work.data(), PFFFT_FORWARD); }

	// Scaled, so it undoes forward()
	void backward(const float* in, float* out) {
		pffft_transform_ordered(m_setup, in, out, m_work.data(), PFFFT_BACKWARD);
		for (size_t i = 0; i < m_size; i++)
			out[i] /= float(m_size);
	}

private:
	size_t m_size;
	PFFFT_Setup* m_setup;
	std::vector<float> m_work;
};

// The share of the sphere nearer to each measurement than to any other, its spherical Voronoi cell,
// from the measurement nearest to each point of a dense even lattice. A set that leaves part of the
// sphere out gives that part to the measurements nearest it.
std::vector<double> solid_angle_weights(MYSOFA_LOOKUP* lookup, unsigned measurements) {
	constexpr unsigned points_per_measurement = 64;
	const size_t points = size_t(measurements) * points_per_measurement;
	std::vector<double> weights(measurements, 0.0);
	const double golden_angle = std::numbers::pi * (3 - std::sqrt(5.0));
	for (size_t i = 0; i < points; i++) {
		// A Fibonacci lattice, which spreads the points evenly over the sphere
		double z = 1 - 2 * (double(i) + 0.5) / double(points);
		double ring = std::sqrt(1 - z * z);
		double angle = golden_angle * double(i);
		float c[3] = {float(ring * std::cos(angle)), float(ring * std::sin(angle)), float(z)};
		int nearest = mysofa_lookup(lookup, c);
		if (nearest >= 0 && unsigned(nearest) < measurements)
			weights[size_t(nearest)] += 1.0 / double(points);
	}
	return weights;
}

// The minimum-phase impulse response of the diffuse-field equalization: the inverse of the power
// spectrum averaged over the measurements, each weighted by its solid angle, and both ears, smoothed
// to a third of an octave and limited to max_boost, made minimum phase through the real cepstrum
std::vector<float> diffuse_field_equalizer(const MYSOFA_HRTF& hrtf, const std::vector<double>& weights) {
	const size_t n = hrtf.N;
	const size_t size = std::max<size_t>(2048, std::bit_ceil(4 * n));
	const size_t bins = size / 2 + 1;
	real_fft fft(size);
	std::vector<float> time(size), spectrum(size);

	// The average power of each bin, each measurement weighted by the share of the sphere it stands
	// for, and both ears alike
	std::vector<double> power(bins, 0.0);
	for (unsigned m = 0; m < hrtf.M; m++) {
		for (unsigned ear = 0; ear < hrtf.R; ear++) {
			std::fill(time.begin(), time.end(), 0.0f);
			std::copy_n(hrtf.DataIR.values + (size_t(m) * hrtf.R + ear) * n, n, time.begin());
			fft.forward(time.data(), spectrum.data());
			double w = weights[m] / hrtf.R;
			power[0] += w * double(spectrum[0]) * spectrum[0];
			power[bins - 1] += w * double(spectrum[1]) * spectrum[1];
			for (size_t k = 1; k < bins - 1; k++)
				power[k] += w * (double(spectrum[2 * k]) * spectrum[2 * k] + double(spectrum[2 * k + 1]) * spectrum[2 * k + 1]);
		}
	}

	// Smoothed over fractional octaves, as the ear hears, so single measurements' notches don't
	// become peaks of the inverse
	std::vector<double> smoothed(bins);
	double half_width = std::exp2(smoothing_octaves / 2);
	for (size_t k = 1; k < bins; k++) {
		auto low = size_t(std::floor(double(k) / half_width));
		auto high = std::min(bins - 1, size_t(std::ceil(double(k) * half_width)));
		low = std::max<size_t>(low, 1);
		double sum = 0;
		for (size_t j = low; j <= high; j++)
			sum += power[j];
		smoothed[k] = sum / double(high - low + 1);
	}
	smoothed[0] = smoothed[1];

	// The log of the inverse magnitude, then its real cepstrum
	for (size_t k = 0; k < bins; k++) {
		double gain = std::min(max_boost, 1 / std::sqrt(std::max(smoothed[k], 1e-20)));
		double log_gain = std::log(gain);
		if (k == 0)
			spectrum[0] = float(log_gain);
		else if (k == bins - 1)
			spectrum[1] = float(log_gain);
		else {
			spectrum[2 * k] = float(log_gain);
			spectrum[2 * k + 1] = 0;
		}
	}
	std::vector<float> cepstrum(size);
	fft.backward(spectrum.data(), cepstrum.data());

	// Folding the cepstrum onto its causal half gives the minimum-phase log spectrum
	time[0] = cepstrum[0];
	for (size_t i = 1; i < size / 2; i++)
		time[i] = 2 * cepstrum[i];
	time[size / 2] = cepstrum[size / 2];
	std::fill(time.begin() + std::ptrdiff_t(size / 2 + 1), time.end(), 0.0f);
	fft.forward(time.data(), spectrum.data());
	spectrum[0] = float(std::exp(spectrum[0]));
	spectrum[1] = float(std::exp(spectrum[1]));
	for (size_t k = 1; k < bins - 1; k++) {
		std::complex<double> z = std::exp(std::complex<double>(spectrum[2 * k], spectrum[2 * k + 1]));
		spectrum[2 * k] = float(z.real());
		spectrum[2 * k + 1] = float(z.imag());
	}
	fft.backward(spectrum.data(), time.data());

	// Half the FFT's length, its last quarter faded out
	size_t length = size / 2;
	size_t fade = length / 4;
	for (size_t i = 0; i < fade; i++)
		time[length - fade + i] *= float(0.5 * (1 + std::cos(std::numbers::pi * double(i + 1) / double(fade))));
	return std::vector<float>(time.begin(), time.begin() + std::ptrdiff_t(length));
}

// The response convolved with a filter through the FFT, from the filter's spectrum in the ordered
// layout at the FFT's size, which holds both lengths
std::vector<float> convolve(real_fft& fft, std::span<const float> ir, const std::vector<float>& filter_spectrum, size_t filter_length) {
	size_t size = filter_spectrum.size();
	size_t length = ir.size() + filter_length - 1;
	std::vector<float> time(size, 0.0f), spectrum(size);
	std::copy(ir.begin(), ir.end(), time.begin());
	fft.forward(time.data(), spectrum.data());
	spectrum[0] *= filter_spectrum[0];
	spectrum[1] *= filter_spectrum[1];
	for (size_t k = 1; k < size / 2; k++) {
		std::complex<float> product = std::complex<float>(spectrum[2 * k], spectrum[2 * k + 1]) * std::complex<float>(filter_spectrum[2 * k], filter_spectrum[2 * k + 1]);
		spectrum[2 * k] = product.real();
		spectrum[2 * k + 1] = product.imag();
	}
	fft.backward(spectrum.data(), time.data());
	time.resize(length);
	return time;
}

// The impulse response at the resampler's output rate, scaled so its frequency response keeps its
// gain
std::vector<float> resample_response(resampler& r, const std::vector<float>& ir, int from, int to) {
	if (from == to)
		return ir;
	std::vector<float> out;
	r.process(ir.data(), ir.size(), out);
	r.flush(out);
	float scale = float(double(from) / to);
	for (float& s : out)
		s *= scale;
	return out;
}

}

bool is_surround_layout(std::span<const tegu_speaker> speakers) {
	return std::ranges::any_of(speakers, [](tegu_speaker s) {
		switch (s) {
		case TEGU_SPEAKER_FRONT_LEFT:
		case TEGU_SPEAKER_FRONT_RIGHT:
		case TEGU_SPEAKER_FRONT_CENTER:
		case TEGU_SPEAKER_DOWNMIX_LEFT:
		case TEGU_SPEAKER_DOWNMIX_RIGHT:
			return false;
		default:
			return speaker_direction(s).has_value();
		}
	});
}

hrtf_set::~hrtf_set() {
	if (m_neighborhood)
		mysofa_neighborhood_free(m_neighborhood);
	if (m_lookup)
		mysofa_lookup_free(m_lookup);
	if (m_hrtf)
		mysofa_free(m_hrtf);
}

std::unique_ptr<hrtf_set> hrtf_set::load_memory(std::span<const uint8_t> data, std::string& error) {
	error.clear();
	if (data.empty() || data.size() > size_t(std::numeric_limits<long>::max())) {
		error = "SOFA file is empty or too large.";
		return nullptr;
	}

	// libmysofa's own open, without its resampling, which the virtualizer does for the few responses
	// it takes, and without its loudness normalization, which the equalization does instead
	int err = MYSOFA_OK;
	std::unique_ptr<hrtf_set> result(new hrtf_set);
	result->m_hrtf = mysofa_load_data(reinterpret_cast<const char*>(data.data()), data.size(), &err);
	if (!result->m_hrtf || err != MYSOFA_OK || (err = mysofa_check(result->m_hrtf)) != MYSOFA_OK) {
		error = mysofa_error_message(err != MYSOFA_OK ? err : MYSOFA_INVALID_FORMAT);
		return nullptr;
	}
	MYSOFA_HRTF& hrtf = *result->m_hrtf;
	if (hrtf.N == 0 || hrtf.R != 2 || hrtf.DataSamplingRate.elements != 1 || hrtf.DataSamplingRate.values[0] < 8000) {
		error = mysofa_error_message(MYSOFA_INVALID_FORMAT);
		return nullptr;
	}
	mysofa_tocartesian(result->m_hrtf);
	if (hrtf.SourcePosition.elements != hrtf.C * hrtf.M) {
		error = mysofa_error_message(MYSOFA_INVALID_FORMAT);
		return nullptr;
	}
	result->m_lookup = mysofa_lookup_init(result->m_hrtf);
	result->m_neighborhood = result->m_lookup ? mysofa_neighborhood_init_withstepdefine(result->m_hrtf, result->m_lookup, MYSOFA_DEFAULT_NEIGH_STEP_ANGLE, MYSOFA_DEFAULT_NEIGH_STEP_RADIUS) : nullptr;
	if (!result->m_neighborhood) {
		error = mysofa_error_message(MYSOFA_INTERNAL_ERROR);
		return nullptr;
	}
	result->m_sample_rate = int(std::lround(hrtf.DataSamplingRate.values[0]));

	// The equalizer's spectrum at an FFT size that holds a response with the longest delay of the set
	// convolved with it
	std::vector<float> equalizer = diffuse_field_equalizer(hrtf, solid_angle_weights(result->m_lookup, hrtf.M));
	float longest_delay = 0;
	for (unsigned i = 0; i < hrtf.DataDelay.elements; i++)
		longest_delay = std::max(longest_delay, hrtf.DataDelay.values[i]);
	result->m_equalizer_length = equalizer.size();
	size_t size = std::bit_ceil(size_t(hrtf.N) + size_t(std::ceil(longest_delay)) + 1 + equalizer.size());
	equalizer.resize(size, 0.0f);
	result->m_equalizer_spectrum.resize(size);
	real_fft(size).forward(equalizer.data(), result->m_equalizer_spectrum.data());
	return result;
}

std::unique_ptr<hrtf_set> hrtf_set::load_default(std::string& error) {
	HMODULE module = GetModuleHandleW(nullptr);
	HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(IDR_DEFAULT_HRTF), RT_RCDATA);
	if (!found) {
		error = "Bundled default HRTF resource is missing.";
		return nullptr;
	}
	HGLOBAL loaded = LoadResource(module, found);
	const void* data = loaded ? LockResource(loaded) : nullptr;
	DWORD size = SizeofResource(module, found);
	if (!data || size == 0) {
		error = "Could not read bundled default HRTF resource.";
		return nullptr;
	}
	return load_memory(std::span<const uint8_t>(static_cast<const uint8_t*>(data), size_t(size)), error);
}

std::unique_ptr<hrtf_set> hrtf_set::load_file(const std::filesystem::path& path, std::string& error) {
	error.clear();
	std::optional<std::vector<uint8_t>> bytes = read_file_bytes(path);
	if (!bytes) {
		error = "Could not open SOFA file.";
		return nullptr;
	}
	return load_memory(*bytes, error);
}

bool hrtf_set::validate_file(const std::filesystem::path& path, std::string& error) {
	return load_file(path, error) != nullptr;
}

std::vector<std::array<float, 3>> hrtf_set::measured_directions() const {
	std::vector<std::array<float, 3>> directions;
	if (!m_hrtf)
		return directions;
	for (unsigned m = 0; m < m_hrtf->M; m++) {
		const float* p = m_hrtf->SourcePosition.values + size_t(m) * m_hrtf->C;
		float r = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
		directions.push_back({p[0] / r, p[1] / r, p[2] / r});
	}
	return directions;
}

std::vector<stereo_ir> hrtf_set::get_hrirs_cartesian(std::span<const std::array<float, 3>> points, int sample_rate) const {
	std::vector<stereo_ir> responses(points.size());
	if (!m_hrtf || sample_rate <= 0)
		return responses;

	// One FFT and one resampler for every response, since making them takes longer than using them
	const size_t n = m_hrtf->N;
	real_fft fft(m_equalizer_spectrum.size());
	resampler r(resampler_kind::sinc, 1, resampler::default_zero_crossings);
	r.set_rates(m_sample_rate, sample_rate);
	std::vector<float> fir(n * 2);
	for (size_t p = 0; p < points.size(); p++) {
		float c[3] = {points[p][0], points[p][1], points[p][2]};
		int nearest = mysofa_lookup(m_lookup, c);
		if (nearest < 0)
			continue;
		int* neighbors = mysofa_neighborhood(m_neighborhood, nearest);
		float delays[2] = {};
		const float* both = mysofa_interpolate(m_hrtf, c, nearest, neighbors, fir.data(), delays);

		// The delays are in samples, as AES69 has Data.Delay
		stereo_ir& out = responses[p];
		for (int ear = 0; ear < 2; ear++) {
			std::vector<float> delayed = apply_delay(std::span<const float>(both + size_t(ear) * n, n), double(delays[ear]));
			std::vector<float> equalized = convolve(fft, delayed, m_equalizer_spectrum, m_equalizer_length);
			(ear == 0 ? out.left : out.right) = resample_response(r, equalized, m_sample_rate, sample_rate);
		}
		size_t len = std::max(out.left.size(), out.right.size());
		out.left.resize(len, 0.0f);
		out.right.resize(len, 0.0f);
	}
	return responses;
}

stereo_ir hrtf_set::get_hrir_cartesian(float x, float y, float z, int sample_rate) const {
	std::array<float, 3> point = {x, y, z};
	return std::move(get_hrirs_cartesian({&point, 1}, sample_rate).front());
}

stereo_ir hrtf_set::get_hrir(direction dir, int sample_rate) const {
	float coords[3] = {dir.azimuth_deg, dir.elevation_deg, 1.0f};
	mysofa_s2c(coords);
	return get_hrir_cartesian(coords[0], coords[1], coords[2], sample_rate);
}

std::vector<stereo_ir> hrtf_virtualizer::build_filters(std::span<const tegu_speaker> speakers, const hrtf_set& hrtf, int sample_rate, float lfe_gain) {
	// The responses of the speakers that have a direction, all at once
	std::vector<std::array<float, 3>> points;
	for (tegu_speaker sp : speakers) {
		if (std::optional<direction> dir = speaker_direction(sp)) {
			std::array<float, 3> c = {dir->azimuth_deg, dir->elevation_deg, 1.0f};
			mysofa_s2c(c.data());
			points.push_back(c);
		}
	}
	std::vector<stereo_ir> responses = hrtf.get_hrirs_cartesian(points, sample_rate);

	std::vector<stereo_ir> filters(speakers.size());
	size_t max_len = 1;
	size_t next = 0;
	for (size_t i = 0; i < speakers.size(); i++) {
		tegu_speaker sp = speakers[i];
		if (speaker_direction(sp)) {
			filters[i] = std::move(responses[next++]);
		} else if (is_lfe(sp)) {
			if (lfe_gain > 0.0f) {
				filters[i].left = {lfe_gain};
				filters[i].right = {lfe_gain};
			}
		}
		max_len = std::max({max_len, filters[i].left.size(), filters[i].right.size()});
	}
	for (stereo_ir& f : filters) {
		if (!f.left.empty())
			f.left.resize(max_len, 0.0f);
		if (!f.right.empty())
			f.right.resize(max_len, 0.0f);
	}
	return filters;
}

hrtf_virtualizer::hrtf_virtualizer(std::span<const tegu_speaker> speakers, const hrtf_set& hrtf, int sample_rate, float lfe_gain)
	: m_convolver(build_filters(speakers, hrtf, sample_rate, lfe_gain)) {
}

}
