/* random/mutation fuzz of the JSON reader under ASan/UBSan */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../webcfg/webcfg_util.h"
static const char *seeds[]={"{\"ssid\":\"a\\u00e9\\ud83d\\ude00\",\"chan_list\":[8660,8670],\"bw\":2,\"on\":true,\"k\":{\"x\":[1,{\"y\":\"z\"}]}}",
 "{\"a\":\"\\\\\\\"\",\"b\":-1,\"c\":[],\"d\":{}}","{}","{\"x\":[[[[[1]]]]]}"};
int main(void){ srand(1234); char buf[600], out[64]; long arr[16]; wc_jr r; long v; int b; unsigned ok=0;
  for(int it=0; it<300000; it++){ const char*s=seeds[it%4]; size_t n=strlen(s); memcpy(buf,s,n);
    int muts=1+rand()%6; for(int m=0;m<muts;m++){ int op=rand()%4; size_t pos=n?rand()%n:0;
      if(op==0&&n) buf[pos]=(char)(rand()%256);
      else if(op==1&&n<sizeof buf-2){ memmove(buf+pos+1,buf+pos,n-pos); buf[pos]="{}[]\",:\\u0123456789e-"[rand()%22]; n++; }
      else if(op==2&&n>1){ memmove(buf+pos,buf+pos+1,n-pos-1); n--; }
      else if(op==3) n = n? rand()%n : 0; }
    char *copy=malloc(n?n:1); memcpy(copy,buf,n);         /* exact size: ASan catches over-reads */
    if(wc_jr_parse(&r,copy,n)==0){ ok++; const char*keys[]={"ssid","a","b","c","d","k","x","chan_list","bw","on"};
      for(int k=0;k<10;k++){ wc_jr_str(&r,keys[k],out,sizeof out); wc_jr_long(&r,keys[k],&v); wc_jr_bool(&r,keys[k],&b); wc_jr_long_array(&r,keys[k],arr,16);} }
    free(copy); }
  printf("JSON FUZZ OK (300000 inputs, %u parsed as valid)\n",ok); return 0; }
