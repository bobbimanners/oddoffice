#include "layout.h"
#include <assert.h>
int main(void){
    Block b[]={{0,2,8,0,0,0},{1,3,6,0,0,0},{2,5,9,0,0,0},{3,9,11,0,0,0},{4,3,4,0,0,0}};
    int i,j;lanes(b,5);for(i=0;i<5;i++)for(j=i+1;j<5;j++)if(b[i].first<b[j].last&&b[j].first<b[i].last)assert(b[i].lane!=b[j].lane);
    assert(b[0].lanes==3&&b[4].lanes==1);return 0;
}
