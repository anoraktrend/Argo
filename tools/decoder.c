// SPDX-License-Identifier: MIT
// Argo - Self-Extracting C Archives
// Copyright (c) 2026 Lucy Ada Randall
// See LICENSE file for full MIT license text.
//
// cc -Os -ffast-math -march=native -lpthread Argo.c -o extract && ./extract
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_MSC_VER)
#include <windows.h>
#include <direct.h>
#define MKDIR(p) _mkdir(p)
typedef HANDLE pthread_t;
static int pthread_create(pthread_t *t, void *a, void *(*f)(void*), void *d){
*t=CreateThread(NULL,0,(LPTHREAD_START_ROUTINE)f,d,0,NULL);return *t?0:-1;}
static int pthread_join(pthread_t t, void **r){
WaitForSingleObject(t,INFINITE);CloseHandle(t);return 0;}
#else
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#define MKDIR(p) mkdir(p,0777)
#endif
#endif
#include "banned.h"
#define M 3
static const unsigned char D[]={%%D%%};
static const char*N[]={%%N%%};
static const size_t S[]={%%S%%};
static const size_t C=%%C%%;
static size_t F=%%F%%;
static void x86(unsigned char*d,size_t n){
for(size_t i=0;i+4<n;i++)
if((d[i]==0xE8||d[i]==0xE9)&&(d[i+4]==0||d[i+4]==0xFF)){
unsigned a=(unsigned)d[i+1]|(unsigned)d[i+2]<<8|(unsigned)d[i+3]<<16;
a-=i;d[i+1]=a;d[i+2]=a>>8;d[i+3]=a>>16;i+=4;}}
static int v85(unsigned char c){return c=='!'?0:c<='['?c-34:c-35;}
static void b8(const unsigned char*i,size_t n,unsigned char*e){
size_t p=0,q=0,w;while(p+4<n){
w=0;for(int j=0;j<5;j++)w=w*85+v85(i[p++]);
e[q++]=w>>24;e[q++]=w>>16;e[q++]=w>>8;e[q++]=w;}
if(p<n){w=0;int j;for(j=0;p+j<n;j++)w=w*85+v85(i[p+j]);
for(;j<5;j++)w=w*85+84;for(j=3-(n-p)%5;j<4;j++)e[q++]=w>>(24-j*8);}}
static size_t rd_vl(const unsigned char*d,size_t*p){size_t v=0,s=0;unsigned char c;
do{c=d[(*p)++];v|=(size_t)(c&0x7F)<<s;s+=7;}while(c&0x80);return v;}
#define kTop ((unsigned)1<<24)
typedef struct{unsigned r,c;const unsigned char*b;size_t*p;}RC;
static int rc_init(RC*rc,const unsigned char*b,size_t*p){
rc->r=0xFFFFFFFF;rc->c=0;rc->b=b;rc->p=p;
unsigned char z=rc->b[(*p)++];
for(int i=0;i<4;i++)rc->c=(rc->c<<8)|rc->b[(*p)++];
return z==0;}
static void rc_n(RC*rc){
while(rc->r<kTop){rc->r<<=8;rc->c=(rc->c<<8)|rc->b[(*rc->p)++];}}
static int rc_b(RC*rc,unsigned short*pr){
unsigned v=*pr;unsigned b=(rc->r>>11)*v;
int s;if(rc->c<b){v+=((1<<11)-v)>>5;rc->r=b;s=0;
}else{v-=v>>5;rc->c-=b;rc->r-=b;s=1;}*pr=(unsigned short)v;rc_n(rc);return s;}
static unsigned rc_d(RC*rc,unsigned n){
unsigned r=0;for(unsigned i=0;i<n;i++){
rc->r>>=1;unsigned t=(rc->c-rc->r)>>31;
rc->c-=rc->r&(t-1);r=(r<<1)|(1-t);rc_n(rc);}return r;}
static int rc_bt(RC*rc,unsigned short*p,int n){
int m=1;for(int i=0;i<n;i++)m=(m<<1)+rc_b(rc,p+m);return m-(1<<n);}
static int rc_br(RC*rc,unsigned short*p,int n){
int m=1,s=0;for(int i=0;i<n;i++){int b=rc_b(rc,p+m);m=(m<<1)+b;s|=b<<i;}return s;}
static unsigned short PIV=2048/2;
static int rd_bit(const unsigned char*d,size_t*bp){
int r=(d[*bp/8]>>(*bp%8))&1;(*bp)++;return r;}
static int rd_bits(const unsigned char*d,size_t*bp,int n){
int v=0,i;for(i=0;i<n;i++)v=(v<<1)|rd_bit(d,bp);return v;}
static size_t rd_vlb(const unsigned char*d,size_t*bp){size_t v=0,s=0;int i;unsigned char c;
do{c=0;for(i=0;i<8;i++)c=(c<<1)|((d[*bp/8]>>(*bp%8))&1);(*bp)+=8;
v|=(size_t)(c&0x7F)<<s;s+=7;}while(c&0x80);return v;}
static int rd_huf(const unsigned char*d,size_t*bp,const int*cnt,const unsigned char*sym,int ml){
unsigned c=0;int i=0,fc=0;
for(int l=0;l<ml;l++){c=(c<<1)|rd_bit(d,bp);
int cc=cnt[l];if(cc>0&&(int)(c-fc)<cc)return sym[i+(c-fc)];
i+=cc;fc=(fc+cc)<<1;}return 0;}
static int rd_tbl(const unsigned char**p,int*cnt,unsigned char*sym){
int ml=*(*p)++,tot=0,j;
for(j=0;j<ml;j++){cnt[j]=*(*p)++;tot+=cnt[j];}
for(j=0;j<tot;j++)sym[j]=*(*p)++;
while(ml>0&&!cnt[ml-1])ml--;return ml>0?ml:1;}

static size_t lzma2_d(const unsigned char*in,size_t n,unsigned char*out,size_t out_sz){
size_t p=0,op=0;
while(p<n){
unsigned ctl=in[p++];
if(ctl==0)break;
if(ctl==1||ctl==2){
unsigned sz=(unsigned)in[p]<<8|in[p+1];p+=2;
if(op+sz>out_sz)return -1;
for(unsigned k=0;k<sz;k++)out[op+k]=in[p+k];p+=sz;op+=sz;continue;}
unsigned props=0,uc_hi=0;
if(ctl&0x80){props=in[p++];}
uc_hi=(ctl&0x1F)<<16;
unsigned uc=uc_hi|(unsigned)in[p]<<8|in[p+1];p+=2;
p+=2;
unsigned lc=3,lp=0,pb=2;
if(ctl&0x80){unsigned d=props;lc=d%9;d/=9;pb=d/5;lp=d%5;}
RC rc;if(!rc_init(&rc,in,&p))return -1;
size_t pc=1846+768*(1<<(lp+lc));unsigned short*pr=calloc(pc,2);
if(!pr)return -1;
for(size_t i=0;i<pc;i++)pr[i]=PIV;
unsigned short*im=pr;
unsigned short*ir=im+(12<<4);
unsigned short*ir0=ir+12;
unsigned short*ir1=ir0+12;
unsigned short*ir2=ir1+12;
unsigned short*irl=ir2+12;
unsigned short*ps=irl+(12<<4);
unsigned short*pd=ps+(4<<6);
unsigned short*pa=pd+(1+((1<<(14>>1))-14));
unsigned short*lc0=pa+(1<<4);
unsigned short*lc1=lc0+1;
unsigned short*ll=lc1+1;
unsigned short*lm=ll+(1<<4)*(1<<3);
unsigned short*lh=lm+(1<<4)*(1<<3);
unsigned short*rc0=lh+(1<<8);
unsigned short*rc1=rc0+1;
unsigned short*rl=rc1+1;
unsigned short*rm=rl+(1<<4)*(1<<3);
unsigned short*rh=rm+(1<<4)*(1<<3);
unsigned short*lp0=rh+(1<<8);
unsigned sr=0;
unsigned r0=0,r1=0,r2=0,r3=0;
size_t ep=0;
while(ep<uc&&ep<out_sz){
unsigned ps2=ep&((1<<pb)-1);
unsigned st2=(sr<<4)|ps2;
if(!rc_b(&rc,&im[st2])){
unsigned lb=ep>0?out[ep-1]:0;
unsigned ls=((ep&((1<<lp)-1))<<lc)|(lb>>(8-lc));
unsigned short*lp2=lp0+0x300*ls;
if(sr>=7){
unsigned mb=out[ep-r0-1];
int sy=1;
while(sy<256){
int mbit=(mb>>7)&1;mb<<=1;
int bit=rc_b(&rc,&lp2[((1+mbit)<<8)+sy]);
sy=(sy<<1)|bit;if(mbit!=bit)break;}
while(sy<256)sy=(sy<<1)|rc_b(&rc,&lp2[sy]);
out[ep++]=(unsigned char)(sy-256);
}else{
int sy=1;while(sy<256)sy=(sy<<1)|rc_b(&rc,&lp2[sy]);
out[ep++]=(unsigned char)(sy-256);}
if(sr<4)sr=0;else if(sr<10)sr-=3;else sr-=6;
}else{
if(!rc_b(&rc,&ir[sr])){
int L=rc_b(&rc,&lc0[0]);
if(L==0)L=rc_bt(&rc,ll+(ps2<<3),3);
else{
L=rc_b(&rc,&lc1[0]);
if(L==0)L=8+rc_bt(&rc,lm+(ps2<<3),3);
else L=16+rc_bt(&rc,lh,8);}
r3=r2;r2=r1;r1=r0;
unsigned ls2=L;if(ls2>3)ls2=3;
unsigned ps2v=rc_bt(&rc,ps+(ls2<<6),6);
if(ps2v<4)r0=ps2v;
else{
unsigned nd=(ps2v>>1)-1;
unsigned d0=((2|(ps2v&1))<<nd);
if(ps2v<14)r0=d0+rc_br(&rc,pd+d0-ps2v,nd);
else r0=d0+(rc_d(&rc,nd-4)<<4)+rc_br(&rc,pa,4);}
sr=sr<7?7:10;
L+=2;
for(int j=0;j<L;j++)out[ep+j]=out[ep+j-r0];ep+=L;
}else{
int ri;
if(!rc_b(&rc,&ir0[sr])){
ri=0;
if(!rc_b(&rc,&irl[st2])){
out[ep]=out[ep-r0];ep++;
sr=sr<7?9:11;continue;}
}else{
ri=1+rc_b(&rc,&ir1[sr]);
if(ri==2)ri+=rc_b(&rc,&ir2[sr]);}
int L=rc_b(&rc,&rc0[0]);
if(L==0)L=rc_bt(&rc,rl+(ps2<<3),3);
else{
L=rc_b(&rc,&rc1[0]);
if(L==0)L=8+rc_bt(&rc,rm+(ps2<<3),3);
else L=16+rc_bt(&rc,rh,8);}
unsigned d;
if(ri==0)d=r0;
else if(ri==1){d=r1;r1=r0;r0=d;}
else if(ri==2){d=r2;r2=r1;r1=r0;r0=d;}
else{d=r3;r3=r2;r2=r1;r1=r0;r0=d;}
sr=sr<7?8:11;
L+=2;
for(int j=0;j<L;j++)out[ep+j]=out[ep+j-d];ep+=L;
}}}
free(pr);
}return op;}
static void lz(const unsigned char*i,size_t n,unsigned char*e,size_t es){
int flg=i[0];
if(flg==0){for(size_t k=1;k<n;k++)e[k-1]=i[k];return;}
if(flg==3){size_t p=1;
size_t us=rd_vl(i,&p),e2=0;
while(e2<us){unsigned char b=i[p++];size_t r=rd_vl(i,&p);
memset(e+e2,b,r);e2+=r;}return;}
if(flg>=6){size_t r=lzma2_d(i+1,n-1,e,es);if(r>es)return;if(flg&1)x86(e,r);return;}
int e8=flg==2||flg==5;size_t p=1,q=0,r0=0,r1=0,r2=0;
if(flg>=4){
size_t us=rd_vl(i,&p);
int tc[16]={0};unsigned char ts[5];
int lc[4][16]={{0}};unsigned char ls[4][256];
int tml,lml;
{const unsigned char*pp=i+p;tml=rd_tbl(&pp,tc,ts);p+=pp-(i+p);}
for(int s=0;s<4;s++){const unsigned char*pp=i+p;lml=rd_tbl(&pp,lc[s],ls[s]);p+=pp-(i+p);}

size_t jump[4];for(int s=0;s<4;s++)jump[s]=(size_t)i[p+s]|((size_t)i[p+4+s]<<8)|((size_t)i[p+8+s]<<16)|((size_t)i[p+12+s]<<24);p+=16;
size_t bp_lit[4];for(int s=0;s<4;s++)bp_lit[s]=(p+jump[s])*8;
size_t bp=p*8;
while(q<us){
int t=rd_huf(i,&bp,tc,ts,tml);
if(t==0){int s=q&3;e[q++]=(unsigned char)rd_huf(i,&bp_lit[s],lc[s],ls[s],lml);}
else if(t>=1 && t<=3){
int L=rd_bits(i,&bp,8);
if(L==255)L=(int)(rd_vlb(i,&bp)+(size_t)255);L+=M;int o;
if(t==1)o=r0;else if(t==2){o=r1;r1=r0;r0=o;}else{o=r2;r2=r1;r1=r0;r0=o;}
int j;for(j=0;j<L;j++)e[q+j]=e[q+j-o];q+=L;}
else{int L=rd_bits(i,&bp,8);
if(L==255)L=(int)(rd_vlb(i,&bp)+(size_t)255);L+=M;
int o=0,shift=0,b;
do{b=rd_bits(i,&bp,8);o|=(b&127)<<shift;shift+=7;}while(b&128);
int j;for(j=0;j<L;j++)e[q+j]=e[q+j-o];q+=L;
r2=r1;r1=r0;r0=o;}
}return;}
while(p<n){unsigned char f=i[p++];
int b;for(b=0;b<4&&p<n;b++){int t=f&3;f>>=2;
if(t==0)e[q++]=i[p++];
else if(t==3){int b=i[p++];int L=(b&63)+M;int o;
if(L==M+63){size_t pp=p;L=(int)(rd_vl(i,&pp)+(size_t)63)+M;p=pp;}
int ri=b>>6;
if(ri==0)o=r0;else if(ri==1){o=r1;r1=r0;r0=o;}else{o=r2;r2=r1;r1=r0;r0=o;}
int j;for(j=0;j<L;j++)e[q+j]=e[q+j-o];q+=L;}
else{int L=i[p++]+M;
if(L==M+255){size_t pp=p;L=(int)(rd_vl(i,&pp)+(size_t)255)+M;p=pp;}
if(t==1){int o=i[p++];int j;for(j=0;j<L;j++)e[q+j]=e[q+j-o];q+=L;r2=r1;r1=r0;r0=o;}
else{int o=(i[p]<<8)|i[p+1];p+=2;int j;for(j=0;j<L;j++)e[q+j]=e[q+j-o];q+=L;r2=r1;r1=r0;r0=o;}}}
}
if(e8)x86(e,q);}
static char *dupstr(const char *s){size_t n=0;while(s[n])n++;char*p=malloc(n+1);if(!p)return 0;for(size_t k=0;k<=n;k++)p[k]=s[k];return p;}
static int mkpath(const char *path){
char *p=dupstr(path),*s=p,*last=0;if(!p)return 1;
for(;*s;s++)if(*s=='/'){last=s;*s=0;MKDIR(p);*s='/';}
if(last){*last=0;MKDIR(p);*last='/';}
free(p);return 0;}
static char *fixpath(const char *path){
char *p=dupstr(path),*q;if(!p)return 0;
for(q=p;*q=='/';q++);
if(q!=p){char*d=p;while((*d++=*q++));}
#ifdef _MSC_VER
for(char*s=p;*s;s++)if(*s=='/')*s='\\';
#endif
return p;}
typedef struct{unsigned char*d;size_t a;size_t z;}EJ;
static void *xt(void*p){EJ*j=p;size_t i;
size_t o=0;for(i=0;i<j->a;i++)o+=S[i];
for(i=j->a;i<j->z;i++){
char*fp=fixpath(N[i]);mkpath(fp);FILE*f=fopen(fp,"wb");free(fp);if(!f)return NULL;
fwrite(j->d+o,1,S[i],f);fclose(f);puts(N[i]);o+=S[i];}return NULL;}
int main(void){
size_t i,ts=0;
for(i=0;i<F;i++)ts+=S[i];
unsigned char*b=malloc(ts);if(!b)return 1;
size_t cl=(C+3)/4*4;
unsigned char*c=malloc(cl);if(!c){free(b);return 1;}
b8(D,(C+3)/4*5,c);lz(c,C,b,ts);free(c);
for(i=0;i<(size_t)F;i++)mkpath(N[i]);
long nh=1;
#ifdef _SC_NPROCESSORS_ONLN
nh=sysconf(_SC_NPROCESSORS_ONLN);
#endif
#ifdef _MSC_VER
{SYSTEM_INFO si;GetSystemInfo(&si);nh=(long)si.dwNumberOfProcessors;}
#endif
size_t nt=nh>0?(size_t)nh:1;
if(nt>F)nt=F;pthread_t*tt=malloc(nt*sizeof(pthread_t));
EJ*mj=malloc(nt*sizeof(EJ));
size_t cpf=F/nt;for(i=0;i<nt;i++){
mj[i].d=b;mj[i].a=i*cpf;mj[i].z=i==nt-1?F:(i+1)*cpf;
pthread_create(&tt[i],NULL,xt,&mj[i]);}
for(i=0;i<nt;i++)pthread_join(tt[i],NULL);
free(tt);free(mj);
free(b);return 0;}

