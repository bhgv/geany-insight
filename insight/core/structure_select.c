/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Shared bracket, function and nominal ranges over byte-preserving lexical masks.
 * RU: Общие скобочные, функциональные и именованные диапазоны по лексическим маскам с байтовыми смещениями. */
#include "structure_select.h"
#include "identifier.h"
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
static int opener(char c) { return c=='(' || c=='[' || c=='{'; }
static int closer(char c) { return c==')' || c==']' || c=='}'; }
static int matches(char a,char b) { return (a=='(' && b==')') || (a=='[' && b==']') || (a=='{' && b=='}'); }
static int select_pair(const char *mask,size_t length,size_t begin,size_t end,int matching,size_t *first,size_t *last) {
 if(!mask || !first || !last || begin>end || end>length || length>SIZE_MAX/sizeof(size_t)) return -1;
 size_t target=begin;
 if(matching) {
  if(target<length && (opener(mask[target]) || closer(mask[target]))) {}
  else if(target && (opener(mask[target-1]) || closer(mask[target-1]))) target--;
  else return 0;
 }
 size_t count=0;
 for(size_t i=0;i<length;i++) if(opener(mask[i])) count++;
 if(!count) return 0;
 size_t *stack=malloc(count*sizeof(size_t));if(!stack) return -1;
 size_t depth=0,best=SIZE_MAX,a=0,z=0;
 for(size_t i=0;i<length;i++) {
  if(opener(mask[i])) { stack[depth++]=i;continue; }
  if(!closer(mask[i])) continue;
  /* Do not fabricate pairs across mismatched delimiters in unfinished code. */
  if(!depth || !matches(mask[stack[depth-1]],mask[i])) { depth=0;continue; }
  size_t start=stack[--depth],finish=i+1;
  int contains=matching ? (target==start || target==i) :
   (start<=begin && end<=finish && (begin!=end || begin<finish) && !(start==begin && finish==end));
  if(contains && finish-start<best) { best=finish-start;a=start;z=finish; }
 }
 free(stack);if(best==SIZE_MAX) return 0;
 *first=a;*last=z;return 1;
}
int insight_select_block(const char *mask,size_t length,size_t begin,size_t end,size_t *first,size_t *last) {
 return select_pair(mask,length,begin,end,0,first,last);
}
int insight_select_match(const char *mask,size_t length,size_t caret,size_t *first,size_t *last) {
 if(!mask || !first || !last || caret>length) return -1;
 size_t target=caret;
 if(target<length && (opener(mask[target]) || closer(mask[target]))) {}
 else if(target && (opener(mask[target-1]) || closer(mask[target-1]))) target--;
 else return 0;
 if(closer(mask[target])) return select_pair(mask,length,target,target,1,first,last);
 size_t capacity=32,depth=0;char *stack=malloc(capacity);if(!stack) return -1;
 for(size_t i=target;i<length;i++) {
  if(opener(mask[i])) {
   if(depth==capacity) {
    if(capacity>SIZE_MAX/2) { free(stack);return -1; }
    char *grown=realloc(stack,capacity*2);if(!grown) { free(stack);return -1; }stack=grown;capacity*=2;
   }
   stack[depth++]=mask[i];
  } else if(closer(mask[i])) {
   if(!depth || !matches(stack[depth-1],mask[i])) { free(stack);return 0; }
   if(!--depth) { *first=target;*last=i+1;free(stack);return 1; }
  }
 }
 free(stack);return 0;
}
/* A brace-bodied definition, starting at the parser's declaration line. */
int insight_function_extent(const char *mask,size_t length,size_t declaration,size_t *last) {
 if(!mask || !last || declaration>=length) return -1;
 int parameters=0,initializer=0;
 for(size_t i=declaration;i<length;i++) {
  char c=mask[i];
  if(c=='(' || c=='[') {
   size_t a=0,z=0;if(insight_select_match(mask,length,i,&a,&z)!=1 || a!=i) return 0;
   if(c=='(') parameters=1;
   i=z-1;continue;
  }
  if(c==';' || c=='}') return 0;
  if(c==':' && parameters && (i==0 || mask[i-1]!=':') && (i+1==length || mask[i+1]!=':')) initializer=1;
  if(c=='=' && i+1<length && mask[i+1]=='>') {
   size_t next=i+2;while(next<length && (mask[next]==' ' || mask[next]=='\t' || mask[next]=='\r' || mask[next]=='\n')) next++;
   if(next==length || mask[next]!='{') return 0;
  }
  if(c=='{') {
   if(!parameters) return 0;
   size_t a=0,z=0;if(insight_select_match(mask,length,i,&a,&z)!=1 || a!=i) return 0;
   size_t next=z;while(next<length && (mask[next]==' ' || mask[next]=='\t' || mask[next]=='\r' || mask[next]=='\n')) next++;
   if(next<length && (mask[next]=='{' || (initializer && mask[next]==','))) { i=z-1;continue; }
   *last=z;return 1;
  }
 }
 return 0;
}
int insight_neighbor_position(const size_t *positions,size_t count,size_t current,int direction,size_t *next) {
 if((!positions && count) || !next || (direction!=1 && direction!=-1)) return -1;
 int found=0;size_t best=0;
 for(size_t i=0;i<count;i++) {
  size_t value=positions[i];
  if((direction>0 && value>current && (!found || value<best)) ||
     (direction<0 && value<current && (!found || value>best))) { best=value;found=1; }
 }
 if(found) *next=best;
 return found;
}

static unsigned call_flags(uint32_t code) { return code=='$' ? 3 : insight_identifier_flags(code); }
int insight_next_call(const char *mask,size_t length,size_t *cursor,size_t *first,size_t *last) {
 static const char *keywords[]={"if","for","while","switch","catch","sizeof","alignof","decltype","typeof","return","static_assert","synchronized","with"};
 if(!mask || !cursor || !first || !last || *cursor>length) return -1;
 size_t i=*cursor;
 while(i<length) {
  uint32_t code=0;size_t width=insight_identifier_decode(mask,length,i,&code);unsigned flags=call_flags(code);
  if(!width || !(flags&2)) { i+=width ? width : 1;continue; }
  size_t begin=i;int valid=(flags&1)!=0;
  if(i) { size_t previous=insight_identifier_previous(mask,i);uint32_t before=0;size_t n=insight_identifier_decode(mask,length,previous,&before);if(n && previous+n==i && (call_flags(before)&2)) valid=0; }
  i+=width;
  while(i<length) { width=insight_identifier_decode(mask,length,i,&code);if(!width || !(call_flags(code)&2)) break;i+=width; }
  if(!valid) continue;
  size_t end=i,j=i;
  while(j<length && (mask[j]==' ' || mask[j]=='\t' || mask[j]=='\r' || mask[j]=='\n')) j++;
  if(j==length || mask[j]!='(') continue;
  int skip=0;
  for(size_t k=0;k<sizeof keywords/sizeof keywords[0];k++) if(strlen(keywords[k])==end-begin && !memcmp(mask+begin,keywords[k],end-begin)) { skip=1;break; }
  if(skip) continue;
  *cursor=i;*first=begin;*last=end;return 1;
 }
 *cursor=length;return 0;
}

static int horizontal(char c) { return c==' ' || c=='\t' || c=='\r'; }
static int word_char(unsigned char c) { return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c>=128; }
static int word_is(const char *mask,size_t begin,size_t end,const char *word) { return end-begin==strlen(word) && !memcmp(mask+begin,word,end-begin); }
static size_t indentation(const char *text,size_t start,size_t end) { size_t width=0;for(size_t i=start;i<end;i++) { if(text[i]==' ') width++;else if(text[i]=='\t') width=(width/8+1)*8;else break; }return width; }
#include "structure-verilog/ranges.inc"
#include "structure-verilog/calls.inc"

#include "structure_legacy.inc"

int insight_function_range(const char *text,const char *mask,size_t length,size_t declaration,InsightFunctionStyle style,size_t *body,size_t *last) {
 return function_range_impl(text,mask,length,declaration,style,body,last,0);
}
int insight_suite_range(const char *text,const char *mask,size_t length,size_t declaration,InsightFunctionStyle style,size_t *body,size_t *last) {
 return function_range_impl(text,mask,length,declaration,style,body,last,1);
}
static size_t nominal_space(const char *mask,size_t length,size_t at) { while(at<length && (horizontal(mask[at]) || mask[at]=='\n')) at++;return at; }
static size_t nominal_word(const char *mask,size_t length,size_t at) { while(at<length && word_char((unsigned char)mask[at])) at++;return at; }
/* EN: Find named keyword definition in text/mask from declaration under style; write body/last on success, return 1/0/-1.
 * RU: Ищет определение name вида keyword в text/mask с declaration по style; записывает body/last при успехе, возвращает 1/0/-1. */
int insight_nominal_range(const char *text, const char *mask, size_t length, size_t declaration, const char *name, const char *keyword, InsightFunctionStyle style, size_t *body, size_t *last)
{
    if (!text || !mask || !name || !*name || strlen(name)>1024 || !keyword || !body || !last || declaration>=length || length>2u*1024u*1024u || style<INSIGHT_FUNCTION_BRACES || style>INSIGHT_FUNCTION_VERILOG) return -1;
    if (style==INSIGHT_FUNCTION_VERILOG) return insight_verilog_definition(mask, length, declaration, name, keyword, body, last);
    const char *kinds[] =
    {
        "class", "struct", "union", "enum", "namespace", "interface"
    };
    int known = 0;
    for (size_t k = 0; k<sizeof kinds/sizeof kinds[0]; k++) if (!strcmp(keyword, kinds[k])) known = 1;
    if (!known || style==INSIGHT_FUNCTION_LUA) return 0;
    size_t limit = length-declaration>16384 ? declaration+16384 : length, at = declaration, groups = 0;
    while (at<limit && horizontal(mask[at])) at++;
    if (style==INSIGHT_FUNCTION_BRACES)
    {
        for (; ; )
        {
            if (at>=limit) return 0;
            if (mask[at]=='[')
            {
                size_t first, end;
                if (++groups>128 || insight_select_match(mask, limit, at, &first, &end)!=1) return 0;
                at = nominal_space(mask, limit, end);
                continue;
            }
            size_t end = nominal_word(mask, limit, at);
            if (word_is(mask, at, end, keyword))
            {
                at = end;
                break;
            }
            if (word_is(mask, at, end, "template"))
            {
                at = nominal_space(mask, limit, end);
                if (at==limit || mask[at]!='<') return 0;
                unsigned depth = 1;
                at++;
                while (at<limit && depth)
                {
                    if (mask[at]=='<')
                    {
                        if (++depth>64) return 0;
                    }
                    else if (mask[at]=='>') depth--;
                    else if (mask[at]==';' || mask[at]=='{') return 0;
                    else if (mask[at]=='(' || mask[at]=='[')
                    {
                        size_t first, finish;
                        if (++groups>128 || insight_select_match(mask, limit, at, &first, &finish)!=1) return 0;
                        at = finish;
                        continue;
                    }
                    at++;
                }
                if (depth) return 0;
                at = nominal_space(mask, limit, at);
                continue;
            }
            const char *prefixes[] =
            {
                "typedef", "inline", "export", "default", "public", "protected", "private", "internal", "abstract", "sealed", "static", "partial", "readonly", "ref", "unsafe", "final", "strictfp"
            };
            int prefix = 0;
            for (size_t k = 0; k<sizeof prefixes/sizeof prefixes[0]; k++) if (word_is(mask, at, end, prefixes[k])) prefix = 1;
            if (!prefix) return 0;
            at = nominal_space(mask, limit, end);
        }
    }
    else
    {
        if (strcmp(keyword, "class")) return 0;
        size_t end = nominal_word(mask, limit, at);
        if (!word_is(mask, at, end, "class")) return 0;
        at = end;
    }
    at = nominal_space(mask, limit, at);
    if (!strcmp(keyword, "enum"))
    {
        size_t end = nominal_word(mask, limit, at);
        if (word_is(mask, at, end, "class") || word_is(mask, at, end, "struct")) at = nominal_space(mask, limit, end);
    }
    size_t begin = at, end = nominal_word(mask, limit, at);
    if (begin==end) return 0;
    if (!strcmp(keyword, "namespace")) while (end+1<limit && mask[end]==':' && mask[end+1]==':')
    {
        begin = end+2;
        end = nominal_word(mask, limit, begin);
        if (begin==end) return 0;
    }
    if (end-begin!=strlen(name) || memcmp(mask+begin, name, end-begin)) return 0;
    if (style==INSIGHT_FUNCTION_PYTHON) return insight_suite_range(text, mask, length, declaration, style, body, last);
    unsigned angle = 0;
    int bases = 0;
    for (at = end; at<limit; )
    {
        if (mask[at]=='=' || mask[at]==';' || mask[at]=='}') return 0;
        if (mask[at]=='{')
        {
            size_t first, finish;
            if (insight_select_match(mask, length, at, &first, &finish)!=1) return 0;
            if (!angle)
            {
                *body = at+1;
                *last = finish;
                return 1;
            }
            if (++groups>128 || finish>limit) return 0;
            at = finish;
            continue;
        }
        if (mask[at]=='(' || mask[at]=='[')
        {
            size_t first, finish;
            if (++groups>128 || insight_select_match(mask, limit, at, &first, &finish)!=1) return 0;
            at = finish;
            continue;
        }
        if (mask[at]=='<')
        {
            if (++angle>64) return 0;
            at++;
            continue;
        }
        if (mask[at]=='>')
        {
            if (!angle) return 0;
            angle--;
            at++;
            continue;
        }
        if (mask[at]==':' && !angle) bases = 1;
        if (word_char((unsigned char)mask[at]))
        {
            end = nominal_word(mask, limit, at);
            if (!angle && !bases && !word_is(mask, at, end, "final"))
            {
                if (word_is(mask, at, end, "extends") || word_is(mask, at, end, "implements") || word_is(mask, at, end, "where")) bases = 1;
                else return 0;
            }
            at = end;
            continue;
        }
        at++;
    }
    return 0;
}
/* EN: Expand begin/end to the smallest enclosing suite in text/mask/style; write first/last on success, return 1/0/-1.
 * RU: Расширяет begin/end до наименьшего блока в text/mask/style; записывает first/last при успехе, возвращает 1/0/-1. */
int insight_select_suite(const char *text, const char *mask, size_t length, size_t begin, size_t end, InsightFunctionStyle style, size_t *first, size_t *last)
{
    if (!text || !mask || !first || !last || begin>end || end>length || style<INSIGHT_FUNCTION_BRACES || style>INSIGHT_FUNCTION_VERILOG) return -1;
    if (style==INSIGHT_FUNCTION_VERILOG) return hdl_select(mask, length, begin, end, first, last);
    if (style==INSIGHT_FUNCTION_BRACES) return insight_select_block(mask, length, begin, end, first, last);
    size_t best = SIZE_MAX, a = 0, z = 0;
    if (insight_select_block(mask, length, begin, end, &a, &z)==1) best = z-a;
    for (size_t line = 0; line<length && line<=begin; )
    {
        size_t body = 0, finish = 0;
        if (function_range_impl(text, mask, length, line, style, &body, &finish, 1)==1 && end<=finish &&
     (begin!=end || begin<finish) && !(line==begin && finish==end) && finish-line<best)
        {
            best = finish-line;
            a = line;
            z = finish;
        }
        while (line<length && mask[line]!='\n') line++;
        if (line<length) line++;
    }
    if (best==SIZE_MAX) return 0;
    *first = a;
    *last = z;
    return 1;
}
