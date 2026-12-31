#include "fingerprint.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <numeric>

#ifdef TANGOTAGGER_FINGERPRINT_PFFFT
#include <pffft/pffft.h>
#endif

// The layout of an encoded fingerprint, all little endian:
//
//     1 byte     version, 2
//     2 bytes    duration, in 0.1s
//     2 bytes    music start, in 10ms
//     1 byte     tuning, cents, signed
//     2 bytes    bins
//     2 bytes    onsets
//     3 bytes    two bins: 12 pitch classes of 1 bit each, class 0 in the low
//                bit; the last half filled with zeros for an odd count
//     per onset  a varint of (time since the previous onset in 10ms) * 16 + strength
//
// The constants below are the ones fingerprint_lab measured (compact.py,
// then sweep.py for the sizes); a change to any of them changes what a
// stored fingerprint means, or how well the matching works, and should be
// measured there first. Measured, against version 1's 2 bits a pitch class
// and 4 onsets a second: the same 96% identified, 794 bytes a fingerprint
// after LZMA instead of 1,250. Coarser chroma (0.5s), fewer onsets (2.5 a
// second), coarser strengths (8 levels) or a shorter excerpt (60s) each cost
// identifications or let D'Arienzo's re-recordings through.

namespace tangotagger
{
	namespace
	{
		const double bin_seconds = 0.25;
		const double onsets_per_second = 3.0;
		const char format_version = 2;
		const double onset_unit = 0.01;          // seconds; the onset grid
		const double onset_sigma = 0.03;         // seconds an onset is rendered across

		const double coarse_hop = 0.2;
		const int coarse_max_lag = 150;          // frames: 30 seconds either way
		const int fft_size = 1024;
		const int coarse_frames = fft_size - coarse_max_lag - 1;
		const double fine_hop = 0.1;
		const int fine_lag = 10;                 // frames: a second either way of the coarse lag
		const int fine_scales = 13;              // 0.994 .. 1.006
		const int fine_min_overlap = 60;
		const double block_seconds = 8.0;
		const int block_slack = 8;               // onset units a block may slide
		const std::size_t prefilter_size = 300;
		const double duration_slack = 0.15;
		const std::size_t fine_candidates = 5;

		const double nan = std::numeric_limits<double>::quiet_NaN();

		// ---------------------------------------------------------------- making

		//! sqrt, centred and unit length: a frame's shape, not its level.
		void frame_shape(const float * in, double * out)
		{
			double mean = 0;
			for (int c = 0; c < 12; c++) mean += out[c] = std::sqrt(std::max(0.0f, in[c]));
			mean /= 12;
			double norm = 0;
			for (int c = 0; c < 12; c++) norm += (out[c] -= mean) * out[c];
			norm = std::sqrt(norm);
			for (int c = 0; c < 12; c++) out[c] = norm > 0 ? out[c] / norm : 0;
		}

		// ---------------------------------------------------------------- the FFT

#ifndef TANGOTAGGER_FINGERPRINT_PFFFT
		//! Radix-2 complex transform of fft_size points, for a build without
		//! pffft.
		class fft
		{
		public:
			fft()
			{
				m_twiddle.resize(fft_size / 2);
				m_inverse_twiddle.resize(fft_size / 2);
				for (int i = 0; i < fft_size / 2; i++)
				{
					m_twiddle[i] = std::polar(1.0f, static_cast<float>(-2.0 * 3.14159265358979323846 * i / fft_size));
					m_inverse_twiddle[i] = std::conj(m_twiddle[i]);
				}
				m_reverse.resize(fft_size);
				int bits = 0;
				while ((1 << bits) < fft_size) bits++;
				for (int i = 0; i < fft_size; i++)
				{
					int r = 0;
					for (int b = 0; b < bits; b++) r |= ((i >> b) & 1) << (bits - 1 - b);
					m_reverse[i] = r;
				}
			}

			void run(std::complex<float> * x, bool inverse) const
			{
				for (int i = 0; i < fft_size; i++)
					if (i < m_reverse[i]) std::swap(x[i], x[m_reverse[i]]);
				const std::complex<float> * twiddle = inverse ? m_inverse_twiddle.data() : m_twiddle.data();
				for (int len = 2; len <= fft_size; len <<= 1)
				{
					const int step = fft_size / len;
					for (int i = 0; i < fft_size; i += len)
						for (int j = 0; j < len / 2; j++)
						{
							const std::complex<float> w = twiddle[j * step];
							const std::complex<float> u = x[i + j], v = x[i + j + len / 2] * w;
							x[i + j] = u + v;
							x[i + j + len / 2] = u - v;
						}
				}
				if (inverse)
					for (int i = 0; i < fft_size; i++) x[i] /= static_cast<float>(fft_size);
			}

		private:
			std::vector<std::complex<float>> m_twiddle, m_inverse_twiddle;
			std::vector<int> m_reverse;
		};

		const fft & transform()
		{
			static const fft f;
			return f;
		}
#endif

		// ---------------------------------------------------------------- matching

		//! Chroma on a grid of `hop` seconds in normalised time - the file's
		//! time multiplied by `scale` - read `k` pitch classes on. Rows are
		//! unit length, or zero where there is nothing to compare.
		struct sequence
		{
			std::vector<double> x;    // 12 a frame
			std::vector<char> valid;
			std::size_t frames() const { return valid.size(); }
		};

		sequence chroma_sequence(const fingerprint & f, double scale, double hop, int k, std::size_t max_frames)
		{
			sequence s;
			const std::size_t n_src = f.bins();
			if (n_src == 0) return s;
			std::vector<double> src(n_src * 12, 0.0);
			std::vector<char> ok(n_src, 0);
			for (std::size_t b = 0; b < n_src; b++)
			{
				const std::uint8_t * q = &f.chroma[b * 12];
				double mean = 0;
				for (int c = 0; c < 12; c++) mean += q[c];
				if (mean <= 0) continue;
				mean /= 12;
				double norm = 0;
				for (int c = 0; c < 12; c++) norm += (src[b * 12 + c] = q[c] - mean) * src[b * 12 + c];
				if (norm <= 0) continue;
				norm = std::sqrt(norm);
				for (int c = 0; c < 12; c++) src[b * 12 + c] /= norm;
				ok[b] = 1;
			}
			const double last = (f.music_start + (n_src - 1) * bin_seconds) * scale;
			std::size_t n = static_cast<std::size_t>(last / hop) + 1;
			n = std::min(n, max_frames);
			s.x.assign(n * 12, 0.0);
			s.valid.assign(n, 0);
			for (std::size_t j = 0; j < n; j++)
			{
				const double pos = (j * hop / scale - f.music_start) / bin_seconds;
				if (pos < 0 || pos > static_cast<double>(n_src - 1)) continue;
				const std::size_t i0 = static_cast<std::size_t>(pos);
				const std::size_t i1 = std::min(i0 + 1, n_src - 1);
				if (!ok[i0] || !ok[i1]) continue;
				const double w = pos - i0;
				double y[12], norm = 0;
				for (int c = 0; c < 12; c++)
				{
					const int from = ((c + k) % 12 + 12) % 12;
					y[c] = src[i0 * 12 + from] * (1 - w) + src[i1 * 12 + from] * w;
					norm += y[c] * y[c];
				}
				if (norm <= 1e-12) continue;
				norm = std::sqrt(norm);
				for (int c = 0; c < 12; c++) s.x[j * 12 + c] = y[c] / norm;
				s.valid[j] = 1;
			}
			return s;
		}

		//! The onsets rendered on a 10ms grid in normalised time from `t0`.
		std::vector<double> onset_curve(const fingerprint & f, double scale, double t0, std::size_t n)
		{
			std::vector<double> out(n, 0.0);
			const double reach = 4 * onset_sigma / onset_unit;
			for (const fingerprint::onset & o : f.onsets)
			{
				const double i = (o.time * onset_unit * scale - t0) / onset_unit;
				const long lo = std::max(0L, static_cast<long>(std::ceil(i - reach)));
				const long hi = std::min(static_cast<long>(n) - 1, static_cast<long>(std::floor(i + reach)));
				for (long j = lo; j <= hi; j++)
				{
					const double d = (j - i) * onset_unit / onset_sigma;
					out[j] += o.strength * std::exp(-0.5 * d * d);
				}
			}
			return out;
		}

		double correlation(const double * a, const double * b, std::size_t n)
		{
			double ma = 0, mb = 0;
			for (std::size_t i = 0; i < n; i++) { ma += a[i]; mb += b[i]; }
			ma /= n;
			mb /= n;
			double num = 0, da = 0, db = 0;
			for (std::size_t i = 0; i < n; i++)
			{
				const double x = a[i] - ma, y = b[i] - mb;
				num += x * y;
				da += x * x;
				db += y * y;
			}
			if (da <= 1e-18 || db <= 1e-18) return nan;
			return num / std::sqrt(da * db);
		}

		double ref_scale(int tuning, bool by_tuning)
		{
			return by_tuning ? std::pow(2.0, tuning / 1200.0) : 1.0;
		}

		struct alignment
		{
			double score = -std::numeric_limits<double>::infinity();
			int k = 0;
			double scale = 1;   // the query's
			double lag = 0;     // seconds: reference time t sits at query time t + lag
		};

		//! The candidate's best lag of one reading of the query: `den` the
		//! overlap of the valid frames at each lag, `num` the agreement of the
		//! chroma read `k` pitch classes on.
		void best_lag(const float * den, const float * num, double need, int k, double scale, alignment & best)
		{
			for (int lag = -coarse_max_lag; lag <= coarse_max_lag; lag++)
			{
				const int i = lag >= 0 ? lag : fft_size + lag;
				const double d = den[i];
				if (d < need) continue;
				const double score = num[i] / std::max(d, 1.0);
				if (score > best.score)
				{
					best.score = score;
					best.k = k;
					best.scale = scale;
					best.lag = lag * coarse_hop;
				}
			}
		}

#ifdef TANGOTAGGER_FINGERPRINT_PFFFT
		//! Floats aligned as pffft wants them, in rows of fft_size.
		class aligned_rows
		{
		public:
			void reset(int rows)
			{
				const std::size_t n = static_cast<std::size_t>(rows) * fft_size;
				if (n != m_size)
				{
					m_data.reset(static_cast<float *>(pffft_aligned_malloc(n * sizeof(float))));
					if (!m_data) throw std::bad_alloc();
					m_size = n;
				}
				std::fill(m_data.get(), m_data.get() + n, 0.0f);
			}
			float * row(int r) { return m_data.get() + static_cast<std::size_t>(r) * fft_size; }
			const float * row(int r) const { return m_data.get() + static_cast<std::size_t>(r) * fft_size; }

		private:
			struct release
			{
				void operator()(float * p) const { pffft_aligned_free(p); }
			};
			std::unique_ptr<float, release> m_data;
			std::size_t m_size = 0;
		};

		//! pffft's real transform of fft_size points; read only once made,
		//! so one for every thread.
		const PFFFT_Setup * real_transform()
		{
			static const struct holder
			{
				PFFFT_Setup * setup = pffft_new_setup(fft_size, PFFFT_REAL);
				~holder() { pffft_destroy_setup(setup); }
			} the;
			return the.setup;
		}

		//! A sequence's 12 rows, then its valid mask as a 13th, each a real
		//! spectrum in pffft's own order - which only pffft reads.
		struct spectrum
		{
			aligned_rows rows;
			double valid = 0;
		};

		//! What spectrum_of and coarse_pass work in, kept from one candidate
		//! to the next instead of being allocated for each.
		struct coarse_scratch
		{
			coarse_scratch()
			{
				signal.reset(1);
				work.reset(1);
			}
			aligned_rows signal, work;
			aligned_rows cross;   // the masks', then one a rotation
			aligned_rows lags;    // the same, back in time
		};

		//! `reversed` reads the sequence backwards - frame j at -j, around the
		//! transform's circle - which conjugates its spectrum: multiplied with
		//! another, it gives their correlation rather than their convolution.
		void spectrum_of(const sequence & s, spectrum & out, coarse_scratch & scratch, bool reversed)
		{
			out.rows.reset(13);
			out.valid = 0;
			const std::size_t n = std::min<std::size_t>(s.frames(), coarse_frames);
			float * x = scratch.signal.row(0);
			for (int c = 0; c < 13; c++)
			{
				std::fill(x, x + fft_size, 0.0f);
				for (std::size_t j = 0; j < n; j++)
					x[reversed ? (fft_size - j) % fft_size : j] =
						c < 12 ? static_cast<float>(s.x[j * 12 + c]) : (s.valid[j] ? 1.0f : 0.0f);
				pffft_transform(real_transform(), x, out.rows.row(c), scratch.work.row(0), PFFFT_FORWARD);
			}
			for (std::size_t j = 0; j < n; j++)
				if (s.valid[j]) out.valid++;
		}
#else
		//! Rows of real signals by their spectra. A real row's spectrum is its
		//! own mirror image, so only bins 0..fft_size/2 are kept - half the
		//! multiplying and half the memory of whole complex spectra - with the
		//! real and imaginary parts apart, for the loops over them to
		//! vectorise.
		const int half_bins = fft_size / 2 + 1;

		class half_spectra
		{
		public:
			void reset(int rows) { m_data.assign(static_cast<std::size_t>(rows) * 2 * half_bins, 0.0f); }
			float * re(int r) { return &m_data[static_cast<std::size_t>(r) * 2 * half_bins]; }
			float * im(int r) { return re(r) + half_bins; }
			const float * re(int r) const { return &m_data[static_cast<std::size_t>(r) * 2 * half_bins]; }
			const float * im(int r) const { return re(r) + half_bins; }

		private:
			std::vector<float> m_data;
		};

		//! The half spectra of two real rows, from one complex transform of
		//! `z` = first + i * second.
		void two_real_spectra(std::complex<float> * z, float * re1, float * im1, float * re2, float * im2)
		{
			transform().run(z, false);
			for (int k = 0; k < half_bins; k++)
			{
				const std::complex<float> a = z[k], b = std::conj(z[(fft_size - k) % fft_size]);
				const std::complex<float> s = a + b, d = a - b;
				re1[k] = 0.5f * s.real();
				im1[k] = 0.5f * s.imag();
				re2[k] = 0.5f * d.imag();
				im2[k] = -0.5f * d.real();
			}
		}

		//! The real signals of two half spectra, by one inverse transform:
		//! the real parts of the result are the first, the imaginary parts
		//! the second.
		void two_real_signals(const float * re1, const float * im1, const float * re2, const float * im2,
		                      std::complex<float> * z)
		{
			for (int k = 0; k < half_bins; k++)
			{
				z[k] = std::complex<float>(re1[k] - im2[k], im1[k] + re2[k]);
				if (k > 0 && k < fft_size / 2)
					z[fft_size - k] = std::complex<float>(re1[k] + im2[k], re2[k] - im1[k]);
			}
			transform().run(z, true);
		}

		//! A sequence's 12 rows, then its valid mask as a 13th; the 14th is
		//! the mask's partner in the transform, and empty.
		struct spectrum
		{
			half_spectra rows;
			double valid = 0;
		};

		//! What spectrum_of and coarse_pass work in, kept from one candidate
		//! to the next instead of being allocated for each.
		struct coarse_scratch
		{
			half_spectra cross;                    // the masks', then one a rotation
			std::vector<std::complex<float>> z = std::vector<std::complex<float>>(fft_size);
			std::vector<float> lags;                // the cross spectra's, back in time
		};

		//! The candidate's and the query's alike: the conjugating is in
		//! accumulate_cross.
		void spectrum_of(const sequence & s, spectrum & out, coarse_scratch & scratch, bool)
		{
			std::vector<std::complex<float>> & z = scratch.z;
			out.rows.reset(14);
			out.valid = 0;
			const std::size_t n = std::min<std::size_t>(s.frames(), coarse_frames);
			for (int c = 0; c < 14; c += 2)
			{
				std::fill(z.begin(), z.end(), std::complex<float>(0.0f));
				for (std::size_t j = 0; j < n; j++)
				{
					const float first = c < 12 ? static_cast<float>(s.x[j * 12 + c]) : (s.valid[j] ? 1.0f : 0.0f);
					const float second = c < 12 ? static_cast<float>(s.x[j * 12 + c + 1]) : 0.0f;
					z[j] = std::complex<float>(first, second);
				}
				two_real_spectra(z.data(), out.rows.re(c), out.rows.im(c), out.rows.re(c + 1), out.rows.im(c + 1));
			}
			for (std::size_t j = 0; j < n; j++)
				if (s.valid[j]) out.valid++;
		}

		//! a += conj(x) * y, over half spectra.
		void accumulate_cross(const float * xr, const float * xi, const float * yr, const float * yi, float * ar, float * ai)
		{
			for (int i = 0; i < half_bins; i++)
			{
				ar[i] += xr[i] * yr[i] + xi[i] * yi[i];
				ai[i] += xr[i] * yi[i] - xi[i] * yr[i];
			}
		}

#endif

		//! One way of reading the query: at a speed, a pitch class or more on.
		struct query_reading
		{
			spectrum q;
			double scale;
			std::vector<int> rotations;
		};

		//! A candidate's best lag over every reading of the query. The
		//! candidate's spectrum is spectrum_of's reversed one.
		void coarse_pass(const spectrum & a, const std::vector<query_reading> & readings, alignment & best,
		                 coarse_scratch & s)
		{
			for (const query_reading & reading : readings)
			{
				const int n_rot = static_cast<int>(reading.rotations.size());

				// The cross spectra: the masks', and every rotation's, each
				// row of the candidate read once for all the rotations; then
				// back to lags.
#ifdef TANGOTAGGER_FINGERPRINT_PFFFT
				const PFFFT_Setup * t = real_transform();
				const float scaling = 1.0f / fft_size;
				const aligned_rows & q = reading.q.rows;
				s.cross.reset(1 + n_rot);
				s.lags.reset(1 + n_rot);
				pffft_zconvolve_accumulate(t, a.rows.row(12), q.row(12), s.cross.row(0), scaling);
				for (int c = 0; c < 12; c++)
					for (int r = 0; r < n_rot; r++)
					{
						const int from = ((c + reading.rotations[r]) % 12 + 12) % 12;
						pffft_zconvolve_accumulate(t, a.rows.row(c), q.row(from), s.cross.row(1 + r), scaling);
					}
				for (int r = 0; r < 1 + n_rot; r++)
					pffft_transform(t, s.cross.row(r), s.lags.row(r), s.work.row(0), PFFFT_BACKWARD);
				auto lags = [&](int r) { return s.lags.row(r); };
#else
				const half_spectra & q = reading.q.rows;
				s.cross.reset(1 + n_rot);
				s.lags.resize(static_cast<std::size_t>(1 + n_rot) * fft_size);
				accumulate_cross(a.rows.re(12), a.rows.im(12), q.re(12), q.im(12), s.cross.re(0), s.cross.im(0));
				for (int c = 0; c < 12; c++)
					for (int r = 0; r < n_rot; r++)
					{
						const int from = ((c + reading.rotations[r]) % 12 + 12) % 12;
						accumulate_cross(a.rows.re(c), a.rows.im(c), q.re(from), q.im(from), s.cross.re(1 + r), s.cross.im(1 + r));
					}
				// Two cross spectra a transform.
				for (int r = 0; r < 1 + n_rot; r += 2)
				{
					const bool pair = r + 1 < 1 + n_rot;
					two_real_signals(s.cross.re(r), s.cross.im(r), pair ? s.cross.re(r + 1) : s.cross.re(r),
					                 pair ? s.cross.im(r + 1) : s.cross.im(r), s.z.data());
					for (int i = 0; i < fft_size; i++)
					{
						s.lags[r * fft_size + i] = s.z[i].real();
						if (pair) s.lags[(r + 1) * fft_size + i] = s.z[i].imag();
					}
				}
				auto lags = [&](int r) { return &s.lags[static_cast<std::size_t>(r) * fft_size]; };
#endif

				const double need = std::max(0.5 * std::min(a.valid, reading.q.valid), 40.0);
				for (int r = 0; r < n_rot; r++)
					best_lag(lags(0), lags(1 + r), need, reading.rotations[r], reading.scale, best);
			}
		}

		struct verdict
		{
			double chroma = nan, onset = nan, extra = 1, lag = 0, wander = nan;
		};

		verdict fine_pass(const fingerprint & ref, const fingerprint & q, const alignment & al, bool by_tuning)
		{
			verdict v;
			const double sr = ref_scale(ref.tuning, by_tuning);
			const sequence a = chroma_sequence(ref, sr, fine_hop, 0, std::numeric_limits<std::size_t>::max());
			double best = -std::numeric_limits<double>::infinity();
			for (int s = 0; s < fine_scales; s++)
			{
				const double e = 0.994 + 0.001 * s;
				const sequence b = chroma_sequence(q, al.scale * e, fine_hop, al.k, std::numeric_limits<std::size_t>::max());
				const long base = std::lround(al.lag / fine_hop);
				for (long d = -fine_lag; d <= fine_lag; d++)
				{
					const long l = base + d;
					const long j0 = std::max(0L, -l);
					const long j1 = std::min(static_cast<long>(a.frames()), static_cast<long>(b.frames()) - l);
					if (j1 - j0 < fine_min_overlap) continue;
					double sum = 0;
					long count = 0;
					for (long j = j0; j < j1; j++)
					{
						if (!a.valid[j] || !b.valid[j + l]) continue;
						const double * x = &a.x[j * 12];
						const double * y = &b.x[(j + l) * 12];
						for (int c = 0; c < 12; c++) sum += x[c] * y[c];
						count++;
					}
					if (count < fine_min_overlap) continue;
					const double score = sum / count;
					if (score > best)
					{
						best = score;
						v.extra = e;
						v.lag = l * fine_hop;
					}
				}
			}
			if (!std::isfinite(best)) return v;
			v.chroma = best;

			// The onsets along that alignment, block by block: each block of
			// the reference may slide a little against the query, as much as a
			// performance's timing is not perfectly linear in a transfer.
			const double sq = al.scale * v.extra;
			const double t0 = ref.music_start * sr;
			const double t1 = t0 + ref.bins() * bin_seconds * sr;
			const std::size_t n = static_cast<std::size_t>((t1 - t0) / onset_unit);
			const std::vector<double> ra = onset_curve(ref, sr, t0, n);
			const std::vector<double> qa = onset_curve(q, sq, t0 + v.lag - block_slack * onset_unit, n + 2 * block_slack);
			const std::size_t block = static_cast<std::size_t>(block_seconds / onset_unit);
			std::vector<double> scores, where, shift;
			for (std::size_t s0 = 0; s0 + block <= n; s0 += block)
			{
				double best_block = -1;
				int best_shift = 0;
				bool any = false;
				for (int sh = 0; sh <= 2 * block_slack; sh++)
				{
					const double c = correlation(&ra[s0], &qa[s0 + sh], block);
					if (std::isnan(c)) continue;
					any = true;
					if (c > best_block)
					{
						best_block = c;
						best_shift = sh - block_slack;
					}
				}
				// A block silent in the reference says nothing either way.
				bool ref_silent = true;
				for (std::size_t i = s0; i < s0 + block && ref_silent; i++) ref_silent = ra[i] <= 1e-9;
				if (ref_silent) continue;
				scores.push_back(any ? best_block : -1.0);
				if (any)
				{
					where.push_back(static_cast<double>(s0));
					shift.push_back(best_shift);
				}
			}
			if (scores.empty()) return v;
			std::vector<double> sorted = scores;
			std::sort(sorted.begin(), sorted.end());
			const std::size_t m = sorted.size() / 2;
			v.onset = sorted.size() % 2 ? sorted[m] : 0.5 * (sorted[m - 1] + sorted[m]);

			// How far the blocks' best shifts stray from a straight line: a
			// transfer differs from another only by its speed, which is a line;
			// a performance differs by its rubato, which is not.
			if (where.size() >= 3)
			{
				double mx = 0, my = 0;
				for (std::size_t i = 0; i < where.size(); i++) { mx += where[i]; my += shift[i]; }
				mx /= where.size();
				my /= where.size();
				double sxy = 0, sxx = 0;
				for (std::size_t i = 0; i < where.size(); i++)
				{
					sxy += (where[i] - mx) * (shift[i] - my);
					sxx += (where[i] - mx) * (where[i] - mx);
				}
				const double slope = sxx > 0 ? sxy / sxx : 0;
				std::vector<double> residual;
				for (std::size_t i = 0; i < where.size(); i++)
					residual.push_back(std::fabs(shift[i] - (my + slope * (where[i] - mx))));
				std::sort(residual.begin(), residual.end());
				v.wander = residual[residual.size() / 2] * onset_unit * 1000;
			}
			return v;
		}

		// ---------------------------------------------------------------- bytes

		void put_u16(std::string & s, unsigned v)
		{
			s += static_cast<char>(v & 0xFF);
			s += static_cast<char>((v >> 8) & 0xFF);
		}

		unsigned get_u16(const std::string & s, std::size_t at)
		{
			return static_cast<unsigned char>(s[at]) | static_cast<unsigned>(static_cast<unsigned char>(s[at + 1])) << 8;
		}

		unsigned clamp_u16(double v)
		{
			return static_cast<unsigned>(std::min(65535.0, std::max(0.0, std::round(v))));
		}
	}

	// ---------------------------------------------------------------- making

	fingerprint make_fingerprint(const audio_features & f, double excerpt_seconds)
	{
		fingerprint out;
		const std::size_t frames = f.chroma.size() / 12;
		if (frames == 0 || f.chroma_hop <= 0 || f.loudness.size() < frames) return out;

		std::vector<double> shape(frames * 12, 0.0);
		std::vector<char> valid(frames, 0);
		std::size_t first = frames, last = 0;
		for (std::size_t i = 0; i < frames; i++)
		{
			const float * c = &f.chroma[i * 12];
			float sum = 0;
			for (int k = 0; k < 12; k++) sum += c[k];
			if (f.loudness[i] < f.silence || sum <= 0) continue;
			frame_shape(c, &shape[i * 12]);
			valid[i] = 1;
			first = std::min(first, i);
			last = i;
		}
		if (first >= frames) return out;

		const double start = first * f.chroma_hop;
		double end = last * f.chroma_hop;
		out.duration = end - start;
		out.music_start = std::round(start / onset_unit) * onset_unit;
		if (excerpt_seconds > 0) end = std::min(end, start + excerpt_seconds);
		out.tuning = static_cast<int>(std::lround(f.tuning_cents));

		const std::size_t bins = static_cast<std::size_t>((end - start) / bin_seconds);
		out.chroma.assign(bins * 12, 0);
		for (std::size_t b = 0; b < bins; b++)
		{
			const std::size_t i0 = static_cast<std::size_t>((start + b * bin_seconds) / f.chroma_hop);
			const std::size_t i1 = std::min(frames, std::max(i0 + 1,
				static_cast<std::size_t>((start + (b + 1) * bin_seconds) / f.chroma_hop)));
			double m[12] = { 0 };
			int count = 0;
			for (std::size_t i = i0; i < i1; i++)
			{
				if (!valid[i]) continue;
				for (int k = 0; k < 12; k++) m[k] += shape[i * 12 + k];
				count++;
			}
			if (count == 0) continue;
			const double lo = *std::min_element(m, m + 12);
			double hi = 0;
			for (double & v : m) hi = std::max(hi, v = std::max(0.0, v - lo));
			if (hi <= 0) continue;
			// Each pitch class to four levels of the strongest, then to whether
			// it stands above the bin's mean level: the levels as
			// fingerprint_lab measured them, the bit as it stores them.
			long q[12], sum = 0;
			for (int k = 0; k < 12; k++) sum += q[k] = std::lround(3 * m[k] / hi);
			for (int k = 0; k < 12; k++) out.chroma[b * 12 + k] = q[k] * 12 > sum ? 1 : 0;
		}

		// The strongest local maxima of the novelty.
		const double r = f.novelty_rate;
		if (r > 0 && !f.novelty.empty())
		{
			const std::size_t a = static_cast<std::size_t>(start * r);
			const std::size_t z = std::min(f.novelty.size(), static_cast<std::size_t>(end * r));
			std::vector<std::size_t> peaks;
			for (std::size_t i = a + 1; i + 1 < z; i++)
			{
				const float v = f.novelty[i];
				if (v > 0 && v > f.novelty[i - 1] && v >= f.novelty[i + 1]) peaks.push_back(i);
			}
			const std::size_t keep = static_cast<std::size_t>(onsets_per_second * (end - start));
			if (peaks.size() > keep)
			{
				std::stable_sort(peaks.begin(), peaks.end(),
				                 [&](std::size_t x, std::size_t y) { return f.novelty[x] > f.novelty[y]; });
				peaks.resize(keep);
				std::sort(peaks.begin(), peaks.end());
			}
			float strongest = 0;
			for (std::size_t p : peaks) strongest = std::max(strongest, f.novelty[p]);
			for (std::size_t p : peaks)
			{
				fingerprint::onset o;
				o.time = static_cast<std::uint32_t>(std::lround(p / r / onset_unit));
				o.strength = static_cast<std::uint8_t>(
					std::max(1L, std::min(15L, std::lround(15.0 * f.novelty[p] / strongest))));
				out.onsets.push_back(o);
			}
		}
		return out;
	}

	// ---------------------------------------------------------------- bytes

	std::string encode_fingerprint(const fingerprint & f)
	{
		std::string s;
		s += format_version;
		put_u16(s, clamp_u16(f.duration * 10));
		put_u16(s, clamp_u16(f.music_start / onset_unit));
		s += static_cast<char>(static_cast<signed char>(std::max(-127, std::min(127, f.tuning))));
		const std::size_t bins = std::min<std::size_t>(f.bins(), 65535);
		const std::size_t onsets = std::min<std::size_t>(f.onsets.size(), 65535);
		put_u16(s, static_cast<unsigned>(bins));
		put_u16(s, static_cast<unsigned>(onsets));
		for (std::size_t b = 0; b < bins; b += 2)
		{
			std::uint32_t word = 0;
			for (std::size_t j = b; j < std::min(bins, b + 2); j++)
				for (int k = 0; k < 12; k++)
					if (f.chroma[j * 12 + k] != 0) word |= 1u << ((j - b) * 12 + k);
			s += static_cast<char>(word & 0xFF);
			s += static_cast<char>((word >> 8) & 0xFF);
			s += static_cast<char>((word >> 16) & 0xFF);
		}
		std::uint32_t previous = 0;
		for (std::size_t i = 0; i < onsets; i++)
		{
			const fingerprint::onset & o = f.onsets[i];
			std::uint64_t v = static_cast<std::uint64_t>(o.time - std::min(previous, o.time)) * 16 + (o.strength & 15);
			previous = o.time;
			do
			{
				unsigned char byte = v & 0x7F;
				v >>= 7;
				if (v) byte |= 0x80;
				s += static_cast<char>(byte);
			} while (v);
		}
		return s;
	}

	bool decode_fingerprint(const std::string & s, fingerprint & out)
	{
		out = fingerprint();
		if (s.size() < 10 || s[0] != format_version) return false;
		out.duration = get_u16(s, 1) / 10.0;
		out.music_start = get_u16(s, 3) * onset_unit;
		out.tuning = static_cast<signed char>(s[5]);
		const std::size_t bins = get_u16(s, 6), onsets = get_u16(s, 8);
		std::size_t at = 10;
		if (s.size() < at + (bins + 1) / 2 * 3) return false;
		out.chroma.resize(bins * 12);
		for (std::size_t b = 0; b < bins; b += 2, at += 3)
		{
			const std::uint32_t word = static_cast<unsigned char>(s[at]) |
			                           static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 1])) << 8 |
			                           static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 2])) << 16;
			for (std::size_t j = b; j < std::min(bins, b + 2); j++)
				for (int k = 0; k < 12; k++)
					out.chroma[j * 12 + k] = static_cast<std::uint8_t>((word >> ((j - b) * 12 + k)) & 1);
		}
		std::uint32_t time = 0;
		out.onsets.reserve(onsets);
		for (std::size_t i = 0; i < onsets; i++)
		{
			std::uint64_t v = 0;
			for (int shift = 0;; shift += 7)
			{
				if (at >= s.size() || shift > 35) return false;
				const unsigned char byte = static_cast<unsigned char>(s[at++]);
				v |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
				if (!(byte & 0x80)) break;
			}
			time += static_cast<std::uint32_t>(v / 16);
			fingerprint::onset o;
			o.time = time;
			o.strength = static_cast<std::uint8_t>(v % 16);
			out.onsets.push_back(o);
		}
		return at == s.size();
	}

	// All the 10 byte headers; all the chroma, a 16 bit word a bin, at an even
	// offset for LZMA's position bits; the strengths of all onsets, a byte each;
	// their times, 255 for "255 and more to come".

	void pack_fingerprints(const std::vector<std::string> & encoded, std::string & out)
	{
		if (out.size() & 1) out += '\0';
		std::string strengths, times;
		for (const std::string & s : encoded) out.append(s, 0, 10);
		for (const std::string & s : encoded)
		{
			const auto byte = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])); };
			const std::size_t end = 10 + (get_u16(s, 6) + 1) / 2 * 3;
			unsigned previous = 0;
			for (std::size_t i = 10; i < end; i += 3)
			{
				const std::uint32_t word = byte(i) | byte(i + 1) << 8 | byte(i + 2) << 16;
				for (const unsigned bin : { word & 0xFFF, word >> 12 })
				{
					put_u16(out, bin ^ previous);
					previous = bin;
				}
			}
			for (std::size_t i = end; i < s.size();)
			{
				std::uint64_t v = 0;
				int shift = 0;
				do { v |= static_cast<std::uint64_t>(byte(i) & 0x7F) << shift; shift += 7; } while (byte(i++) & 0x80);
				strengths += static_cast<char>(v & 15);
				for (v >>= 4; v >= 255; v -= 255) times += '\xFF';
				times += static_cast<char>(v);
			}
		}
		out += strengths;
		out += times;
	}

	bool unpack_fingerprints(const std::string & packed, std::size_t & pos, std::size_t count, std::vector<std::string> & encoded)
	{
		pos += pos & 1;
		if (pos > packed.size() || (packed.size() - pos) / 10 < count) return false;
		std::size_t chroma = pos + count * 10, strengths = chroma;
		encoded.resize(count);
		for (std::size_t n = 0; n < count; n++)
		{
			encoded[n].assign(packed, pos + n * 10, 10);
			strengths += (get_u16(encoded[n], 6) + 1) / 2 * 4;
		}
		std::size_t times = strengths;
		for (const std::string & s : encoded) times += get_u16(s, 8);
		if (times > packed.size()) return false;

		for (std::string & s : encoded)
		{
			const std::size_t pairs = (get_u16(s, 6) + 1) / 2, onsets = get_u16(s, 8);
			s.reserve(10 + pairs * 3 + onsets * 2);
			unsigned previous = 0;
			for (std::size_t i = 0; i < pairs; i++, chroma += 4)
			{
				const unsigned first = get_u16(packed, chroma) ^ previous;
				previous = get_u16(packed, chroma + 2) ^ first;
				const std::uint32_t word = first | previous << 12;
				s += static_cast<char>(word & 0xFF);
				s += static_cast<char>((word >> 8) & 0xFF);
				s += static_cast<char>((word >> 16) & 0xFF);
			}
			for (std::size_t i = 0; i < onsets; i++)
			{
				std::uint64_t v = 0;
				unsigned char byte;
				do
				{
					if (times >= packed.size()) return false;
					byte = static_cast<unsigned char>(packed[times++]);
					v += byte;
				} while (byte == 255);
				v = v << 4 | (static_cast<unsigned char>(packed[strengths++]) & 15);
				for (; v >= 0x80; v >>= 7) s += static_cast<char>((v & 0x7F) | 0x80);
				s += static_cast<char>(v);
			}
		}
		pos = times;
		return true;
	}

	std::string to_base64(const std::string & bytes)
	{
		static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		out.reserve((bytes.size() + 2) / 3 * 4);
		for (std::size_t i = 0; i < bytes.size(); i += 3)
		{
			std::uint32_t v = static_cast<unsigned char>(bytes[i]) << 16;
			if (i + 1 < bytes.size()) v |= static_cast<unsigned char>(bytes[i + 1]) << 8;
			if (i + 2 < bytes.size()) v |= static_cast<unsigned char>(bytes[i + 2]);
			out += table[(v >> 18) & 63];
			out += table[(v >> 12) & 63];
			out += i + 1 < bytes.size() ? table[(v >> 6) & 63] : '=';
			out += i + 2 < bytes.size() ? table[v & 63] : '=';
		}
		return out;
	}

	bool from_base64(const std::string & text, std::string & bytes)
	{
		bytes.clear();
		std::uint32_t v = 0;
		int bits = 0;
		for (char c : text)
		{
			int d;
			if (c >= 'A' && c <= 'Z') d = c - 'A';
			else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
			else if (c >= '0' && c <= '9') d = c - '0' + 52;
			else if (c == '+') d = 62;
			else if (c == '/') d = 63;
			else if (c == '=' || c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
			else return false;
			v = (v << 6) | static_cast<std::uint32_t>(d);
			bits += 6;
			if (bits >= 8)
			{
				bits -= 8;
				bytes += static_cast<char>((v >> bits) & 0xFF);
			}
		}
		return true;
	}

	// ---------------------------------------------------------------- the index

	fingerprint_index::reference fingerprint_index::make_reference(int id, const fingerprint & f)
	{
		reference r;
		r.id = id;
		r.duration = f.duration;
		r.tuning = f.tuning;
		double norm = 0;
		for (int c = 0; c < 12; c++)
		{
			double sum = 0;
			for (std::size_t b = 0; b < f.bins(); b++) sum += f.chroma[b * 12 + c];
			r.profile[c] = sum;
			norm += sum * sum;
		}
		norm = std::sqrt(norm);
		for (double & p : r.profile) p = norm > 0 ? p / norm : 0;
		return r;
	}

	void fingerprint_index::add(int id, fingerprint f)
	{
		reference r = make_reference(id, f);
		r.fp = std::move(f);
		m_refs.push_back(std::move(r));
	}

	bool fingerprint_index::add_encoded(int id, std::string bytes)
	{
		fingerprint f;
		if (!decode_fingerprint(bytes, f)) return false;
		reference r = make_reference(id, f);
		r.encoded = std::move(bytes);
		m_refs.push_back(std::move(r));
		return true;
	}

	const fingerprint & fingerprint_index::reference_fp(const reference & r, fingerprint & holder)
	{
		if (r.encoded.empty()) return r.fp;
		decode_fingerprint(r.encoded, holder);   // decoded once already, in add_encoded
		return holder;
	}

	std::vector<fingerprint_match> fingerprint_index::identify(const fingerprint & query, const std::vector<int> & also,
	                                                           std::size_t max_results) const
	{
		std::vector<fingerprint_match> out;
		if (query.empty() || m_refs.empty()) return out;

		// --- prefilter: a similar duration and a similar overall chroma ------
		double profile[12] = { 0 }, norm = 0;
		for (int c = 0; c < 12; c++)
		{
			for (std::size_t b = 0; b < query.bins(); b++) profile[c] += query.chroma[b * 12 + c];
			norm += profile[c] * profile[c];
		}
		norm = std::sqrt(norm);
		if (norm <= 0) return out;
		for (double & p : profile) p /= norm;

		std::vector<std::pair<double, std::size_t>> ranked;
		for (std::size_t i = 0; i < m_refs.size(); i++)
		{
			const reference & r = m_refs[i];
			if (query.duration <= 0 || std::fabs(r.duration / query.duration - 1) > duration_slack) continue;
			double sim = -1;
			for (int k = -1; k <= 1; k++)
			{
				double s = 0;
				for (int c = 0; c < 12; c++) s += r.profile[c] * profile[((c + k) % 12 + 12) % 12];
				sim = std::max(sim, s);
			}
			ranked.emplace_back(sim, i);
		}
		std::sort(ranked.begin(), ranked.end(), [](const auto & a, const auto & b) { return a.first > b.first; });
		if (ranked.size() > prefilter_size) ranked.resize(prefilter_size);
		std::vector<std::size_t> cand;
		for (const auto & r : ranked) cand.push_back(r.second);
		for (int id : also)
			for (std::size_t i = 0; i < m_refs.size(); i++)
				if (m_refs[i].id == id && std::find(cand.begin(), cand.end(), i) == cand.end()) cand.push_back(i);
		if (cand.empty()) return out;

		// --- by the tuning offsets first, by a speed search if that fails ----
		struct result
		{
			std::size_t ref;
			verdict v;
			alignment al;
			bool by_tuning;
		};
		std::vector<result> best_results;
		double best_onset = -2;
		for (int mode = 0; mode < 2; mode++)
		{
			const bool by_tuning = mode == 0;
			coarse_scratch scratch;
			std::vector<query_reading> readings;
			auto read_query = [&](double s, std::vector<int> rotations)
			{
				readings.push_back({ spectrum(), s, std::move(rotations) });
				spectrum_of(chroma_sequence(query, s, coarse_hop, 0, coarse_frames), readings.back().q, scratch, false);
			};
			if (by_tuning)
			{
				for (int k = -1; k <= 1; k++)
					read_query(std::pow(2.0, query.tuning / 1200.0) * std::pow(2.0, k / 12.0), { k });
			}
			else
			{
				for (int i = 0; i <= 10; i++) read_query(0.95 + 0.01 * i, { -1, 0, 1 });
			}
			std::vector<alignment> al(cand.size());
			fingerprint holder;
			spectrum candidate;
			for (std::size_t c = 0; c < cand.size(); c++)
			{
				const fingerprint & ref = reference_fp(m_refs[cand[c]], holder);
				spectrum_of(chroma_sequence(ref, ref_scale(ref.tuning, by_tuning), coarse_hop, 0, coarse_frames), candidate,
				            scratch, true);
				coarse_pass(candidate, readings, al[c], scratch);
			}

			std::vector<std::size_t> order(cand.size());
			std::iota(order.begin(), order.end(), 0);
			std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return al[a].score > al[b].score; });
			std::vector<result> results;
			for (std::size_t j = 0; j < order.size() && results.size() < fine_candidates; j++)
			{
				const std::size_t c = order[j];
				if (!std::isfinite(al[c].score)) break;
				results.push_back({ cand[c], fine_pass(reference_fp(m_refs[cand[c]], holder), query, al[c], by_tuning),
				                    al[c], by_tuning });
			}
			double top = -2;
			for (const result & r : results)
				if (!std::isnan(r.v.onset)) top = std::max(top, r.v.onset);
			if (top > best_onset)
			{
				best_onset = top;
				best_results = std::move(results);
			}
			// The speed search only for what the tuning offsets could not
			// place; whichever found the better onsets is kept.
			if (best_onset >= fingerprint_identified) break;
		}

		std::sort(best_results.begin(), best_results.end(), [](const result & a, const result & b)
		{
			const double x = std::isnan(a.v.onset) ? -2 : a.v.onset, y = std::isnan(b.v.onset) ? -2 : b.v.onset;
			if (x != y) return x > y;
			return a.v.chroma > b.v.chroma;
		});
		for (const result & r : best_results)
		{
			const reference & ref = m_refs[r.ref];
			bool seen = false;
			for (const fingerprint_match & m : out) seen = seen || m.id == ref.id;
			if (seen) continue;
			fingerprint_match m;
			m.id = ref.id;
			m.onset = std::isnan(r.v.onset) ? -1 : r.v.onset;
			m.chroma = std::isnan(r.v.chroma) ? -1 : r.v.chroma;
			// Both were brought to one time axis, the reference by its scale and
			// the query by the alignment's; the ratio is how much faster the
			// query runs.
			m.speed = r.al.scale * r.v.extra / ref_scale(ref.tuning, r.by_tuning);
			m.semitones = r.al.k;
			m.wander_ms = std::isnan(r.v.wander) ? -1 : r.v.wander;
			out.push_back(m);
			if (out.size() >= max_results) break;
		}
		return out;
	}
}
