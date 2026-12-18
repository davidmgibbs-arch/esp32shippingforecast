#include "mp4.h"
#include <stdlib.h>
int main(int argc,char **argv){
    if(argc!=3)return 2;
    FILE *f=fopen(argv[1],"rb");if(!f)return 2;
    uint32_t duration;bool ok=mp4_info(f,&duration);fclose(f);
    printf("%s accepted=%d duration_ms=%u\n",argv[1],ok,duration);
    return ok==atoi(argv[2])&&(!ok||(duration>=1000&&duration<=1200))?0:1;
}
