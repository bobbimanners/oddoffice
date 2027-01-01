#include "cal.h"
#include <assert.h>
int main(int argc,char **argv) {
 int count,i,master=-1,trip=-1,newid=-1,moved=-1,*seconds;
 long *days;
 Date a,z;
 char path[4096]; FILE *f;
 (void)argc;
 zoneinit("America/Toronto");
 a=dateparse("20270104",3,"");
 assert(recurrence_preview(a,"FREQ=DAILY;WKST=SU;UNTIL=20270110",&count,&z)==1&&count==7&&z.day==civil(2027,1,10));
 assert(recurrence_preview(a,"FREQ=WEEKLY;BYDAY=MO,WE;COUNT=5",&count,&z)==1&&count==5&&z.day==civil(2027,1,18));
 a=dateparse("20270131",3,"");
 assert(recurrence_preview(a,"FREQ=MONTHLY;COUNT=3",&count,&z)==1&&count==3&&z.day==civil(2027,5,31));
 a=dateparse("20270312T090000",2,"America/Toronto");
 assert(recurrence_preview(a,"FREQ=DAILY;UNTIL=20270315T035959Z",&count,&z)==1&&count==3&&z.day==civil(2027,3,14));
 assert(recurrence_preview(a,"FREQ=DAILY",&count,&z)==0);
 assert(load(argv[1]));
 for(i=0;i<ne;i++){if(!strcmp(events[i].uid,"weekly")&&events[i].rid.kind<0)master=i;if(!strcmp(events[i].uid,"trip"))trip=i;if(!strcmp(events[i].uid,"weekly")&&events[i].rid.kind>=0)moved=i;}
 assert(master>=0&&trip>=0);assert(!strcmp(events[master].notes,"One\nTwo"));
 expand(civil(2026,3,6),civil(2026,3,7));
 assert(no==1&&hit(&occ[0],civil(2026,3,6)));
 days=grow(NULL,ne*sizeof *days);seconds=grow(NULL,ne*sizeof *seconds);
 history_latest(civil(2026,3,22),-1,days,seconds);
 assert(days[master]==civil(2026,3,8)); /* EXDATE and moved instance are not falsely reused */
 assert(days[moved]<civil(2026,3,22));
 history_latest(civil(2026,3,23),-1,days,seconds);
 assert(days[moved]==civil(2026,3,23));
 history_latest(civil(2026,3,29),-1,days,seconds);
 assert(days[master]==civil(2026,3,29));
 assert(no==1&&hit(&occ[0],civil(2026,3,6))); /* history never changes view */
 free(days);free(seconds);
 a=events[master].start;z=events[master].finish;
 assert(save_event(master,0,a,z,"Updated title","New room","First\nSecond",events[master].rule));
 assert(load(argv[1]));
 for(i=0;i<ne;i++)if(!strcmp(events[i].uid,"weekly")&&events[i].rid.kind<0){master=i;assert(!strcmp(events[i].title,"Updated title"));assert(!strcmp(events[i].notes,"First\nSecond"));assert(strstr(files[events[i].file].raw,"X-GOOGLE-EXTRA:KEEP"));assert(strstr(files[events[i].file].raw,"BEGIN:VALARM"));assert(strstr(files[events[i].file].raw,"RECURRENCE-ID"));}
 assert(!save_event(master,0,addminutes(a,60),addminutes(z,60),"Protected timing","","",events[master].rule));
 a=dateparse("20260325T093000",2,"America/Toronto");z=dateparse("20260325T100000",2,"America/Toronto");
 assert(save_event(-1,0,a,z,"A test, with semi; and slash\\","At home","Line one\nLine two","FREQ=DAILY;COUNT=2"));
 assert(load(argv[1]));
 for(i=0;i<ne;i++)if(!strcmp(events[i].title,"A test, with semi; and slash\\")){newid=i;assert(!strcmp(events[i].notes,"Line one\nLine two"));}
 assert(newid>=0);
 expand(civil(2026,3,25),civil(2026,3,27));assert(no==2);
 strcpy(path,files[events[newid].file].path);f=fopen(path,"a");assert(f);fputs("\n",f);fclose(f);
 assert(!save_event(newid,0,a,z,"No clobber","","",""));
 assert(load(argv[1]));for(i=0;i<ne;i++)if(!strcmp(events[i].title,"A test, with semi; and slash\\"))newid=i;
 assert(delete_event(newid));assert(access(path,F_OK)!=0);
 unload();return 0;
}
