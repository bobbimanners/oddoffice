#include "suite.h"
#include "keys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
void suite_status_set(SuiteStatus *status, const char *message)
{
    if (!message || !*message) return;
    snprintf(status->text, sizeof status->text, "%s", message);
    /* time() is whole seconds; +5 guarantees at least four seconds. */
    status->until = time(NULL) + 5;
}
int suite_status_capture(SuiteStatus *status, char *pending)
{
    if (*pending) {
        suite_status_set(status, pending);
        *pending = 0;
        return 1;
    }
    return 0;
}
const char *suite_status_text(const SuiteStatus *status, const char *pending)
{
    if (pending && *pending) return pending;
    return *status->text && time(NULL) < status->until ? status->text : "";
}

void suite_config_path(char *out, size_t cap)
{
    const char *p = getenv("ODDOFFICE_CONFIG"), *h = getenv("HOME");
    if (p && *p) snprintf(out, cap, "%s", p);
    else snprintf(out, cap, "%s/.oddofficerc", h ? h : ".");
}
static const struct { const char *name; int key; } named[] = {
    {"Enter",13},{"Tab",9},{"Space",32},{"Delete",K_DEL},{"Backspace",127},
    {"Left",K_LEFT},{"Right",K_RIGHT},{"Up",K_UP},{"Down",K_DOWN},
    {"Home",K_HOME},{"End",K_END},{"PageUp",K_PGUP},{"PageDown",K_PGDN},
    {"PgUp",K_PGUP},{"PgDn",K_PGDN},{"Shift-Tab",K_BTAB}
};
static char *trim(char *s)
{
    char *e;
    while (isspace((unsigned char)*s)) s++;
    e=s+strlen(s); while(e>s && isspace((unsigned char)e[-1])) *--e=0;
    return s;
}
static int parse(const char *s)
{
    unsigned i; int f; char tail;
    for(i=0;i<sizeof named/sizeof *named;i++) if(!strcasecmp(s,named[i].name)) return named[i].key;
    if (strlen(s)==1 && (unsigned char)*s>=32) return (unsigned char)*s;
    if ((s[0]=='F'||s[0]=='f') && sscanf(s+1,"%d%c",&f,&tail)==1 && f>=1 && f<=12) return K_F1+f-1;
    if (strlen(s)==6 && !strncasecmp(s,"Ctrl-",5) && isalpha((unsigned char)s[5])) return CTRL(s[5]);
    if (strlen(s)==5 && !strncasecmp(s,"Alt-",4) && s[4]>=33 && s[4]<=126 && s[4]!='[') return ALT(tolower((unsigned char)s[4]));
    return -1;
}
void suite_keyname(int k,char *out,size_t cap)
{
    unsigned i;
    for(i=0;i<sizeof named/sizeof *named;i++) if(k==named[i].key){snprintf(out,cap,"%s",named[i].name);return;}
    if(k>=K_F1&&k<=K_F12) snprintf(out,cap,"F%d",k-K_F1+1);
    else if(k>=ALT(33)&&k<=ALT(126)) snprintf(out,cap,"Alt-%c",toupper(k-ALT(0)));
    else if(k>0&&k<27) snprintf(out,cap,"Ctrl-%c",'A'+k-1);
    else if(k>=33&&k<=126) snprintf(out,cap,"%c",k);
    else snprintf(out,cap,"?");
}
int suite_bind(SuiteBinding *b,int n,const char *name,const char *spec)
{
    int a,i,j,k,h,list[12],count=0;char tmp[512],*p,*q;
    for(a=0;a<n&&strcmp(name,b[a].name);a++);
    if(a==n||strlen(spec)>=sizeof tmp)return 0;
    strcpy(tmp,spec);p=trim(tmp);
    if(*p&&strcasecmp(p,"none"))while(p){
        q=strchr(p,',');if(q)*q++=0;
        k=parse(trim(p));if(k<0||count==11)return 0;
        for(j=0;j<count&&list[j]!=k;j++);
        if(j==count)list[count++]=k;
        p=q;
    }
    for(j=0;j<count;j++)for(i=0;i<n;i++)if(i!=a)
        for(h=0;h<11&&b[i].keys[h]>=0;){
            if(b[i].keys[h]==list[j]){
                memmove(b[i].keys+h,b[i].keys+h+1,(11-h)*sizeof(int));
                b[i].keys[11]=-1;
            }else h++;
        }
    for(j=0;j<12;j++)b[a].keys[j]=j<count?list[j]:-1;
    return 1;
}
void suite_defaults(SuiteBinding *b,int n)
{
    int i,j;for(i=0;i<n;i++)for(j=0;j<12;j++)b[i].keys[j]=-1;
    for(i=0;i<n;i++)suite_bind(b,n,b[i].name,b[i].defaults);
}
int suite_dispatch(const SuiteBinding *b,int n,int k)
{
    int i,j;
    if(k>=ALT('A')&&k<=ALT('Z'))k=ALT(tolower(k-ALT(0)));
    if(k==10)k=13;
    for(i=0;i<n;i++)for(j=0;j<12&&b[i].keys[j]>=0;j++)if(b[i].keys[j]==k)return b[i].action;
    /* Unbound command keys must not fall through to built-in dispatch. */
    return -1;
}
void suite_print(const SuiteBinding *b,int n)
{
    int i,j;char key[32];
    for(i=0;i<n;i++){
        printf("bind.%s = ",b[i].name);
        for(j=0;j<12&&b[i].keys[j]>=0;j++){suite_keyname(b[i].keys[j],key,sizeof key);printf("%s%s",j?", ":"",key);}
        puts(j?"":"none");
    }
}

void suite_shortcut(const SuiteBinding *b,int n,int action,char *out,size_t cap)
{
    int i; if(!cap)return;out[0]=0;
    for(i=0;i<n;i++)if(b[i].action==action){if(b[i].keys[0]>=0)suite_keyname(b[i].keys[0],out,cap);return;}
}
