#undef NDEBUG
#include <cassert>
#include <filesystem>
#include <memory>
#include <cstdio>
#include <string>
#include <vector>
#include <cerrno>
bool reject_large_writes=false;
size_t bounded_write(const void* p,size_t size,size_t count,FILE* f){if(reject_large_writes&&size*count>1024){errno=ENOSPC;return 0;}return fwrite(p,size,count,f);}
FILE* mapped_open(const char* path,const char* mode){std::string p=path;if(p.rfind("/data/",0)==0)p="test-data/"+p.substr(6);return fopen(p.c_str(),mode);}
int mapped_rename(const char* a,const char* b){auto map=[](const char* p){std::string s=p;return s.rfind("/data/",0)==0?"test-data/"+s.substr(6):s;};return rename(map(a).c_str(),map(b).c_str());}
int mapped_remove(const char* a){std::string p=a;if(p.rfind("/data/",0)==0)p="test-data/"+p.substr(6);return remove(p.c_str());}
#define rename mapped_rename
#define remove mapped_remove
#define fopen mapped_open
#define fwrite bounded_write
#include "desktop_pet.cc"
#undef fopen
#undef fwrite
#undef rename
#undef remove
#include "pocket_keys.h"
#include "podcast_ui.h"
std::vector<uint16_t> pixels(160*128);
uint16_t radio::Display::ReadPixel(int x,int y)const{return x>=0&&x<160&&y>=0&&y<128?pixels[y*160+x]:0;}
void radio::Display::DrawPixel(int x,int y,uint16_t c){if(x>=0&&x<160&&y>=0&&y<128)pixels[y*160+x]=c;}
void radio::Display::FillRect(int x,int y,int w,int h,uint16_t c){for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)DrawPixel(i,j,c);}
void radio::Display::FillScreen(uint16_t c){std::fill(pixels.begin(),pixels.end(),c);}
void snap(radio::Display& d,const std::string& name,int64_t ms=1000){if(name=="podcast-library")podcast::Draw(d,0,3,0,0,20,false,false,"",0,ms);else if(name=="podcast-episode")podcast::Draw(d,1,3,0,0,20,false,false,"EP.141 会逃走的三角饭团（上集）",3,ms);else if(name=="settings")house_ui::Settings(d,0,false,30,70);else desktop_pet::Draw(d,ms);FILE* f=fopen((name+".ppm").c_str(),"wb");assert(f);fprintf(f,"P6\n160 128\n255\n");for(auto c:pixels){uint8_t rgb[]={uint8_t((c>>11)*255/31),uint8_t(((c>>5)&63)*255/63),uint8_t((c&31)*255/31)};fwrite(rgb,1,3,f);}fclose(f);}

