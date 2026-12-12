// SPDX-License-Identifier: GPL-2.0-or-later
// Exact-radius queries, bounded outputs, no neighbour list or N x N matrix.
#include <math_constants.h>
typedef long long i64;
__device__ int find_cell(const i64* keys,int n,i64 key){int lo=0,hi=n;while(lo<hi){int m=lo+(hi-lo)/2;if(keys[m]<key)lo=m+1;else hi=m;}return lo<n&&keys[lo]==key?lo:-1;}
extern "C" __global__ void candidate_bounds(const float* original,const int* queries,int query_count,const i64* keys,const int* counts,int cells,int nx,int ny,int nz,double minx,double miny,double minz,double cell_size,double radius,int* bounds){
 int i=blockDim.x*blockIdx.x+threadIdx.x;if(i>=query_count)return;int id=queries[i];double q[3]={original[id*3],original[id*3+1],original[id*3+2]},lo[3]={minx,miny,minz},r=radius*(1+2.e-6);int first[3],last[3],dims[3]={nx,ny,nz};
 for(int a=0;a<3;++a){first[a]=max(0,(int)floor((q[a]-r-lo[a])/cell_size));last[a]=min(dims[a]-1,(int)floor((q[a]+r-lo[a])/cell_size));}int total=0;
 for(int z=first[2];z<=last[2];++z)for(int y=first[1];y<=last[1];++y)for(int x=first[0];x<=last[0];++x){int j=find_cell(keys,cells,((i64)z*ny+y)*nx+x);if(j>=0)total+=counts[j];}bounds[i]=total;
}
__device__ void diagonalize(double* a,double* v){
 for(int i=0;i<9;++i)v[i]=(i%4==0)?1.:0.;
 for(int sweep=0;sweep<40;++sweep){int p=0,q=1;double off=fabs(a[1]);if(fabs(a[2])>off){p=0;q=2;off=fabs(a[2]);}if(fabs(a[5])>off){p=1;q=2;off=fabs(a[5]);}
  double scale=fmax(fabs(a[0]),fmax(fabs(a[4]),fabs(a[8])));if(off<=fmax(1.e-300,scale*1.4210854715202004e-14))break;
  double ap=a[p*3+p],aq=a[q*3+q],pq=a[p*3+q],tau=(aq-ap)/(2*pq);double t=copysign(1.,tau)/(fabs(tau)+sqrt(1+tau*tau)),c=1/sqrt(1+t*t),s=t*c;
  a[p*3+p]=ap-t*pq;a[q*3+q]=aq+t*pq;a[p*3+q]=a[q*3+p]=0;
  for(int k=0;k<3;++k)if(k!=p&&k!=q){double kp=a[k*3+p],kq=a[k*3+q];a[k*3+p]=a[p*3+k]=c*kp-s*kq;a[k*3+q]=a[q*3+k]=s*kp+c*kq;}
  for(int k=0;k<3;++k){double vp=v[k*3+p],vq=v[k*3+q];v[k*3+p]=c*vp-s*vq;v[k*3+q]=s*vp+c*vq;}
 }
}
extern "C" __global__ void geometry_queries(const float* original,const float* sorted,const int* source_ids,const i64* keys,const int* starts,const int* counts,int cells,
 int nx,int ny,int nz,double minx,double miny,double minz,double cell_size,const int* queries,int query_count,const double* radii,int scales,float* out,int* fallback){
 int unit=blockIdx.x*blockDim.x+threadIdx.x;if(unit>=query_count*scales)return;int qi=unit/scales,ri=unit%scales,id=queries[qi];double q[3]={original[id*3],original[id*3+1],original[id*3+2]};double r=radii[ri],r2=r*r;
 double low[3]={minx,miny,minz},expanded=r*(1+2.e-6);int first[3],last[3],dims[3]={nx,ny,nz};for(int a=0;a<3;++a){first[a]=max(0,(int)floor((q[a]-expanded-low[a])/cell_size));last[a]=min(dims[a]-1,(int)floor((q[a]+expanded-low[a])/cell_size));}
 double mean[3]={0,0,0},m2[9]={0,0,0,0,0,0,0,0,0},zlo=CUDART_INF,zhi=-CUDART_INF;int n=0;bool uncertain=false;
 for(int z=first[2];z<=last[2];++z)for(int y=first[1];y<=last[1];++y)for(int x=first[0];x<=last[0];++x){
  double box[3]={minx+x*cell_size,miny+y*cell_size,minz+z*cell_size},minimum=0;for(int a=0;a<3;++a){double d=fmax(0.,fmax(box[a]-q[a],q[a]-(box[a]+cell_size)));minimum+=d*d;}if(minimum>r2*(1+4.e-6))continue;
  int ci=find_cell(keys,cells,((i64)z*ny+y)*nx+x);if(ci<0)continue;int end=starts[ci]+counts[ci];
  for(int j=starts[ci];j<end;++j){if(source_ids[j]==id)continue;double p[3]={sorted[j*3],sorted[j*3+1],sorted[j*3+2]},distance=0;for(int a=0;a<3;++a){double d=p[a]-q[a];distance+=d*d;}
   // A conservative round-off band delegates exact boundary decisions to the
   // existing CPU implementation; it never silently changes neighbour counts.
   if(fabs(distance-r2)<=fmax(1.e-30,r2)*9.5367431640625e-7)uncertain=true;
   if(distance>r2)continue;++n;double delta[3],delta2[3];for(int a=0;a<3;++a){delta[a]=p[a]-mean[a];mean[a]+=delta[a]/n;delta2[a]=p[a]-mean[a];}
   for(int a=0;a<3;++a)for(int b=a;b<3;++b){m2[a*3+b]+=delta[a]*delta2[b];m2[b*3+a]=m2[a*3+b];}zlo=fmin(zlo,p[2]);zhi=fmax(zhi,p[2]);
  }
 }
 float* output=out+unit*8;for(int f=0;f<8;++f)output[f]=nanf("");output[0]=(float)n;output[7]=n?(float)(zhi-zlo):nanf("");
 if(n>=3){double a[9],v[9];for(int k=0;k<9;++k)a[k]=m2[k]/n;diagonalize(a,v);int order[3]={0,1,2};for(int i=0;i<2;++i)for(int j=i+1;j<3;++j)if(a[order[j]*4]>a[order[i]*4]){int t=order[i];order[i]=order[j];order[j]=t;}
  double l[3];bool valid=true;double tolerance=2.8421709430404007e-14*fmax(1.,fabs(a[order[0]*4]));for(int k=0;k<3;++k){double value=a[order[k]*4];if(!isfinite(value)||value < -tolerance)valid=false;l[k]=fmax(0.,value);}
  // Repeated smallest eigenvalues make normal orientation non-unique.
  if(l[1]-l[2]<=fmax(1.e-30,l[0])*1.e-9)uncertain=true;
  // Almost exact oblique planes can expose the CPU reference's world-coordinate
  // round-off floor; leave those near-singular decisions to that same reference.
  double diagonal=fmax(m2[0],fmax(m2[4],m2[8]));
  if(l[2]<=fmax(1.e-30,l[0])*1.e-10&&fmin(m2[0],fmin(m2[4],m2[8]))>diagonal*1.e-12)uncertain=true;
  if(valid){double sum=l[0]+l[1]+l[2];if(l[0]>2.220446049250313e-16){output[1]=(float)((l[0]-l[1])/l[0]);output[2]=(float)((l[1]-l[2])/l[0]);output[3]=(float)(l[2]/l[0]);}if(sum>2.220446049250313e-16)output[4]=(float)(l[2]/sum);
   double normal[3]={v[order[2]],v[3+order[2]],v[6+order[2]]};output[5]=(float)fabs(normal[2]);double rough=0;for(int k=0;k<3;++k)rough+=(q[k]-mean[k])*normal[k];output[6]=(float)fabs(rough);
  }else uncertain=true;
 }
 if(uncertain)atomicOr(fallback+qi,1);
}
