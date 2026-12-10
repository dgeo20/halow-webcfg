#include <stdio.h>
#include <string.h>
#include "../webcfg/webcfg_util.h"
static int fails=0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); fails++; } }while(0)
int main(void){
  uint8_t h[32]; char hx[65];
  wc_sha256("abc",3,h); wc_hex_encode(h,32,hx);
  CHECK(strcmp(hx,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")==0);
  const char *m="abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  wc_sha256(m,strlen(m),h); wc_hex_encode(h,32,hx);
  CHECK(strcmp(hx,"248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")==0);
  char big[1000]; memset(big,'a',sizeof big); wc_sha256(big,1000,h); wc_hex_encode(h,32,hx);
  CHECK(strcmp(hx,"41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3")==0);
  uint8_t o[64]; int n=wc_base64_decode("YWRtaW46c2VjcmV0",16,o,sizeof o); CHECK(n==12 && memcmp(o,"admin:secret",12)==0);
  CHECK(wc_crc16("123456789",9)==0x4B37);
  uint8_t ip[4]; CHECK(wc_ip_parse("192.168.200.37",ip)==0 && ip[3]==37); CHECK(wc_ip_parse("1.2.3",ip)<0); CHECK(wc_ip_parse("1.2.3.256",ip)<0);
  char ips[16]; uint8_t ipx[4]={10,0,255,1}; wc_ip_format(ipx,ips); CHECK(strcmp(ips,"10.0.255.1")==0);
  uint8_t k[4]; CHECK(wc_hex_decode("0aFf10ee",k,4)==0 && k[1]==0xff); CHECK(wc_hex_decode("0aFf10e",k,4)<0);
  /* JSON writer */
  char buf[256]; wc_jw w; wc_jw_init(&w,buf,sizeof buf);
  wc_jw_obj_begin(&w,NULL); wc_jw_str(&w,"s","a\"b\\c\n"); wc_jw_int(&w,"n",-42); wc_jw_int(&w,"z",0);
  wc_jw_arr_begin(&w,"a"); wc_jw_uint(&w,NULL,1); wc_jw_uint(&w,NULL,2); wc_jw_arr_end(&w);
  wc_jw_obj_begin(&w,"o"); wc_jw_bool(&w,"b",1); wc_jw_obj_end(&w); wc_jw_mac(&w,"m",(uint8_t[]){0xde,0xad,0,1,2,0xff});
  wc_jw_obj_end(&w);
  CHECK(strcmp(buf,"{\"s\":\"a\\\"b\\\\c\\n\",\"n\":-42,\"z\":0,\"a\":[1,2],\"o\":{\"b\":true},\"m\":\"DE:AD:00:01:02:FF\"}")==0);
  printf("%s\n",buf);
  /* JSON reader */
  const char *js="{ \"ssid\" : \"Mon r\\u00e9seau \\\"x\\\"\", \"nested\": {\"a\":[1,{\"b\":2}], \"ssid\":\"WRONG\"}, \"chan\":[8650, 8660 ,8670], \"bw\":2, \"neg\":-5, \"on\":true, \"off\":false, \"e\":[] }";
  wc_jr r; CHECK(wc_jr_parse(&r,js,strlen(js))==0);
  char s[40]; CHECK(wc_jr_str(&r,"ssid",s,sizeof s)==0); printf("ssid=[%s]\n",s); CHECK(strcmp(s,"Mon r\xc3\xa9seau \"x\"")==0);
  { const char *e="{\"a\":\"\\u2713\\ud83d\\ude00\",\"b\":\"\\ud83d\",\"c\":\"\\u0000\"}"; wc_jr r2; CHECK(wc_jr_parse(&r2,e,strlen(e))==0);
    CHECK(wc_jr_str(&r2,"a",s,sizeof s)==0 && strcmp(s,"\xe2\x9c\x93\xf0\x9f\x98\x80")==0); CHECK(wc_jr_str(&r2,"b",s,sizeof s)<0); CHECK(wc_jr_str(&r2,"c",s,sizeof s)<0); }
  long v; CHECK(wc_jr_long(&r,"bw",&v)==0 && v==2); CHECK(wc_jr_long(&r,"neg",&v)==0 && v==-5);
  int b; CHECK(wc_jr_bool(&r,"on",&b)==0 && b==1); CHECK(wc_jr_bool(&r,"off",&b)==0 && b==0);
  long arr[16]; CHECK(wc_jr_long_array(&r,"chan",arr,16)==3 && arr[2]==8670); CHECK(wc_jr_long_array(&r,"e",arr,16)==0);
  CHECK(wc_jr_find(&r,"missing")<0); CHECK(wc_jr_long(&r,"ssid",&v)<0);
  CHECK(wc_jr_str(&r,"ssid",s,5)<0);
  const char *bad[]={"{","{\"a\":}","{\"a\" 1}","[1,2]","{\"a\":1,}","{\"a\":1} x","{\"a\":\"\x01\"}",""};
  for(unsigned i=0;i<sizeof bad/sizeof*bad;i++){ CHECK(wc_jr_parse(&r,bad[i],strlen(bad[i]))!=0); }
  char toolong[4000]; strcpy(toolong,"{"); for(int i=0;i<120;i++) strcat(toolong,"\"k\":1,"); strcat(toolong,"\"z\":1}");
  CHECK(wc_jr_parse(&r,toolong,strlen(toolong))!=0);
  printf(fails? "UTIL TESTS FAILED (%d)\n":"UTIL TESTS OK\n",fails); return fails!=0;
}
