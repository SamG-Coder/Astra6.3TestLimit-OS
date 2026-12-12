#pragma once
#include "lib.h"
static inline void at(int row,int col) { printf("\033[%d;%dH",row,col); }
static inline void bar(int row,const char *text) {
    printf("\033[%d;1H" BAR "  %s" EOL RESET,row,text);
}
static inline int leave(void) { print(SHOW CLEAR); return 0; }
static inline bool interactive(void) { return SC1(TTY,0) && SC1(TTY,1); }
static inline int min(int a,int b) { return a<b?a:b; }
static inline int max(int a,int b) { return a>b?a:b; }
static inline void truncate_text(char *dest,const char *s,int cap) {
    copystr(dest,s,cap+1);
    if ((int)strlen(s)>cap) copystr(dest+cap-3,"...",4);
}
