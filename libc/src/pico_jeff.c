/* Copyright (c) 2002 Jeff Johnston <jjohnstn@redhat.com>
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holder nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS AS IS
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
 * ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
#include <string.h>
#include <stdlib.h>
#include <errno.h>
char *strdup(const char *str)
{
    size_t len=strlen(str)+1;
    if(!len){errno=ENOMEM;return NULL;}
    char *copy=malloc(len);
    if(copy) memcpy(copy,str,len);
    return copy;
}
char *strndup(const char *str,size_t n)
{
    const char *ptr=str;
    size_t len;
    char *copy;
    while(n-- >0 && *ptr) ptr++;
    len=ptr-str;
    if(len==4294967295U){errno=ENOMEM;return NULL;}
    copy=malloc(len+1);
    if(copy){memcpy(copy,str,len);copy[len]='\0';}
    return copy;
}
void *memccpy(void *restrict dst0,const void *restrict src0,int endchar0,size_t len0)
{
    void *ptr=NULL;
    unsigned char *dst=dst0;
    const unsigned char *src=src0;
    unsigned char endchar=endchar0 & 0xff;
    while(len0--){
        if((*dst++=*src++)==endchar){ptr=dst;break;}
    }
    return ptr;
}
void *mempcpy(void *dst0,const void *src0,size_t len0)
{
    char *dst=dst0;
    const char *src=src0;
    while(len0--) *dst++=*src++;
    return dst;
}
