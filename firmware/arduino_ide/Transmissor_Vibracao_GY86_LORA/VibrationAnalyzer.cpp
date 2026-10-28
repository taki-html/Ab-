#include "VibrationAnalyzer.h"
#include <cmath>
#include <cstring>

namespace {
constexpr float PI_F=3.14159265358979323846f;
constexpr float BL[NgProto::VIB_BANDS]={5,10,25,50,100,150};
constexpr float BH[NgProto::VIB_BANDS]={10,25,50,100,150,180};
}

uint8_t VibrationAnalyzer::band_(float h){
  for(uint8_t i=0;i<NgProto::VIB_BANDS;++i) if(h>=BL[i]&&h<BH[i]) return i;
  return 255;
}

void VibrationAnalyzer::fft_(){
  const size_t n=Config::FFT_SIZE;
  for(size_t i=1,j=0;i<n;++i){
    size_t bit=n>>1; for(;j&bit;bit>>=1)j^=bit; j^=bit;
    if(i<j){float t=real_[i];real_[i]=real_[j];real_[j]=t;t=imag_[i];imag_[i]=imag_[j];imag_[j]=t;}
  }
  for(size_t len=2;len<=n;len<<=1){
    float a=-2*PI_F/float(len),wlr=cosf(a),wli=sinf(a);
    for(size_t i=0;i<n;i+=len){
      float wr=1,wi=0; const size_t h=len>>1;
      for(size_t j=0;j<h;++j){
        const size_t u=i+j,v=u+h;
        const float vr=real_[v]*wr-imag_[v]*wi,vi=real_[v]*wi+imag_[v]*wr;
        const float ur=real_[u],ui=imag_[u];
        real_[u]=ur+vr;imag_[u]=ui+vi;real_[v]=ur-vr;imag_[v]=ui-vi;
        const float nwr=wr*wlr-wi*wli;wi=wr*wli+wi*wlr;wr=nwr;
      }
    }
  }
}

VibrationAnalyzer::AxisSpectrum VibrationAnalyzer::spectrumAxis_(const float* src,float mean,float rms){
  AxisSpectrum s{};
  memset(power_,0,sizeof(power_));
  for(size_t i=0;i<Config::FFT_SIZE;++i){
    const float w=0.5f*(1-cosf(2*PI_F*float(i)/float(Config::FFT_SIZE-1)));
    real_[i]=(src[i]-mean)*w; imag_[i]=0;
  }
  fft_();

  double rawAccelP=0,rawVelP=0,rawDispP=0;
  for(size_t k=1;k<Config::FFT_SIZE/2;++k){
    const float hz=float(k)*Config::FFT_RESOLUTION_HZ;
    if(hz<Config::ANALYSIS_MIN_HZ||hz>Config::ANALYSIS_MAX_HZ)continue;
    const float p=real_[k]*real_[k]+imag_[k]*imag_[k];
    power_[k]=p;
    rawAccelP+=p;
    const uint8_t b=band_(hz); if(b<NgProto::VIB_BANDS)s.bandPower[b]+=p;
    if(p>s.maxPower){s.maxPower=p;s.maxBin=k;}
    const double omega=2.0*PI_F*hz;
    if(hz>=Config::VELOCITY_MIN_HZ)rawVelP+=p/(omega*omega);
    if(hz>=Config::DISPLACEMENT_MIN_HZ)rawDispP+=p/(omega*omega*omega*omega);
  }

  if(rawAccelP>0&&rms>1e-9f){
    const double aRms=double(rms)*Config::G_M_S2;
    const double scale=(aRms*aRms)/rawAccelP;
    s.accelPower=aRms*aRms;
    s.velocityPower=rawVelP*scale;
    s.displacementPower=rawDispP*scale;
    for(uint8_t i=0;i<NgProto::VIB_BANDS;++i)s.bandPower[i]*=scale;
    for(size_t k=1;k<Config::FFT_SIZE/2;++k)combinedPower_[k]+=float(power_[k]*scale);
    s.maxPower*=float(scale);
  }
  return s;
}

void VibrationAnalyzer::findTopPeaks_(float& p1,float& p2,float& p3)const{
  p1=p2=p3=0;
  bool excluded[Config::FFT_SIZE/2]{};
  float* out[3]={&p1,&p2,&p3};
  float firstPower=0;
  for(uint8_t rank=0;rank<3;++rank){
    float best=0;size_t bestBin=0;
    for(size_t k=1;k<Config::FFT_SIZE/2;++k){
      const float hz=float(k)*Config::FFT_RESOLUTION_HZ;
      if(hz<Config::ANALYSIS_MIN_HZ||hz>Config::ANALYSIS_MAX_HZ||excluded[k])continue;
      if(combinedPower_[k]>best){best=combinedPower_[k];bestBin=k;}
    }
    if(bestBin==0)break;
    if(rank==0)firstPower=best;
    else if(firstPower>0 && best<firstPower*Config::PEAK_RELATIVE_MIN)break;
    *out[rank]=float(bestBin)*Config::FFT_RESOLUTION_HZ;
    const int center=int(bestBin);
    const int guard=int(ceilf(Config::PEAK_MIN_SEPARATION_HZ/Config::FFT_RESOLUTION_HZ));
    for(int d=-guard;d<=guard;++d){const int idx=center+d;if(idx>0&&idx<int(Config::FFT_SIZE/2))excluded[idx]=true;}
  }
}

bool VibrationAnalyzer::analyze(const float*x,const float*y,const float*z,size_t n,VibrationFrame& out){
  out=VibrationFrame{};
  if(!x||!y||!z||n<Config::FFT_SIZE)return false;
  memset(combinedPower_,0,sizeof(combinedPower_));
  const float* a[3]={x,y,z};
  float mean[3]{};
  for(uint8_t j=0;j<3;++j){double sm=0;for(size_t i=0;i<Config::FFT_SIZE;++i)sm+=a[j][i];mean[j]=float(sm/Config::FFT_SIZE);}

  double vec2=0;float peak=0;
  for(uint8_t j=0;j<3;++j){
    double s2=0;for(size_t i=0;i<Config::FFT_SIZE;++i){const float d=a[j][i]-mean[j];s2+=double(d)*d;}
    out.rms_g[j]=float(sqrt(s2/Config::FFT_SIZE));vec2+=double(out.rms_g[j])*out.rms_g[j];
  }
  for(size_t i=0;i<Config::FFT_SIZE;++i){
    const float dx=x[i]-mean[0],dy=y[i]-mean[1],dz=z[i]-mean[2];
    const float m=sqrtf(dx*dx+dy*dy+dz*dz);if(m>peak)peak=m;
  }
  out.rms_vector_g=float(sqrt(vec2));out.peak_g=peak;
  out.crest_factor=out.rms_vector_g>1e-9f?peak/out.rms_vector_g:0;

  AxisSpectrum sp[3];
  double totalAccel=0,totalVel=0,totalDisp=0,totalBands[NgProto::VIB_BANDS]{};
  float strongest=0;uint8_t strongestAxis=0;
  for(uint8_t axis=0;axis<3;++axis){
    sp[axis]=spectrumAxis_(a[axis],mean[axis],out.rms_g[axis]);
    totalAccel+=sp[axis].accelPower;totalVel+=sp[axis].velocityPower;totalDisp+=sp[axis].displacementPower;
    for(uint8_t b=0;b<NgProto::VIB_BANDS;++b)totalBands[b]+=sp[axis].bandPower[b];
    if(sp[axis].maxPower>strongest){strongest=sp[axis].maxPower;strongestAxis=axis;}
  }

  out.dominant_axis=strongestAxis;
  findTopPeaks_(out.dominant_hz,out.peak2_hz,out.peak3_hz);
  out.velocity_rms_mm_s=totalVel>0?float(sqrt(totalVel)*1000.0):0.0f;
  out.displacement_rms_um=totalDisp>0?float(sqrt(totalDisp)*1000000.0):0.0f;
  if(totalAccel>0)for(uint8_t b=0;b<NgProto::VIB_BANDS;++b)out.band_percent[b]=float(100.0*totalBands[b]/totalAccel);
  out.valid=out.dominant_hz>0&&isfinite(out.velocity_rms_mm_s)&&isfinite(out.displacement_rms_um);
  return out.valid;
}
