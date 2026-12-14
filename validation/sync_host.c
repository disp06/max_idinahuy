#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <sys/stat.h>
#include <assert.h>
#define ROOT "installed/"
#define logmsg(...) do{printf(__VA_ARGS__);puts("");}while(0)
#define sceIoMkdir mkdir
#define net_start() 0
#define sceHttpCreateTemplate(...) 1
#define sceHttpCreateConnectionWithURL(...) 1
#define sceHttpCreateRequestWithURL(...) 1
#define sceHttpDeleteTemplate(...)
#define sceHttpDeleteRequest(...)
#define sceHttpDeleteConnection(...) fclose(input)
#define sceHttpTerm()
#define sceHttpSendRequest(...) ((input=fopen(url+strlen(DATA_URL),"rb"))?0:-1)
#define sceHttpGetStatusCode(r,p) (*(p)=200)
#define SCE_HTTP_STATUS_CODE_OK 200
#define sceHttpReadData(r,b,s) fread(b,1,s,input)
static FILE *input;
#include "sync.inc"
int main(void){
 mkdir(ROOT,0777);
 assert(!data_sync()&&file_total==16);
 assert(!data_sync());
}
