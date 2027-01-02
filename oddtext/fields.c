/* A conservative subset of ODF point bookmarks, document fields and
 * document-wide named sequences. Never evaluate arbitrary formulas. */
#include "fields.h"
#include <time.h>
#define T(x) NS_TXT "|" x
#define S(x) NS_STY "|" x
#define O(x) NS_OFF "|" x

static const char *const tags[] = {"title","subject","creator","file-name","word-count","date","time",NULL};

int fields_kind(XmlTree *tree, size_t node)
{
    const char *name;
    int i;
    if(node>=tree->count || tree->n[node].kind!=XN_ELEMENT)
        return 0;
    name=tree->n[node].name;
    if(strncmp(name,NS_TXT "|",sizeof(NS_TXT "|")-1))
        return 0;
    name+=sizeof(NS_TXT "|")-1;
    if(!strcmp(name,"bookmark") || !strcmp(name,"reference-mark"))
        return ATOM_BOOKMARK;
    if(!strcmp(name,"sequence"))
        return ATOM_SEQUENCE;
    for(i=0;tags[i];i++)
        if(!strcmp(name,tags[i]))
            return ATOM_FIELD;
    return 0;
}

int fields_name_valid(const char *name)
{
    size_t i, n = strlen(name);
    if (!n || n >= 64 || !((name[0] >= 'A' && name[0] <= 'Z') ||
        (name[0] >= 'a' && name[0] <= 'z') || name[0]=='_'))
        return 0;
    for (i=1;i<n;i++)
        if (!((name[i]>='A' && name[i]<='Z') || (name[i]>='a' && name[i]<='z') ||
            (name[i]>='0' && name[i]<='9') || name[i]=='_'))
            return 0;
    return 1;
}

/* Cached text is a single plain-text subtree; complex imported fields
 * remain protected. Empty content is legal. */
int fields_cached(XmlTree *tree, size_t node, Buf *out)
{
    size_t i;
    for (i=tree->n[node].first;i!=NO_NODE;i=tree->n[i].next) {
        XmlNode *n=&tree->n[i];
        if (n->kind!=XN_TEXT || n->truncated || strpbrk(n->value,"\r\n\t"))
            return 0;
        str(out,n->value);
        if (out->n>4096)
            return 0;
    }
    return 1;
}

static int exact_sequence(XmlTree *tree, size_t node, const char *name)
{
    const char *formula=xml_attr(&tree->n[node],T("formula"));
    const char *format=xml_attr(&tree->n[node],S("num-format"));
    char expected[96];
    Buf cached={0};
    int ok;
    if (!fields_name_valid(name) || !formula || (format && strcmp(format,"1")))
        return 0;
    snprintf(expected,sizeof expected,"ooow:%s+1",name);
    ok=!strcmp(expected,formula) && fields_cached(tree,node,&cached) &&
        tree->n[node].close_start>=tree->n[node].open_end;
    free(cached.s);
    return ok;
}

static size_t counter_find(SequenceCounter *c,size_t n,const char *name)
{
    size_t i;
    for(i=0;i<n;i++)
        if(!strcmp(c[i].name,name))
            return i;
    return NO_NODE;
}

int fields_counters(XmlTree *tree, SequenceCounter c[FIELD_LIMIT], size_t *count)
{
    size_t i,j;
    *count=0;
    memset(c,0,FIELD_LIMIT*sizeof *c);
    for(i=0;i<tree->count;i++)
        if(tree_is(tree,i,T("sequence-decl")) && tree_is(tree,tree->n[i].parent,T("sequence-decls")) &&
            tree_is(tree,tree->n[tree->n[i].parent].parent,O("text"))) {
            const char *name=xml_attr(&tree->n[i],T("name")), *scope=xml_attr(&tree->n[i],T("display-outline-level"));
            char *end;
            long n=scope?strtol(scope,&end,10):0;
            if(!name || strlen(name)>=sizeof c[0].name || *count==FIELD_LIMIT)
                return 0;
            if(counter_find(c,*count,name)!=NO_NODE)
                return 0;
            j=(*count)++;
            strcpy(c[j].name,name);
            c[j].scope=(scope && (*end || n<0 || n>10))?-1:(int)n;
            c[j].protected_counter=c[j].scope!=0 || !fields_name_valid(name);
        }
    /* A non-increment formula makes the whole sequence unsafe to refresh. */
    for(i=0;i<tree->count;i++)
        if(tree_is(tree,i,T("sequence"))) {
            const char *name=xml_attr(&tree->n[i],T("name"));
            if(name && (j=counter_find(c,*count,name))!=NO_NODE) {
                c[j].count++;
                if(!exact_sequence(tree,i,name))
                    c[j].protected_counter=1;
            }
        }
    return 1;
}

int fields_declare(const Buf *raw,const char *name,Buf *out)
{
    XmlTree tree={0};
    Buf decl={0},wrapper={0};
    SequenceCounter c[FIELD_LIMIT];
    size_t count,i,body=NO_NODE,container=NO_NODE,at;
    int ok=0;
    if(!fields_name_valid(name) || !tree_parse(&tree,0,"content.xml",raw->s,raw->n) ||
        tree.limited || !fields_counters(&tree,c,&count))
        goto done;
    if(counter_find(c,count,name)!=NO_NODE || count>=FIELD_LIMIT)
        goto done;
    for(i=0;i<tree.count;i++)
        if(tree_is(&tree,i,O("text")) && tree_is(&tree,tree.n[i].parent,O("body")))
            body=i;
    if(body==NO_NODE || tree.n[body].close_start<tree.n[body].open_end)
        goto done;
    for(i=tree.n[body].first;i!=NO_NODE;i=tree.n[i].next)
        if(tree_is(&tree,i,T("sequence-decls"))) {
            if(container!=NO_NODE) goto done;
            container=i;
        }
    fmt(&decl,"<text:sequence-decl xmlns:text=\"" NS_TXT "\" text:name=\"%s\" text:display-outline-level=\"0\"/>",name);
    if(container==NO_NODE) {
        str(&wrapper,"<text:sequence-decls xmlns:text=\"" NS_TXT "\">");
        add(&wrapper,decl.s,decl.n);
        str(&wrapper,"</text:sequence-decls>");
        at=tree.n[body].open_end;
        /* Variable declarations precede sequence declarations. */
        for(i=tree.n[body].first;i!=NO_NODE;i=tree.n[i].next)
            if(tree_is(&tree,i,T("variable-decls")) || tree_is(&tree,i,T("tracked-changes")) ||
                tree_is(&tree,i,O("forms")))
                at=tree.n[i].end;
        ok=tree_replace(&tree,0,at,at,wrapper.s,wrapper.n,out);
    } else if(tree.n[container].close_start>=tree.n[container].open_end)
        ok=tree_replace(&tree,0,tree.n[container].close_start,tree.n[container].close_start,decl.s,decl.n,out);
    else {
        size_t a=tree.n[container].start+1,z=a;
        while(z<tree.n[container].open_end && !strchr(" \r\n\t/>",raw->s[z])) z++;
        str(&wrapper,">");
        add(&wrapper,decl.s,decl.n);
        str(&wrapper,"</");
        add(&wrapper,raw->s+a,z-a);
        str(&wrapper,">");
        ok=tree_replace(&tree,0,tree.n[container].close_start,tree.n[container].open_end,wrapper.s,wrapper.n,out);
    }
done:
    free(decl.s);free(wrapper.s);tree_free(&tree);
    if(!ok) err("Cannot declare counter; invalid name, duplicate or protected declarations");
    return ok;
}

static void metadata(Doc *doc,const char *tag,Buf *out)
{
    XmlTree tree={0};
    Buf raw={0};
    char key[128];
    size_t i;
    snprintf(key,sizeof key,NS_DC "|%s",tag);
    if(package_member(doc,"meta.xml",&raw) && tree_parse(&tree,3,"meta.xml",raw.s,raw.n) && !tree.limited)
        for(i=0;i<tree.count;i++)
            if(tree_is(&tree,i,key) && tree_is(&tree,tree.n[i].parent,O("meta"))) {
                if(!fields_cached(&tree,i,out)) {
                    free(out->s);memset(out,0,sizeof *out);
                }
                break;
            }
    tree_free(&tree);free(raw.s);
}

int fields_value(Doc *doc,const char *tag,Buf *out)
{
    if(!strcmp(tag,"title") || !strcmp(tag,"subject") || !strcmp(tag,"creator"))
        metadata(doc,tag,out);
    else if(!strcmp(tag,"file-name")) {
        const char *name=doc->file?strrchr(doc->file,'/'):NULL;
        if(doc->file) str(out,name?name+1:doc->file);
    } else if(!strcmp(tag,"date") || !strcmp(tag,"time")) {
        char text[64];
        time_t now=time(NULL);
        struct tm *local=localtime(&now);
        if(local && strftime(text,sizeof text,!strcmp(tag,"date")?"%Y-%m-%d":"%H:%M:%S",local))
            str(out,text);
    } else if(!strcmp(tag,"word-count")) {
        size_t i,j;
        unsigned long count=0;
        for(i=0;i<doc->n;i++) {
            Block *b=&doc->b[i];
            int word=0;
            if(b->hidden || b->invisible) continue;
            for(j=0;j<b->n;j++) {
                unsigned atom=path_atom(doc,b->g[j].path);
                uint32_t ch=b->g[j].ch;
                if(atom && doc->paths[atom].atom!=ATOM_LINK) continue;
                if(ch==' ' || ch=='\n' || ch=='\t') word=0;
                else if(!word) { count++; word=1; }
            }
        }
        fmt(out,"%lu",count);
    } else
        return 0;
    return 1;
}

/* Recalculate the simple native field caches in one lexical pass. Imported
 * formats, fixed values, and nontrivial sequences remain untouched. */
int fields_refresh(Doc *doc,const Buf *raw,Buf *out,int sequences_only)
{
    XmlTree tree={0};
    SequenceCounter c[FIELD_LIMIT];
    unsigned counts[FIELD_LIMIT]={0};
    size_t i,j,n,last=0;
    int ok=0;
    if(!tree_parse(&tree,0,"content.xml",raw->s,raw->n) || tree.limited ||
        !fields_counters(&tree,c,&n))
        goto done;
    for(i=0;i<tree.count;i++) {
        XmlNode *node=&tree.n[i];
        int kind=fields_kind(&tree,i), update=0;
        Buf value={0},old={0};
        if(kind==ATOM_SEQUENCE) {
            const char *name=xml_attr(node,T("name"));
            if(name && (j=counter_find(c,n,name))!=NO_NODE && !c[j].protected_counter) {
                fmt(&value,"%u",++counts[j]);
                update=1;
            }
        } else if(!sequences_only && kind==ATOM_FIELD) {
            const char *tag=strrchr(node->name,'|');
            const char *display=xml_attr(node,T("display"));
            if(tag && ((!strcmp(tag+1,"file-name") && node->na==1 && display &&
                !strcmp(display,"name-and-extension")) || (strcmp(tag+1,"file-name") && node->na==0)))
                update=fields_value(doc,tag+1,&value);
        }
        if(update && fields_cached(&tree,i,&old) && node->close_start>=node->open_end &&
            (old.n!=value.n || (old.n && memcmp(old.s,value.s,old.n)))) {
            add(out,raw->s+last,node->open_end-last);
            if(value.n) escxml(out,value.s);
            last=node->close_start;
        }
        free(value.s);free(old.s);
    }
    add(out,raw->s+last,raw->n-last);
    ok=1;
done:
    tree_free(&tree);
    if(!ok) err("Cannot safely refresh fields or counter declarations");
    return ok;
}
