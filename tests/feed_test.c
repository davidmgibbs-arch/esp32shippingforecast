#include "rss.h"
#include <assert.h>
#define ITEM(d,g,u) "<item><title>Wind &amp; sea</title><pubDate>" d "</pubDate><guid>" g "</guid><enclosure type='audio/mpeg' url='" u "' length='4096'/></item>"
static int parse(const char *xml,int chunk,Episode *best){
    Feed f;assert(rss_init(&f));int ok=1;
    for(int at=0;at<strlen(xml)&&ok;at+=chunk){
        int n=strlen(xml+at);if(n>chunk)n=chunk;
        ok=XML_Parse(f.parser,xml+at,n,0)==XML_STATUS_OK;
    }
    if(ok)ok=XML_Parse(f.parser,"",0,1)==XML_STATUS_OK;
    *best=f.best;XML_ParserFree(f.parser);return ok;
}
int main(void){
    const char *xml="<rss><channel>" ITEM("Fri, 06 Nov 2026 17:00:00 +0100","new","https://a/b?x=1&amp;y=2")
      ITEM("Fri, 06 Nov 2026 15:30:00 GMT","old","https://a/c")
      ITEM("Fri, 06 Nov 2026 18:00:00 GMT","unsafe","http://a/plain") "</channel></rss>";
    Episode e;for(int chunk=1;chunk<=128;chunk++){
        assert(parse(xml,chunk,&e));assert(!strcmp(e.id,"new"));assert(!strcmp(e.url,"https://a/b?x=1&y=2"));
        assert(!strcmp(e.title,"Wind & sea")&&e.bytes==4096);
    }
    assert(!parse("<rss><item>",3,&e));assert(!parse("<!DOCTYPE rss><rss/>",1,&e));
    assert(rss_date("31 Feb 2026 00:00:00 GMT")==0);
    assert(rss_date("Thu, 01 Jan 1970 01:00:00 +0100")==0);
    assert(!https_url_impl("https://a@b/x")&&!https_url_impl("https:///path"));
    puts("PASS RSS: 128 chunk boundaries, offset ordering, escaped values, misleading MIME, malformed XML, DTD, URL and date validation");
}
