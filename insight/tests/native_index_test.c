/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../desktop/glib_compat.h"
#include "../../src/insight-index.h"
#include "../desktop/relation_query.h"
#include "../desktop/source_mask.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../src/tagmanager/tm_ctags.h"
#include "../../src/tagmanager/tm_workspace.h"
#include <glib/gstdio.h>
typedef struct { TMSourceFile *source; const char *path; InsightIndex *shared; GMutex *mutex; GCond *ready; guint *waiting; gboolean *start; } ParserThread;
static gpointer parse_in_worker(gpointer data) {
 ParserThread *job=data; g_mutex_lock(job->mutex); (*job->waiting)++; g_cond_broadcast(job->ready); while(!*job->start) g_cond_wait(job->ready,job->mutex); g_mutex_unlock(job->mutex);
 InsightIndex *index=insight_index_new(); const char *code="class Parallel { public: int run(int x) { return x; } };\nint concurrent_function(void) { return 1; }\n";
 for(guint n=0;n<50;n++) {
  assert(insight_native_parse(index,job->source,job->path,code,strlen(code))); const InsightSymbol *hit[1]; assert(insight_index_find(index,"concurrent_function",1,hit,1)==1); assert(hit[0]->line==2);
  InsightIndex *held=insight_index_ref(job->shared); assert(insight_index_find(held,"immutable_symbol",1,hit,1)==1); assert(!strcmp(hit[0]->path,"/immutable.c")); insight_index_free(held);
 }
 insight_index_free(index); insight_index_free(job->shared); return NULL;
}
static int cpp_only(const InsightSymbol *symbol,void *data) { (void)data;return !g_str_has_suffix(symbol->path,".py"); }
static void owner_is(const InsightIndex *index,const char *path,const char *scope,const char *expression,const char *expected) { gboolean member=FALSE;gchar *owner=insight_native_member_owner(index,path,scope,100000,expression,strlen(expression),&member);assert(member);assert(!g_strcmp0(owner,expected));g_free(owner); }
static void python_navigation_test(void) {
 const gchar *code="value = 99\nclass Alpha:\n    value = 1\n    def method(self, arg: int):\n        local = arg\n        def inner():\n            return local\n        return self.value + local\nclass Beta:\n    value = 2\n    def method(self):\n        return self.value\nvalue += 1\nprint()\nAlpha.value\n";
 gchar filename[]="python-native-XXXXXX";gint fd=g_mkstemp(filename);assert(fd>=0);g_close(fd,NULL);gchar *path=insight_canonicalize_filename(filename,NULL);
 TMSourceFile *file=tm_source_file_new(path,"Python");InsightIndex *index=insight_index_new();assert(insight_native_parse(index,file,path,code,strlen(code)));
 gchar *mask=insight_source_code_mask(code,strlen(code),INSIGHT_CODE_PYTHON,NULL);InsightNativeSource source={code,mask,strlen(code),NULL};
 gsize pos=strstr(code,"self.value +")-code+5;gchar *scope=insight_native_python_scope(index,path,&source,pos);assert(!g_strcmp0(scope,"Alpha::method"));gboolean member=FALSE;
 gchar *owner=insight_native_python_owner(index,path,scope,8,&source,pos,&member,NULL,NULL);assert(member && !g_strcmp0(owner,"Alpha"));const InsightSymbol *field=NULL;assert(insight_member_query(index,owner,"value",path,NULL,NULL,&field,1,NULL,NULL)==1 && field->line==3);g_free(owner);
 const InsightSymbol *tags[8];gsize count=insight_index_find(index,"value",1,tags,8);assert(count==3);
 for(gsize i=0;i<count;i++) assert((insight_native_python_rank(index,tags[i],path,scope,8)>=0)==(!*tags[i]->scope));
 count=insight_index_find(index,"local",1,tags,8);assert(count==1);assert(insight_native_python_rank(index,tags[0],path,scope,8)>=0);g_free(scope);
 pos=strstr(code,"return local")-code+7;scope=insight_native_python_scope(index,path,&source,pos);assert(!g_strcmp0(scope,"Alpha::method::inner"));assert(insight_native_python_rank(index,tags[0],path,scope,7)>=0);g_free(scope);
 pos=strstr(code,"value +=")-code;scope=insight_native_python_scope(index,path,&source,pos);assert(scope==NULL);assert(insight_native_python_rank(index,tags[0],path,scope,13)<0);
 pos=strstr(code,"Alpha.value")-code+6;owner=insight_native_python_owner(index,path,NULL,15,&source,pos,&member,NULL,NULL);assert(member && !g_strcmp0(owner,"Alpha"));g_free(owner);
 count=insight_index_find(index,"method",1,tags,8);assert(count==2);for(gsize i=0;i<count;i++) assert(insight_native_python_rank(index,tags[i],path,NULL,13)<0);
 g_free(mask);
 const gchar *closures="class Alpha:\n    value = 1\n    def method(self):\n        def nested():\n            return self.value\n        def shadow(self):\n            return self.value\n        def rebound():\n            self = object()\n            return self.value\n        def forward():\n            return self.value\n            self = object()\n        return nested()\n    @classmethod\n    def factory(cls):\n        def nested_class():\n            return cls.value\n        return nested_class()\ndef outer():\n    def fake(self):\n        return self.value\n";
 assert(insight_native_parse(index,file,path,closures,strlen(closures)));
 mask=insight_source_code_mask(closures,strlen(closures),INSIGHT_CODE_PYTHON,NULL);source=(InsightNativeSource){closures,mask,strlen(closures),NULL};
 const gchar *probe=closures;
 for(guint n=0;n<5;n++) {
  probe=strstr(probe,"self.value");assert(probe);pos=probe-closures+5;
  scope=insight_native_python_scope(index,path,&source,pos);
  owner=insight_native_python_owner(index,path,scope,1,&source,pos,&member,NULL,NULL);
  assert(member);assert(!g_strcmp0(owner,n==0 ? "Alpha" : NULL));
  g_free(owner);g_free(scope);probe++;
 }
 pos=strstr(closures,"cls.value")-closures+4;scope=insight_native_python_scope(index,path,&source,pos);
 owner=insight_native_python_owner(index,path,scope,1,&source,pos,&member,NULL,NULL);assert(member && !g_strcmp0(owner,"Alpha"));g_free(scope);g_free(owner);
 g_free(mask);insight_index_free(index);tm_source_file_free(file);g_unlink(filename);g_free(path);
}
static void python_declarations_test(void) {
 const gchar *code=
  "value = 99\n"
  "def outer():\n"
  "    value = 1\n"
  "    def module():\n"
  "        global value\n"
  "        value = 3\n"
  "        return value # module\n"
  "    def captured():\n"
  "        nonlocal value\n"
  "        value = 4\n"
  "        return value # captured\n"
  "    def bridge():\n"
  "        global value\n"
  "        def child():\n"
  "            return value # inherited_global\n"
  "    def local():\n"
  "        value = 7\n"
  "        def child():\n"
  "            return value # closure\n"
  "    def forward():\n"
  "        return value # forward\n"
  "        value = 8\n"
  "    def invalid():\n"
  "        nonlocal missing\n"
  "        return missing # invalid\n"
  "    def misleading():\n"
  "        text = 'global value' # nonlocal value\n"
  "        return value # unaffected\n"
  "class Alpha:\n"
  "    value = 2\n"
  "    def method(self):\n"
  "        def captured():\n"
  "            nonlocal self\n"
  "            return self.value # receiver_nonlocal\n"
  "        def module():\n"
  "            global self\n"
  "            return self.value # receiver_global\n";
 gchar filename[]="python-declarations-XXXXXX";gint fd=g_mkstemp(filename);assert(fd>=0);g_close(fd,NULL);gchar *path=insight_canonicalize_filename(filename,NULL);
 TMSourceFile *file=tm_source_file_new(path,"Python");InsightIndex *index=insight_index_new();assert(insight_native_parse(index,file,path,code,strlen(code)));
 gchar *mask=insight_source_code_mask(code,strlen(code),INSIGHT_CODE_PYTHON,NULL);InsightNativeSource source={code,mask,strlen(code),NULL};source.python=insight_native_python_bindings_new(index,path,&source);
 const struct { const gchar *needle,*word,*expected; } cases[]={
  {"value # module","value",""},{"value # captured","value","outer"},
  {"value # inherited_global","value",""},{"value # closure","value","outer::local"},
  {"value # forward","value","outer::forward"},{"missing # invalid","missing",NULL},
  {"value # unaffected","value","outer"}
 };
 for(guint n=0;n<G_N_ELEMENTS(cases);n++) {
  gsize position=strstr(code,cases[n].needle)-code;gchar *scope=insight_native_python_scope(index,path,&source,position);
  gchar *binding=insight_native_python_binding_scope(index,path,scope,cases[n].word,&source);assert(!g_strcmp0(binding,cases[n].expected));
  if(binding) { const InsightSymbol *tags[16],*best=NULL;gint rank=-1;gsize count=insight_index_find(index,cases[n].word,1,tags,16);assert(count<=16);
   for(gsize i=0;i<count;i++) { gint candidate=insight_native_python_rank(index,tags[i],path,binding,1);if(candidate>rank) { best=tags[i];rank=candidate; } }
   assert(best);gchar *expected=g_strdup(cases[n].expected);for(gchar *p=expected;*p;p++) if(*p==':' && p[1]==':') { *p='.';memmove(p+1,p+2,strlen(p+2)+1); }assert(!strcmp(best->scope,expected));g_free(expected);
  }
  g_free(binding);g_free(scope);
 }
 for(guint n=0;n<2;n++) { const gchar *needle=n ? "self.value # receiver_global" : "self.value # receiver_nonlocal";gsize position=strstr(code,needle)-code+5;gchar *scope=insight_native_python_scope(index,path,&source,position);gboolean member=FALSE;gchar *owner=insight_native_python_owner(index,path,scope,100,&source,position,&member,NULL,NULL);assert(member && !g_strcmp0(owner,n ? NULL : "Alpha"));g_free(scope);g_free(owner); }
 insight_native_python_bindings_free(source.python);g_free(mask);
 const gchar *invalid[]={"nonlocal value\n", "global value\nnonlocal value\n", "global value,\n", "global value = 1\n"};
 for(guint n=0;n<G_N_ELEMENTS(invalid);n++) { const gchar *text=invalid[n];mask=insight_source_code_mask(text,strlen(text),INSIGHT_CODE_PYTHON,NULL);source=(InsightNativeSource){text,mask,strlen(text),NULL};assert(!insight_native_python_binding_scope(index,path,NULL,"value",&source));g_free(mask); }
 GString *many=g_string_new(NULL);for(guint n=0;n<65;n++) g_string_append(many,"global value\n");mask=insight_source_code_mask(many->str,many->len,INSIGHT_CODE_PYTHON,NULL);source=(InsightNativeSource){many->str,mask,many->len,NULL};assert(!insight_native_python_binding_scope(index,path,NULL,"value",&source));g_free(mask);g_string_free(many,TRUE);
 const gchar *continued="global value, \\" "\n" "sibling; global other\n";
 mask=insight_source_code_mask(continued,strlen(continued),INSIGHT_CODE_PYTHON,NULL);source=(InsightNativeSource){continued,mask,strlen(continued),NULL};gchar *binding=insight_native_python_binding_scope(index,path,NULL,"value",&source);assert(binding && !*binding);g_free(binding);g_free(mask);
 insight_index_free(index);tm_source_file_free(file);g_unlink(filename);g_free(path);
}
static void python_imports_test(void) {
 const gchar *code=
  "import models as mod\n"
  "from models import (Thing as Alias, work as task,)\n"
  "from .models import work as relative_task\n"
  "from absent import work as missing_task\n"
  "mod.work()\n"
  "task()\n"
  "relative_task()\n"
  "Alias.field\n"
  "missing_task()\n"
  "def nested():\n"
  "    from models import work as inner\n"
  "    return inner()\n"
  "def shadow(task):\n"
  "    return task()\n"
  "def generator():\n"
  "    yield from mod\n"
  "def chained():\n"
  "    raise Error() from cause\n"
  "def redirected():\n"
  "    global task\n"
  "    from other import work as task\n"
  "    return task() # redirected\n"
  "from models import work as conflict\n"
  "from other import work as conflict\n"
  "conflict()\n"
  "def rebound():\n"
  "    task = 7\n"
  "    return task() # rebound\n";
 gchar template[]="python-imports-XXXXXX";assert(g_mkdtemp(template));gchar *directory=insight_canonicalize_filename(template,NULL),*path=g_build_filename(directory,"client.py",NULL),*module=g_build_filename(directory,"models.py",NULL),*unrelated=g_build_filename(directory,"other.py",NULL);
 assert(g_file_set_contents(path,code,-1,NULL));assert(g_file_set_contents(module,"",0,NULL));assert(g_file_set_contents(unrelated,"",0,NULL));
 TMSourceFile *file=tm_source_file_new(path,"Python"),*target=tm_source_file_new(module,"Python"),*other=tm_source_file_new(unrelated,"Python");InsightIndex *index=insight_index_new();
 const gchar *definitions="class Thing:\n    field = 1\ndef work():\n    return 1\n";assert(insight_native_parse(index,target,module,definitions,strlen(definitions)));assert(insight_native_parse(index,other,unrelated,definitions,strlen(definitions)));assert(insight_native_parse(index,file,path,code,strlen(code)));
 gchar *mask=insight_source_code_mask(code,strlen(code),INSIGHT_CODE_PYTHON,NULL);InsightNativeSource source={code,mask,strlen(code),NULL};source.python=insight_native_python_bindings_new(index,path,&source);
 const struct { const gchar *needle,*word,*name;gboolean imported; } cases[]={
  {"mod.work()","work","work",TRUE},{"task()","task","work",TRUE},
  {"relative_task()","relative_task","work",TRUE},{"Alias.field","field","field",TRUE},
  {"missing_task()","missing_task",NULL,TRUE},{"return inner()","inner","work",TRUE},
  {"return task()","task",NULL,FALSE},{"conflict()","conflict",NULL,TRUE},
  {"task() # rebound","task",NULL,FALSE}
 };
 for(guint n=0;n<G_N_ELEMENTS(cases);n++) {
  const gchar *needle=strstr(code,cases[n].needle);assert(needle);const gchar *word=strstr(needle,cases[n].word);assert(word);gsize position=word-code;
  gchar *scope=insight_native_python_scope(index,path,&source,position);const InsightSymbol *hits[8];gboolean imported=FALSE;
  gsize count=insight_native_python_import_query(index,path,scope,&source,position,cases[n].word,NULL,NULL,hits,8,&imported);
  assert(imported==cases[n].imported);assert(count==(cases[n].name ? 1 : 0));if(count) assert(!strcmp(hits[0]->path,module) && !strcmp(hits[0]->name,cases[n].name));g_free(scope);
 }
 { gsize position=strstr(code,"task() # redirected")-code;gchar *scope=insight_native_python_scope(index,path,&source,position);const InsightSymbol *hit;gboolean imported=FALSE;assert(insight_native_python_import_query(index,path,scope,&source,position,"task",NULL,NULL,&hit,1,&imported)==1 && imported && !strcmp(hit->path,unrelated));g_free(scope); }
 /* A second indexed module with the same import path makes the target unknown. */
 gchar *duplicate=g_build_filename(directory,"elsewhere","models.py",NULL);InsightSymbol duplicated={"work",duplicate,"","f",1,"()","",""};assert(insight_index_update(index,duplicate,&duplicated,1));
 insight_native_python_bindings_free(source.python);source.python=insight_native_python_bindings_new(index,path,&source);
 const InsightSymbol *hit;gboolean imported=FALSE;gsize position=strstr(code,"task()")-code;assert(!insight_native_python_import_query(index,path,NULL,&source,position,"task",NULL,NULL,&hit,1,&imported) && imported);
 /* Explicit relative imports remain tied to their own package directory. */
 position=strstr(code,"relative_task()")-code;assert(insight_native_python_import_query(index,path,NULL,&source,position,"relative_task",NULL,NULL,&hit,1,&imported)==1 && imported && !strcmp(hit->path,module));
 g_free(duplicate);insight_native_python_bindings_free(source.python);g_free(mask);insight_index_free(index);tm_source_file_free(file);tm_source_file_free(target);tm_source_file_free(other);g_unlink(path);g_unlink(module);g_unlink(unrelated);g_rmdir(directory);g_free(path);g_free(module);g_free(unrelated);g_free(directory);
}
static void python_instance_fields_test(void) {
 const gchar *code="class Alpha:\n    def __init__(self):\n        self.field = 1\n        self.typed: int = 2\n        self.callback = lambda: 1\n        self.chain.ignored = 3\n    def method(self):\n        return self.field\n    @classmethod\n    def setup(cls):\n        cls.shared = 4\nclass Beta:\n    def __init__(self):\n        self.field = 2\n    def method(self):\n        return self.field\ndef fake(self):\n    self.unowned = 1\nclass Odd:\n    def method(other, self):\n        self.not_first = 1\n        other.unconventional = 2\nclass Static:\n    field = 9\n    @staticmethod\n    def method(self):\n        self.not_owned = 3\n        return self.field\n";
 gchar filename[]="python-fields-XXXXXX";gint fd=g_mkstemp(filename);assert(fd>=0);g_close(fd,NULL);gchar *path=insight_canonicalize_filename(filename,NULL);TMSourceFile *file=tm_source_file_new(path,"Python");InsightIndex *index=insight_index_new();assert(insight_native_parse(index,file,path,code,strlen(code)));
 const InsightSymbol *tags[8];assert(insight_index_find(index,"field",1,tags,8)==3);assert(!strcmp(tags[0]->kind,"v") && !strcmp(tags[1]->kind,"v") && !strcmp(tags[2]->kind,"v"));
 assert(insight_index_find(index,"typed",1,tags,8)==1 && !strcmp(tags[0]->scope,"Alpha") && !strcmp(tags[0]->type,"int"));
 assert(insight_index_find(index,"callback",1,tags,8)==1 && !strcmp(tags[0]->scope,"Alpha") && !strcmp(tags[0]->kind,"v"));
 assert(insight_index_find(index,"shared",1,tags,8)==1 && !strcmp(tags[0]->scope,"Alpha"));
 assert(!insight_index_find(index,"ignored",1,tags,8));assert(!insight_index_find(index,"unowned",1,tags,8));assert(!insight_index_find(index,"not_first",1,tags,8));assert(insight_index_find(index,"unconventional",1,tags,8)==1 && !strcmp(tags[0]->scope,"Odd"));assert(!insight_index_find(index,"not_owned",1,tags,8));
 gchar *mask=insight_source_code_mask(code,strlen(code),INSIGHT_CODE_PYTHON,NULL);InsightNativeSource source={code,mask,strlen(code),NULL};
 const gchar *probe=code;for(guint n=0;n<2;n++) { probe=strstr(probe,"return self.field");assert(probe);gsize position=probe-code+12;gchar *scope=insight_native_python_scope(index,path,&source,position);gboolean member=FALSE;gchar *owner=insight_native_python_owner(index,path,scope,100,&source,position,&member,NULL,NULL);assert(member && !g_strcmp0(owner,n ? "Beta" : "Alpha"));assert(insight_member_query(index,owner,"field",path,NULL,NULL,tags,8,NULL,NULL)==1 && tags[0]->line==(n ? 14 : 3));g_free(owner);g_free(scope);probe++; }
 gsize position=strstr(strstr(code,"class Static"),"self.field")-code+5;gchar *scope=insight_native_python_scope(index,path,&source,position);gboolean member=FALSE;gchar *owner=insight_native_python_owner(index,path,scope,100,&source,position,&member,NULL,NULL);assert(member && !owner);g_free(scope);
 g_free(mask);insight_index_free(index);tm_source_file_free(file);g_unlink(filename);g_free(path);
}
static void python_constructor_test(void) {
 const gchar *code="class Alpha:\n    field = 1\nclass Beta:\n    field = 2\nobj = Alpha()\nobj.field # module\ndef positive():\n    local = Alpha(\n        1,\n    )\n    return local.field # local\ndef shadow(Alpha):\n    hidden = Alpha()\n    return hidden.field # shadow\ndef factory():\n    return Alpha()\nmade = factory()\nmade.field # factory\nrebound = Alpha()\nrebound = Beta()\nrebound.field # rebound\ncompound = Alpha() or Beta()\ncompound.field # compound\ndef parameter(param):\n    param = Alpha()\n    return param.field # parameter\nfrom another import Alpha as Alias\naliased = Alias()\naliased.field # imported\nclass Odd:\n    pass\nnot_call = Alpha\nnot_call.field # not_call\n";
 gchar filename[]="python-constructors-XXXXXX";gint fd=g_mkstemp(filename);assert(fd>=0);g_close(fd,NULL);gchar *path=insight_canonicalize_filename(filename,NULL);TMSourceFile *file=tm_source_file_new(path,"Python");InsightIndex *index=insight_index_new();assert(insight_native_parse(index,file,path,code,strlen(code)));
 gchar *mask=insight_source_code_mask(code,strlen(code),INSIGHT_CODE_PYTHON,NULL);InsightNativeSource source={code,mask,strlen(code),NULL};source.python=insight_native_python_bindings_new(index,path,&source);
 const gchar *cases[]={"obj.field # module","local.field # local","hidden.field # shadow","made.field # factory","rebound.field # rebound","compound.field # compound","param.field # parameter","aliased.field # imported","not_call.field # not_call"};
 for(guint n=0;n<G_N_ELEMENTS(cases);n++) { const gchar *needle=strstr(code,cases[n]);assert(needle);gsize position=strchr(needle,'.')-code+1;gchar *scope=insight_native_python_scope(index,path,&source,position);gboolean member=FALSE;gchar *owner=insight_native_python_owner(index,path,scope,100,&source,position,&member,NULL,NULL);assert(member && !g_strcmp0(owner,n<2 ? "Alpha" : NULL));g_free(scope);g_free(owner);
  /* Repeating a query checks the per-snapshot constructor cache as well. */
  scope=insight_native_python_scope(index,path,&source,position);owner=insight_native_python_owner(index,path,scope,100,&source,position,&member,NULL,NULL);assert(member && !g_strcmp0(owner,n<2 ? "Alpha" : NULL));g_free(scope);g_free(owner);
 }
 insight_native_python_bindings_free(source.python);g_free(mask);insight_index_free(index);tm_source_file_free(file);g_unlink(filename);g_free(path);
}
int main(void) {
 assert(insight_native_language_compatible(TM_PARSER_C,TM_PARSER_CPP));assert(insight_native_language_compatible(TM_PARSER_CPP,TM_PARSER_ASM));assert(!insight_native_language_compatible(TM_PARSER_C,TM_PARSER_VHDL));assert(!insight_native_language_compatible(TM_PARSER_CPP,TM_PARSER_SH));assert(!insight_native_language_compatible(TM_PARSER_NONE,TM_PARSER_NONE));assert(insight_native_language_compatible(TM_PARSER_PYTHON,TM_PARSER_PYTHON));
 { InsightIndex *display=insight_index_new(),*navigation=insight_index_new();
 TMTag owner={.name="Packet",.line=1,.kind_letter='s',.type=tm_tag_struct_t},field={.name="field",.scope="Packet",.line=2,.kind_letter='m',.type=tm_tag_member_t},parameter={.name="parameter",.scope="run",.line=4,.kind_letter='z',.type=tm_tag_local_var_t},local_tag={.name="local",.scope="run",.line=5,.kind_letter='l',.type=tm_tag_local_var_t},internal={.name="parser_internal",.line=6,.kind_letter='Z',.type=tm_tag_undef_t};
 GPtrArray *declarations=g_ptr_array_new();g_ptr_array_add(declarations,&owner);g_ptr_array_add(declarations,&field);g_ptr_array_add(declarations,&parameter);g_ptr_array_add(declarations,&local_tag);g_ptr_array_add(declarations,&internal);TMSourceFile native={.tags_array=declarations,.lang=TM_PARSER_CPP};
 assert(insight_native_import(navigation,&native,"/display.cpp"));assert(insight_native_outline_import(display,&native,"/display.cpp"));assert(insight_index_count(navigation)==5);assert(insight_index_count(display)==3);const InsightSymbol *declaration=NULL;assert(insight_index_find(display,"field",TRUE,&declaration,1)==1);assert(g_str_has_prefix(declaration->kind,"@decl:"));assert(!strcmp(declaration->scope,"Packet"));assert(insight_index_find(navigation,"parameter",TRUE,&declaration,1)==1);assert(insight_index_find(display,"parameter",TRUE,&declaration,1)==0);g_ptr_array_unref(declarations);insight_index_free(display);insight_index_free(navigation); }
 InsightIndex *index=insight_index_new(); assert(index);
 char name[]="foo",args[]="(int value)"; TMTag function={.name=name,.scope="Scope",.line=7,.kind_letter='f',.arglist=args,.var_type="int",.inheritance="Base"};
 TMTag invalid={.name="\xff",.line=3,.kind_letter='v'};
 GPtrArray *tags=g_ptr_array_new(); g_ptr_array_add(tags,&function); g_ptr_array_add(tags,&invalid);
 TMSourceFile source={.tags_array=tags};
 assert(insight_native_import(index,&source,"/project/a.cpp")); name[0]='X'; args[1]='X';
 const InsightSymbol *found[2]; assert(insight_index_find(index,"foo",1,found,2)==1);
 assert(found[0]->line==7 && !strcmp(found[0]->scope,"Scope"));
 assert(!strcmp(found[0]->signature,"(int value)") && !strcmp(found[0]->type,"int") && !strcmp(found[0]->inheritance,"Base"));
 assert(insight_native_definition_rank(found[0],"/project/a.cpp")==12);
 assert(insight_native_definition_rank(found[0],"/project/b.cpp")==8);
 InsightSymbol prototype={"foo","/project/a.cpp","Scope","p",1,NULL,NULL,NULL};
 assert(insight_native_definition_rank(&prototype,"/project/a.cpp")<insight_native_definition_rank(found[0],"/project/b.cpp"));
 InsightSymbol local={"column","/project/a.cpp","current_function","l",223,"","vString *",""};
 InsightSymbol foreign={"column","/project/a.cpp","other_function","z",121,"","vString *",""};
 assert(insight_native_definition_rank_at(&local,"/project/a.cpp","current_function",225)>12);
 assert(insight_native_definition_rank_at(&foreign,"/project/a.cpp","current_function",225)<0);
 assert(insight_native_definition_rank_at(&local,"/project/b.cpp","current_function",225)<0);
 assert(insight_native_definition_rank_at(&local,"/project/a.cpp","current_function",200)<0);
 assert(insight_native_definition_rank_at(&local,"/project/a.cpp",NULL,225)<0);
 InsightSymbol tparam={"T","/project/a.cpp","Box","Z",2,"","class",""};
 assert(insight_native_definition_rank_at(&tparam,"/project/a.cpp","Box::method",4)>12);assert(insight_native_definition_rank_at(&tparam,"/project/a.cpp","Boxed::method",4)<0);assert(insight_native_definition_rank_at(&tparam,"/project/b.cpp","Box::method",4)<0);assert(insight_native_definition_rank_at(&tparam,"/project/a.cpp","Box::method",1)<0);
 InsightSymbol assembly_label={"entry","/project/native.S","","l",1,"","",""};assert(insight_native_definition_rank_at(&assembly_label,"/project/main.cpp",NULL,1)>=0);
 assert(!insight_native_import(index,&source,"\xff")); assert(insight_index_count(index)==1);
 GPtrArray huge={.pdata=NULL,.len=250001}; source.tags_array=&huge;
 assert(!insight_native_import(index,&source,"/project/a.cpp")); assert(insight_index_count(index)==1);
 source.tags_array=tags; g_ptr_array_set_size(tags,0);
 assert(insight_native_import(index,&source,"/project/a.cpp") && insight_index_count(index)==0);
 assert(insight_native_import(index,NULL,"/project/a.cpp"));
 g_ptr_array_free(tags,TRUE); insight_index_free(index);
 tm_get_workspace();python_navigation_test();python_declarations_test();python_imports_test();python_instance_fields_test();python_constructor_test();
 const char *code="class Base {};\nclass Widget : public Base {\npublic: int run(int value) { return value; }\n};\nint parsed_function(int value) { return value; }\n";
 char filename[]="native-parser-test-XXXXXX"; gint descriptor=g_mkstemp(filename); assert(descriptor>=0); g_close(descriptor,NULL);
 char *absolute=insight_canonicalize_filename(filename,NULL); TMSourceFile *parsed=tm_source_file_new(absolute,"C++"); assert(parsed && parsed->lang>=0);
 index=insight_index_new();assert(insight_native_parse(index,parsed,absolute,code,strlen(code)));
 assert(insight_index_find(index,"parsed_function",1,found,2)==1);assert(strstr(found[0]->signature,"value") && strstr(found[0]->type,"int"));
 assert(insight_index_find(index,"Widget",1,found,2)==1 && strstr(found[0]->inheritance,"Base"));
 const char *scope_code="void unrelated(int column) { (void)column; }\nvoid current(void) {\n int column = 1;\n (void)column;\n}\n";
 assert(insight_native_parse(index,parsed,absolute,scope_code,strlen(scope_code)));
 assert(insight_index_find(index,"column",1,found,2)==2);
 gchar *current_scope=insight_native_function_scope(index,absolute,4); assert(current_scope && !strcmp(current_scope,"current"));
 guint eligible=0; for(guint n=0;n<2;n++) if(insight_native_definition_rank_at(found[n],absolute,current_scope,4)>=0) { eligible++; assert(found[n]->line==3); assert(!strcmp(found[n]->kind,"l")); }
 assert(eligible==1); g_free(current_scope);
 const char *member_code="typedef struct sCell Cell;\nstruct sCell { void *data; };\nstruct Other { void *data; };\nvoid use(Cell *sp, void *data) { (void)sp->data; }\n";
 assert(insight_native_parse(index,parsed,absolute,member_code,strlen(member_code)));
 gboolean is_member=FALSE; gchar *owner=insight_native_member_owner(index,absolute,"use",4,member_code,(gsize)(strstr(member_code,"sp->data")-member_code)+6,&is_member);
 assert(is_member && owner && !strcmp(owner,"sCell"));
 const InsightSymbol *members[16]; size_t member_count=insight_index_find(index,"data",1,members,16); assert(member_count>=3); eligible=0;
 for(size_t n=0;n<member_count && n<16;n++) if(insight_native_member_matches(members[n],owner)) { eligible++; assert(members[n]->line==2); assert(!strcmp(members[n]->kind,"m")); }
 assert(eligible==1); g_free(owner);
 owner=insight_native_member_owner(index,absolute,"use",4,"unknown->data",12,&is_member); assert(is_member && !owner);
 owner=insight_native_member_owner(index,absolute,"use",4,"data",3,&is_member); assert(!is_member && !owner);
 const char *qualified_code="namespace std { int min(int a, int b) { return a; } }\nnamespace other { int min(int a, int b) { return b; } }\nvoid caller(int min) { (void)std::min(1, 2); }\n";
 assert(insight_native_parse(index,parsed,absolute,qualified_code,strlen(qualified_code)));
 owner=insight_native_member_owner(index,absolute,"caller",3,qualified_code,(gsize)(strstr(qualified_code,"std::min")-qualified_code)+7,&is_member);
 assert(is_member && owner && !strcmp(owner,"std")); member_count=insight_index_find(index,"min",1,members,16); eligible=0;
 for(size_t n=0;n<member_count && n<16;n++) if(insight_native_member_matches(members[n],owner)) { eligible++; assert(members[n]->line==1); assert(!strcmp(members[n]->kind,"f")); }
 assert(eligible==1); g_free(owner);
 owner=insight_native_member_owner(index,absolute,"caller",3,"outer::inner::min",16,&is_member); assert(is_member && !strcmp(owner,"outer::inner")); g_free(owner);
 owner=insight_native_member_owner(index,absolute,"caller",3,"::min",5,&is_member); assert(is_member && owner && !*owner); g_free(owner);
 const char *aliases_code="namespace A {\nstruct Cell { int value; };\nusing First = Cell;\ntypedef First Second;\nSecond *global_obj;\nvoid use(Second *p) { (void)p->value; }\nstruct Box { int field; void method() { (void)this->field; } };\n}\nnamespace B {\nstruct Cell { int value; };\nusing First = Cell;\nFirst *global_obj;\nvoid use(First *p) { (void)p->value; }\n}\ntemplate<typename T> struct Holder { T item; };\nusing IntHolder = Holder<int>;\nvoid take(IntHolder *p) { (void)p->item; }\n";
 assert(insight_native_parse(index,parsed,absolute,aliases_code,strlen(aliases_code)));
 owner_is(index,absolute,"A::use","p->value","A::Cell");owner_is(index,absolute,"B::use","p->value","B::Cell");
 owner_is(index,absolute,"A::use","global_obj->value","A::Cell");owner_is(index,absolute,"A::use","B :: global_obj->value","B::Cell");
 owner_is(index,absolute,"A::use","A :: Second :: value","A::Cell");owner_is(index,absolute,"A::Box::method","this->field","A::Box");owner_is(index,absolute,"take","p->item","Holder");
 owner_is(index,absolute,"take","unresolved().field",NULL);owner_is(index,absolute,"take","object.member->value",NULL);
 const gchar *inherited_types="struct Own { long seal; };\nnamespace Pick { struct Nested { long seal; }; }\nnamespace Pick { int marker; }\n::Pick::Nested *global_pick;\nstruct ForeignHolder { ::Pick::Nested cell; };\nForeignHolder holder;\nvoid statements() { ::Pick::Nested local_pick; ::Pick::Nested *local_pointer; ::Pick::marker = 1; }\nnamespace InheritedTypes {\nstruct Base { struct Item { int seal; }; using Own = Item; struct Pick { using Nested = Item; }; };\nusing BaseAlias = Base;\nstruct Derived : BaseAlias {\n void method(Own *r) {}\n void qualified(Pick::Nested *s) {}\n};\nusing Alias = Derived;\nAlias::Own *make();\nvoid use(Derived::Item *p, Alias::Own *q) {}\nstruct Other { struct Item { int seal; }; };\nstruct Clash : Base, Other {};\nvoid bad(Clash::Item *r) {}\n}\n";
 assert(insight_native_parse(index,parsed,absolute,inherited_types,strlen(inherited_types)));assert(insight_index_find(index,"marker",1,NULL,0)==1);
 owner_is(index,absolute,"InheritedTypes::use","p->seal","InheritedTypes::Base::Item");owner_is(index,absolute,"InheritedTypes::use","q->seal","InheritedTypes::Base::Item");owner_is(index,absolute,"InheritedTypes::use","make()->seal","InheritedTypes::Base::Item");owner_is(index,absolute,"InheritedTypes::bad","r->seal",NULL);owner_is(index,absolute,"InheritedTypes::Derived::method","r->seal","InheritedTypes::Base::Item");owner_is(index,absolute,"InheritedTypes::Derived::qualified","s->seal","InheritedTypes::Base::Item");owner_is(index,absolute,"InheritedTypes::Derived::qualified","global_pick->seal","Pick::Nested");owner_is(index,absolute,"statements","local_pick.seal","Pick::Nested");owner_is(index,absolute,"statements","local_pointer->seal","Pick::Nested");owner_is(index,absolute,"statements","holder.cell.seal","Pick::Nested");
 const gchar *same_line="struct Alpha { int field; }; struct Beta { int field; };\nint left(Alpha *p) { return p->field; } int right(Beta *p) { return p->field; }\n";
 assert(insight_native_parse(index,parsed,absolute,same_line,strlen(same_line)));InsightNativeSource scope_source={same_line,NULL,strlen(same_line),NULL};InsightNativeScopes *scopes=insight_native_scopes_new(index,absolute,&scope_source);assert(scopes);
 const gchar *scope_refs[]={strstr(same_line,"p->field"),g_strrstr(same_line,"p->field")},*scope_names[]={"left","right"},*scope_owners[]={"Alpha","Beta"};
 for(guint si=0;si<2;si++) { gchar *actual_scope=insight_native_scopes_at(scopes,2,scope_refs[si]-same_line+3,NULL);assert(!g_strcmp0(actual_scope,scope_names[si]));owner_is(index,absolute,actual_scope,"p->field",scope_owners[si]);g_free(actual_scope); }
 assert(!insight_native_scopes_at(scopes,2,strlen(same_line)+1,NULL));insight_native_scopes_free(scopes);
 scope_source.length-=2;scopes=insight_native_scopes_new(index,absolute,&scope_source);assert(scopes);gboolean unknown_scope=FALSE;assert(!insight_native_scopes_at(scopes,2,scope_refs[0]-same_line+3,&unknown_scope));assert(unknown_scope);insight_native_scopes_free(scopes);
 const gchar *homonyms="struct Alpha { int field; }; struct Beta { int field; };\nstruct One { int same(Alpha *p) { return p->field; } }; struct Two { int same(Beta *q) { return q->field; } };\n";
 assert(insight_native_parse(index,parsed,absolute,homonyms,strlen(homonyms)));scope_source=(InsightNativeSource){homonyms,NULL,strlen(homonyms)};scopes=insight_native_scopes_new(index,absolute,&scope_source);assert(scopes);unknown_scope=FALSE;assert(!insight_native_scopes_at(scopes,2,strstr(homonyms,"q->field")-homonyms+3,&unknown_scope));assert(unknown_scope);insight_native_scopes_free(scopes);
 const gchar *overloaded="struct Alpha { int field; }; struct Beta { int field; };\nint same(Alpha *p) { return p->field; } int same(Beta *q) { return q->field; }\n";
 assert(insight_native_parse(index,parsed,absolute,overloaded,strlen(overloaded)));scope_source=(InsightNativeSource){overloaded,NULL,strlen(overloaded)};scopes=insight_native_scopes_new(index,absolute,&scope_source);assert(scopes);unknown_scope=FALSE;assert(!insight_native_scopes_at(scopes,2,strstr(overloaded,"q->field")-overloaded+3,&unknown_scope));assert(unknown_scope);insight_native_scopes_free(scopes);
 const gchar *dependent_types="struct T { int field; };\nT *ordinary;\ntemplate<class T> struct Box { T *item; void method(T *p) {} };\ntemplate<class T> void dependent(T *p) {}\nvoid nondependent(T *p) {}\n";
 assert(insight_native_parse(index,parsed,absolute,dependent_types,strlen(dependent_types)));
 owner_is(index,absolute,"Box::method","p->field",NULL);owner_is(index,absolute,"dependent","p->field",NULL);owner_is(index,absolute,"nondependent","p->field","T");owner_is(index,absolute,NULL,"ordinary->field","T");
 const gchar *dependent_alias="struct T { int field; };\ntemplate<class T> using Alias = T;\nAlias<int> *aliased;\ntemplate<class T> using Concrete = ::T;\nConcrete<int> *concrete_alias;\nusing Ordinary = T;\nOrdinary *ordinary_alias;\n";
 assert(insight_native_parse(index,parsed,absolute,dependent_alias,strlen(dependent_alias)));owner_is(index,absolute,NULL,"aliased->field",NULL);owner_is(index,absolute,NULL,"concrete_alias->field","T");owner_is(index,absolute,NULL,"ordinary_alias->field","T");
 const gchar *dependent_returns="struct T { int field; };\ntemplate<class T> T *dependent_result(T *p);\ntemplate<class T> ::T *global_result(T *p);\nT *ordinary_result(int T);\n";
 assert(insight_native_parse(index,parsed,absolute,dependent_returns,strlen(dependent_returns)));owner_is(index,absolute,NULL,"dependent_result(0)->field",NULL);owner_is(index,absolute,NULL,"global_result(0)->field","T");owner_is(index,absolute,NULL,"ordinary_result(0)->field","T");
 const char *chain_code="namespace Chain {\nstruct Cell { int value; };\nstruct Other { int value; };\nusing Result = Cell;\nstruct Base { Cell *child; Cell *get(); };\nstruct Derived : Base { using Result = Other; Result *declared(); static Cell *shared; Cell *make(); Cell *make(int); static Cell *create(); Other *mixed(int); Cell *mixed(const char*); void method() {} };\nusing Alias = Derived;\nDerived *global;\nCell *factory(); Cell *factory(int);\nusing CellAlias = Cell; CellAlias *alias_factory();\nDerived *make_derived(); Other *get(); Other *fake_call(); Cell *shadow();\nvoid use(Derived *p, int shadow) {}\n}\nnamespace ChainNS = Chain;\nnamespace ChainNS2 = ChainNS;\nChainNS2::Derived *ns_global;\nvoid ns_use(ChainNS2::Alias *p) {}\nnamespace AliasOuter { namespace Inner = ::Chain; Inner::Derived *obj; void use() {} }\n";
 assert(insight_native_parse(index,parsed,absolute,chain_code,strlen(chain_code)));
 owner_is(index,absolute,"AliasOuter::use","obj->child->value","Chain::Cell");
 owner_is(index,absolute,"ns_use","ns_global->child->value","Chain::Cell");
 owner_is(index,absolute,"ns_use","p->get()->value","Chain::Cell");
 owner_is(index,absolute,"ns_use","ChainNS2::factory()->value","Chain::Cell");
 owner_is(index,absolute,"ns_use","ChainNS2::Alias::create()->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p->child->value","Chain::Cell");
 owner_is(index,absolute,"Chain::Derived::method","this->child->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","Chain::global->child->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","Chain::Alias::shared->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p->child[0].value",NULL);
 owner_is(index,absolute,"Chain::use","p->method()->value",NULL);
 owner_is(index,absolute,"Chain::use","factory()->value","Chain::Cell");
 owner=insight_native_member_owner_calls_filtered(index,absolute,"Chain::use",100000,"factory()->value",16,&is_member,FALSE,NULL,NULL);assert(is_member && !owner);owner=insight_native_member_owner_calls_filtered(index,absolute,"Chain::use",100000,"p->child->value",15,&is_member,FALSE,NULL,NULL);assert(is_member && owner && !strcmp(owner,"Chain::Cell"));g_free(owner);
 owner_is(index,absolute,"Chain::use","Chain::factory(1)->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","alias_factory(\"(\")->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","factory(/* ) ( */)->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p /* obj */ -> /* method */ get /* args */ () /* result */ ->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p-> // method\n get()->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","Chain /* namespace */ :: Alias :: create()->value","Chain::Cell");
 const gchar *noncode="\"factory()->value\"";owner=insight_native_member_owner(index,absolute,"Chain::use",100000,noncode,strlen(noncode)-1,&is_member);assert(is_member && !owner);noncode="/* value */";owner=insight_native_member_owner(index,absolute,"Chain::use",100000,noncode,8,&is_member);assert(is_member && !owner);

 owner_is(index,absolute,"Chain::use","make_derived()->child->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p->get()->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p->declared()->value","Chain::Other");
 owner_is(index,absolute,"Chain::use","p->make(1)->value","Chain::Cell");
 owner_is(index,absolute,"Chain::Derived::method","this->get()->value","Chain::Cell");
 owner_is(index,absolute,"Chain::Derived::method","get()->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","get()->value","Chain::Other");
 owner_is(index,absolute,"Chain::use","Chain::Alias::create()->value","Chain::Cell");
 owner_is(index,absolute,"Chain::use","p->mixed(1)->value",NULL);
 owner_is(index,absolute,"Chain::use","shadow()->value",NULL);
 owner_is(index,absolute,"Chain::use","factory(\"broken)->value",NULL);
 owner_is(index,absolute,"Chain::use","factory([)])->value",NULL);
 owner_is(index,absolute,"Chain::use","(*factory)()->value",NULL);
 owner_is(index,absolute,"Chain::use","factory<int>()->value",NULL);
 InsightSymbol macro[]={ {"make",NULL,"","d",1,"(x)","",""},{"factory",NULL,"","d",2,"()","",""} };assert(insight_index_update(index,"/macros.h",macro,G_N_ELEMENTS(macro)));owner_is(index,absolute,"Chain::use","p->make(1)->value",NULL);owner_is(index,absolute,"Chain::use","factory()->value",NULL);assert(insight_index_update(index,"/macros.h",NULL,0));
 GString *long_call=g_string_new("factory(");for(guint i=0;i<5000;i++) g_string_append_c(long_call,' ');g_string_append(long_call,")->value");owner_is(index,absolute,"Chain::use",long_call->str,NULL);g_string_assign(long_call,"factory(");for(guint i=0;i<300;i++) g_string_append_c(long_call,'(');g_string_append_c(long_call,'0');for(guint i=0;i<300;i++) g_string_append_c(long_call,')');g_string_append(long_call,")->value");owner_is(index,absolute,"Chain::use",long_call->str,NULL);g_string_assign(long_call,"factory(/* ");for(guint i=0;i<5000;i++) g_string_append_c(long_call,' ');g_string_append(long_call," fake_call( */)->value");owner_is(index,absolute,"Chain::use",long_call->str,NULL);g_string_free(long_call,TRUE);
 const InsightSymbol *member_hits[4];assert(insight_member_query(index,"Chain::Derived","child",absolute,NULL,NULL,member_hits,4,NULL,NULL)==1);assert(!strcmp(member_hits[0]->scope,"Chain::Base"));
 InsightIndex *crowded=insight_index_new();InsightSymbol current_types[]={
  {"Cell",NULL,"N","s",1,"","",""},{"p",NULL,"N::use","z",10,"","Cell *",""}
 };assert(insight_index_update(crowded,"/z-current.cpp",current_types,G_N_ELEMENTS(current_types)));
 InsightSymbol noise[600];gchar *noise_scopes[600];for(guint i=0;i<600;i++) { noise_scopes[i]=g_strdup_printf("noise_%u",i);noise[i]=(InsightSymbol){"p",NULL,noise_scopes[i],"z",1,"","Other *",""}; }
 assert(insight_index_update(crowded,"/a-noise.cpp",noise,G_N_ELEMENTS(noise)));for(guint i=0;i<600;i++) g_free(noise_scopes[i]);
 owner_is(crowded,"/z-current.cpp","N::use","p->value","N::Cell");insight_index_free(crowded);
 InsightIndex *mixed=insight_index_new();InsightSymbol c_type={"Cell",NULL,"","s",1,"","",""},py_type={"Cell",NULL,"","c",1,"","",""};
 InsightSymbol main_aliases[]={{"Alias",NULL,"","t",1,"","Cell",""},{"p",NULL,"use","z",2,"","Alias *",""},{"factory",NULL,"","p",3,"()","Alias *",""}};
 assert(insight_index_update(mixed,"/types.h",&c_type,1));assert(insight_index_update(mixed,"/types.py",&py_type,1));assert(insight_index_update(mixed,"/main.cpp",main_aliases,3));
 owner_is(mixed,"/main.cpp","use","p->value",NULL);owner=insight_native_member_owner_filtered(mixed,"/main.cpp","use",10,"p->value",8,&is_member,cpp_only,NULL);assert(is_member && owner && !strcmp(owner,"Cell"));g_free(owner);owner_is(mixed,"/main.cpp","use","factory()->value",NULL);owner=insight_native_member_owner_filtered(mixed,"/main.cpp","use",10,"factory()->value",16,&is_member,cpp_only,NULL);assert(is_member && owner && !strcmp(owner,"Cell"));g_free(owner);insight_index_free(mixed);
 size_t before=insight_index_count(index);assert(!insight_native_parse(index,parsed,absolute,"a\0b",3));assert(insight_index_count(index)==before);
 assert(insight_native_parse(index,parsed,absolute,"",0));assert(insight_index_count(index)==0);
 /* Publication transfers worker tags and rewrites owner pointers. A pinned
  * old tag remains valid even after its source's array is replaced. */
 const char *before_text="int before_publication(void) { return 1; }\n"; assert(insight_native_parse(index,parsed,absolute,before_text,strlen(before_text))); tm_get_workspace(); tm_workspace_add_source_file_noupdate(parsed); assert(parsed->tags_array->len==1); TMTag *retained=tm_tag_ref(g_ptr_array_index(parsed->tags_array,0));
 TMSourceFile *prepared=tm_source_file_new(absolute,"C++"); const char *after_text="int after_publication(void) { return 2; }\n"; tm_source_file_parse(prepared,(guchar *)after_text,strlen(after_text),TRUE); tm_workspace_prepare_source_file_tags(prepared); tm_workspace_publish_source_file_tags(parsed,prepared);
 assert(prepared->tags_array->len==0 && parsed->tags_array->len==1); TMTag *published=g_ptr_array_index(parsed->tags_array,0); assert(published->file==parsed && !strcmp(published->name,"after_publication")); assert(!strcmp(retained->name,"before_publication")); assert(tm_get_workspace()->tags_array->len==1); assert(g_ptr_array_index(tm_get_workspace()->tags_array,0)==published); tm_tag_unref(retained); tm_source_file_free(prepared); tm_workspace_remove_source_file(parsed);
 /* Ctags' global parser state must be serialized across simultaneous jobs.
  * Readers retain a snapshot after its original owner releases it. */
 GMutex mutex; GCond ready; g_mutex_init(&mutex); g_cond_init(&ready); guint waiting=0; gboolean start=FALSE;
 InsightIndex *shared=insight_index_new(); InsightSymbol immutable={"immutable_symbol",NULL,NULL,"f",1,NULL,NULL,NULL}; assert(insight_index_update(shared,"/immutable.c",&immutable,1));
 ParserThread jobs[4]; GThread *threads[4];
 for(guint n=0;n<4;n++) { jobs[n]=(ParserThread){tm_source_file_new(absolute,"C++"),absolute,insight_index_ref(shared),&mutex,&ready,&waiting,&start}; assert(jobs[n].source); threads[n]=g_thread_new("parser-regression",parse_in_worker,&jobs[n]); }
 insight_index_free(shared); g_mutex_lock(&mutex); while(waiting<4) g_cond_wait(&ready,&mutex); start=TRUE; g_cond_broadcast(&ready); g_mutex_unlock(&mutex);
 for(guint n=0;n<4;n++) { g_thread_join(threads[n]); tm_source_file_free(jobs[n].source); } g_cond_clear(&ready); g_mutex_clear(&mutex);
 tm_source_file_free(parsed);insight_index_free(index);tm_workspace_free();g_unlink(filename);g_free(absolute);
 puts("native index: all checks passed"); return 0;
}
