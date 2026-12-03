#include "NoiseSpectrum.h"
#include <cmath>
#include <cstring>

namespace {
constexpr float PI_F = 3.14159265358979323846f;
constexpr float BAND_LOW[NgProto::NOISE_BANDS]  = {31.25f, 125, 250, 500, 1000, 2000, 4000, 8000};
constexpr float BAND_HIGH[NgProto::NOISE_BANDS] = {125, 250, 500, 1000, 2000, 4000, 8000, 15000};
constexpr float HANN_POWER_GAIN =
    0.375f * (float(Config::FFT_SIZE - 1) /
              float(Config::FFT_SIZE));
}

float NoiseSpectrum::aWeightDb_(float f) {
  if (f <= 0.0f) return -120.0f;
  const double f2 = double(f) * double(f);
  const double c20 = 20.6 * 20.6;
  const double c107 = 107.7 * 107.7;
  const double c737 = 737.9 * 737.9;
  const double c12200 = 12200.0 * 12200.0;
  const double num = c12200 * f2 * f2;
  const double den = (f2 + c20) * std::sqrt((f2 + c107) * (f2 + c737)) * (f2 + c12200);
  if (den <= 0.0) return -120.0f;
  const double ra = num / den;
  return float(20.0 * std::log10(ra) + 2.0);
}


uint8_t NoiseSpectrum::band_(float hz) {
  for (uint8_t i = 0; i < NgProto::NOISE_BANDS; ++i) {
    const bool lastBand = (i == NgProto::NOISE_BANDS - 1);

    if (hz >= BAND_LOW[i] &&
        (hz < BAND_HIGH[i] ||
        (lastBand && hz == BAND_HIGH[i]))) {
      return i;
    }
  }
  return 255;
}


void NoiseSpectrum::fft_() {
  const size_t n = Config::FFT_SIZE;
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      const float tr=real_[i]; real_[i]=real_[j]; real_[j]=tr;
      const float ti=imag_[i]; imag_[i]=imag_[j]; imag_[j]=ti;
    }
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const float angle = -2.0f * PI_F / float(len);
    const float wlr = cosf(angle), wli = sinf(angle);
    for (size_t i = 0; i < n; i += len) {
      float wr=1.0f, wi=0.0f;
      const size_t half=len>>1;
      for (size_t j=0;j<half;++j) {
        const size_t u=i+j, v=u+half;
        const float vr=real_[v]*wr-imag_[v]*wi;
        const float vi=real_[v]*wi+imag_[v]*wr;
        const float ur=real_[u], ui=imag_[u];
        real_[u]=ur+vr; imag_[u]=ui+vi;
        real_[v]=ur-vr; imag_[v]=ui-vi;
        const float nwr=wr*wlr-wi*wli;
        wi=wr*wli+wi*wlr; wr=nwr;
      }
    }
  }
}

bool NoiseSpectrum::analyze(const int32_t* samples, size_t n, NoiseSpectrumFrame& out) {
  out = NoiseSpectrumFrame{};
  if (!samples || n < Config::FFT_SIZE) return false;

  double mean=0.0;
  for (size_t i=0;i<Config::FFT_SIZE;++i) mean += double(samples[i] >> 8);
  mean /= double(Config::FFT_SIZE);
  constexpr float FS24 = 8388608.0f;

  for (size_t i=0;i<Config::FFT_SIZE;++i) {
    const float x = (float(samples[i] >> 8) - float(mean)) / FS24;
    const float w = 0.5f * (1.0f - cosf(2.0f * PI_F * float(i) / float(Config::FFT_SIZE - 1)));
    real_[i] = x * w;
    imag_[i] = 0.0f;
  }
  fft_();

  double totalAOneSided=0.0;
  double bandPower[NgProto::NOISE_BANDS]{};
  float maxRaw=0.0f;
  size_t maxBin=0;
  const size_t half=Config::FFT_SIZE/2;

  for (size_t k=1;k<half;++k) {
    const float hz=float(k)*Config::FFT_RESOLUTION_HZ;
    if (hz < Config::ANALYSIS_MIN_HZ || hz > Config::ANALYSIS_MAX_HZ) continue;
    const float p=real_[k]*real_[k]+imag_[k]*imag_[k];
    if (p > maxRaw) { maxRaw=p; maxBin=k; }
    const float aDb=aWeightDb_(hz);
    const double aw=std::pow(10.0, double(aDb)/10.0);
    const double pa = double(p) * aw;
    totalAOneSided += 2.0 * pa;
    const uint8_t b=band_(hz);
    if (b < NgProto::NOISE_BANDS) bandPower[b] += 2.0 * pa;
  }

  if (!(totalAOneSided > 0.0) || maxBin == 0) return false;
  const double n2 = double(Config::FFT_SIZE) * double(Config::FFT_SIZE);
  const double meanSquareA = totalAOneSided / (n2 * HANN_POWER_GAIN);
  if (!(meanSquareA > 0.0)) return false;

  out.valid=true;
  out.a_weighted_rms_fs=float(std::sqrt(meanSquareA));
  out.dominant_hz=float(maxBin)*Config::FFT_RESOLUTION_HZ;
  for (uint8_t i=0;i<NgProto::NOISE_BANDS;++i)
    out.band_percent[i]=float(100.0 * bandPower[i] / totalAOneSided);
  return true;
}
