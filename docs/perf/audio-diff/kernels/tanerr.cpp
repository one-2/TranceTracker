// #101: largest relative error of the new tangent against double tan, and that of tanf, 0 .. 0.35 pi.
#include <cmath>
#include <cstdio>
int main(){ double e1=0,e2=0; for(int i=1;i<=2000000;++i){ float x=(float)(0.35*3.14159265358979*i/2000000); float x2=x*x;
 float p=x*(945.0f-105.0f*x2+x2*x2)/(945.0f-420.0f*x2+15.0f*x2*x2); double t=std::tan((double)x);
 e1=std::fmax(e1,std::fabs(p-t)/t); e2=std::fmax(e2,std::fabs(std::tan(x)-t)/t);} printf("pade %.2e tanf %.2e cents %.4f\n",e1,e2,1200*std::log2(1+e1)); }
