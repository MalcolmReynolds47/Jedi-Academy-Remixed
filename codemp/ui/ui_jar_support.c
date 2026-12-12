// OS integration is available only from the local MP diagnostics page. GPL-2.0-only.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <wchar.h>
#include <string.h>
int UI_JAR_CopySummary(const char *summary){
 if(GetEnvironmentVariableW(L"JAR_TEST_SILENT",NULL,0))return 0;
 int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,summary,-1,NULL,0);
 if(count<1||count>1024)return 0;
 HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,count*sizeof(wchar_t));
 if(!data)return 0;
 wchar_t *buffer=(wchar_t*)GlobalLock(data);
 if(!buffer){GlobalFree(data);return 0;}
 MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,summary,-1,buffer,count);
 GlobalUnlock(data);
 HWND window=GetActiveWindow();
 if(!window||!OpenClipboard(window)){GlobalFree(data);return 0;}
 int ok=EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,data)!=NULL;
 CloseClipboard();if(!ok)GlobalFree(data);
 return ok;
}
int UI_JAR_OpenLogFolder(const char*home,const char*game){
 if(GetEnvironmentVariableW(L"JAR_TEST_SILENT",NULL,0))return 0;
 // Open an existing local directory only. No console or shell command strings.
 char path[2048];wchar_t folder[2048];
 if(strlen(home)<3||home[1]!=':'||(home[2]!='/'&&home[2]!='\\')||strlen(home)+strlen(game)+2>sizeof(path))return 0;
 if(!*game||strspn(game,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")!=strlen(game))return 0;
 strcpy(path,home);strcat(path,"\\");strcat(path,game);
 if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,folder,2048))return 0;
 DWORD flags=GetFileAttributesW(folder);
 if(flags==INVALID_FILE_ATTRIBUTES||!(flags&FILE_ATTRIBUTE_DIRECTORY))return 0;
 return (INT_PTR)ShellExecuteW(NULL,L"open",folder,NULL,NULL,SW_SHOWNORMAL)>32;
}
#else
int UI_JAR_CopySummary(const char*s){(void)s;return 0;}
int UI_JAR_OpenLogFolder(const char*h,const char*g){(void)h;(void)g;return 0;}
#endif
