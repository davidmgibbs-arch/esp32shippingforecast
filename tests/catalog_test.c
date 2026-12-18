#include "catalog_host.h"
#include <assert.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
extern Catalog catalog;
void recover_catalog(void);
bool publish(Record *r);
bool playable_record(Record r);
const char *slot_path(int slot);
static bool failed;
bool current_failed(void){return failed;}
void mark_good(void){failed=false;}
bool play_file(const char *path,bool probe){FILE *f=fopen(path,"rb");if(!f)return false;int c=fgetc(f);fclose(f);return c=='A';}
static void writefile(const char *p,const char *txt){FILE *f=fopen(p,"wb");assert(f);fputs(txt,f);assert(!fclose(f));}
static Record stage(int slot,const char *data){
    writefile(slot_path(slot),data);Record r={.slot=slot,.size=strlen(data)};return r;
}
int main(void){
    mkdir("audio",0700);writefile("audio/incoming.m4a","A partial download");
    recover_catalog();assert(catalog.current.slot==-1);
    writefile(slot_path(0),"A seed");recover_catalog();assert(catalog.current.slot==0);
    Record r=stage(1,"A next");assert(publish(&r));recover_catalog();assert(catalog.current.slot==1&&catalog.backup.slot==0);
    r=stage(2,"A third");recover_catalog();assert(catalog.current.slot==1);assert(publish(&r));
    recover_catalog();assert(catalog.current.slot==2&&catalog.backup.slot==1);
    FILE *f=fopen("audio/index0.bin","rb");assert(f);Catalog saved;assert(fread(&saved,sizeof(saved),1,f)==1);fclose(f);
    for(size_t n=0;n<sizeof(saved);n++){
        f=fopen("audio/index0.bin","wb");assert(f);assert(fwrite(&saved,1,n,f)==n);fclose(f);
        recover_catalog();assert(catalog.gen==1&&catalog.current.slot==1&&catalog.backup.slot==0);
    }
    f=fopen("audio/index0.bin","wb");assert(fwrite(&saved,1,sizeof(saved),f)==sizeof(saved));fclose(f);
    recover_catalog();failed=true;r=stage(0,"A fourth");assert(publish(&r));recover_catalog();
    assert(catalog.current.slot==0&&catalog.backup.slot==1);
    writefile(slot_path(0),"X");assert(!playable_record(catalog.current)&&playable_record(catalog.backup));
    printf("PASS catalogue: seed, partial download, pre-publish reset, promotion, %zu torn manifest lengths, known-bad current, size mismatch\n",sizeof(saved));
}
