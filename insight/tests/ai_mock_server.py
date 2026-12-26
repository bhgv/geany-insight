#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Serves deterministic replies for native console, editor and project AI tests.
# RU: Отдаёт предсказуемые ответы для проверок ИИ консоли, редактора и проекта.
import base64
import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
class Handler(BaseHTTPRequestHandler):
    def log_message(self,*args):pass
    # EN: Write fixture JSON with status to the client of self.
    # RU: Отправляет клиенту self тестовый JSON value со статусом status.
    def send_json(self, value, status=200):
        self.send_response(status)
        self.send_header('Content-Type', 'application/json')
        self.end_headers()
        try:
            self.wfile.write(json.dumps(value).encode())
        except (BrokenPipeError, ConnectionResetError):
            pass

    # EN: Serve deterministic discovery, auth and redirect cases on self.
    # RU: Возвращает список моделей или заданную ошибку авторизации и перенаправления в self.
    def do_GET(self):
        if self.path == '/protected/v1/models' and self.headers.get('Authorization') != 'Bearer home-key':
            self.send_json({'error': 'Private failure details'}, 401)
            return
        if self.path in ('/redirect/v1/models', '/redirect/api/tags'):
            self.send_response(307)
            self.send_header('Location', f'http://127.0.0.1:{self.server.server_port}/v1/models')
            self.end_headers()
            return
        if self.path == '/api/v1/models/download/status/job_fixture':
            self.send_json({'status': 'completed'})
            return
        if self.path == '/v1/status':
            self.send_json({'loaded': getattr(self.server, 'loaded', False)})
            return
        if self.path == '/api/v1/models' and getattr(self.server, 'wizard', False):
            self.send_json({'models': [
                {'type': 'embedding', 'key': 'embedding', 'loaded_instances': [{'id': 'embedding'}]},
                {'type': 'llm', 'key': 'editor', 'loaded_instances': []},
                {'type': 'llm', 'key': 'home-model', 'loaded_instances': [{'id': 'home-model', 'config': {'context_length': 10240}}]},
            ]})
            return
        if self.path not in ('/v1/models', '/protected/v1/models', '/api/tags'):
            self.send_json({}, 404)
            return
        models = ['automatic', 'automatic-policy', 'chat-only', 'edit-only', 'context-history', 'editor',
                  'workspace', 'mock-model', 'home-model', 'think:cloud', 'slow']
        if getattr(self.server, 'wizard', False):
            models = ['home-model']
        if self.path == '/api/tags':
            self.send_json({'models': [{'name': model} for model in models] +
                           [{'name': 'proxy-alias', 'remote_model': 'remote', 'remote_host': 'https://ollama.com'}]})
            return
        self.send_json({'data': [{'id': model} for model in models]})

    # EN: Answer local Ollama model metadata queries for data before chat.
    # RU: Отвечает на запрос data о локальной модели Ollama перед чатом.
    def show_model(self, data):
        model = data['model']
        if model == 'missing':
            self.send_json({}, 404)
        else:
            capabilities = ['embedding'] if model == 'embedding' else ['completion']
            info = {'details': {'family': 'test'}, 'capabilities': capabilities}
            if model == 'proxy-alias':
                info['remote_host'] = 'https://ollama.com'
                info['remote_model'] = 'remote'
            self.send_json(info)

    # EN: Mock the edit and project protocol probes in messages for model; return None for ordinary chat.
    # RU: Имитирует проверку протокола правок и проекта в messages для model; возвращает None для обычного чата.
    def probe(self, messages, model):
        if messages[0]['content'].startswith('This is an automatic editor protocol test.'):
            reply = json.loads(messages[0]['content'].split('Return exactly this JSON: ', 1)[1])
            if model == 'workspace':
                del reply['action']
            return reply
        if messages[0]['content'].startswith('Act as an editor protocol test'):
            assert 'synthetic code' in messages[1]['content']
            if model == 'chat-only':
                return 'The chat works, but this model uses plain text.'
            return {'explanation': 'Changed the number.', 'replacement': 'return 2;'}
        if messages[0]['content'].startswith('Return JSON only. First request the project file'):
            if model == 'edit-only':
                return 'This model did not request the project file.'
            if len(messages) == 2:
                return {'read': ['sample.c']}
            assert 'return 1;' in messages[-1]['content']
            return {'explanation': 'Changed the number.', 'files': [{'path': 'sample.c', 'text': 'return 2;'}]}
        return None

    # EN: Match the request received by self to the console or project fixture.
    # RU: Сопоставляет запрос self с тестовым сценарием консоли или проекта.
    def do_POST(self):
        data=json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        if self.path == '/api/v1/models/download':
            assert isinstance(data['model'], str)
            self.send_json({'status': 'downloading', 'job_id': 'job_fixture'})
            return
        if self.path == '/api/pull':
            assert data['stream'] is False
            self.send_json({'status': 'success'})
            return
        if self.path == '/api/v1/models/load':
            assert data['model'] == 'home-model'
            self.send_json({'status': 'loaded', 'instance_id': data['model']})
            return
        if self.path == '/api/generate':
            assert data['model'] == 'home-model' and data['prompt'] == ''
            self.send_json({'done': True})
            return
        if self.path == '/v1/load':
            self.server.loaded = True
            self.send_json({'loaded': True})
            return
        if self.path in ('/api/show', '/protected/api/show'):
            if self.path.startswith('/protected') and self.headers.get('Authorization') != 'Bearer home-key':
                self.send_json({}, 401)
                return
            self.show_model(data)
            return
        if self.path.startswith('/protected') and self.headers.get('Authorization') != 'Bearer home-key':
            self.send_json({}, 401)
            return
        if self.path == '/redirect/v1/chat/completions':
            self.send_response(307)
            self.send_header('Location', f'http://127.0.0.1:{self.server.server_port}/v1/chat/completions')
            self.end_headers()
            return
        if data['model'] == 'missing':
            self.send_json({'error': {'code': 'model_not_found'}}, 404)
            return
        if data['model'] in ('proxy-alias', 'embedding', 'think:cloud'):
            self.send_json({}, 500)
            return
        probe = self.probe(data['messages'], data['model'])
        if probe is not None:
            content = probe if isinstance(probe, str) else json.dumps(probe)
            self.send_json({'choices': [{'message': {'content': content}, 'finish_reason': 'stop'}]})
            return
        if data['model']=='fail':
            self.send_response(503);self.end_headers();self.wfile.write(b'fixture service failure');return
        if data['model']=='slow':time.sleep(5)
        answer={'explanation':'Mock analysis: source.c line 1 is missing a semicolon; compare the attached code with the compiler message. Review the proposed value and terminator before applying.', 'command':"printf 'review only'",'replacement':'int value = 2;\n'}
        answer['files']=[{'name':'diagnostic.txt','mime':'text/plain','data':base64.b64encode(b'fixture attachment\n').decode()}]
        if (data['model'] in ('home-model', 'fixture-coder') and len(data['messages']) > 1
                and data['messages'][0]['content'].startswith('You help with local or SSH console')):
            context = json.loads(data['messages'][1]['content'])
            if context['question'].startswith('Dialog test '):
                answer['explanation'] = data['model'] + ': ' + context['question']
            if context['question'] == 'Context budget test':
                assert context['attached_code'] == 'KEEP THIS CODE'
                assert context['source_location'] == 'source.c'
                assert 'LATEST ERROR' in context['console']
                assert 'LATEST ANSWER' in context['earlier_conversation']
                small = context['console'].startswith('[Earlier context omitted]')
                if small:
                    assert 'FIRST ERROR' not in context['console']
                    assert 'FIRST ANSWER' not in context['earlier_conversation']
                else:
                    assert 'FIRST ERROR' in context['console']
                    assert 'FIRST ANSWER' in context['earlier_conversation']
                answer['explanation'] = 'compact' if small else 'extended'
        if data['model']=='editor':
            content=json.loads(data['messages'][1]['content'])
            answer={'explanation': 'Editor mock: '+content['question']+'; manual='+str('manual correction' in content['attached_code'])+'; project='+str('helper_function' in content['console']), 'command': None, 'replacement': content['attached_code']+'// generated variant\n'}
        if data['model'] == 'empty-editor':
            content = json.loads(data['messages'][1]['content'])
            assert content['source_location'] and content['attached_code'] == ''
            answer = {'explanation': 'Prepared an initial declaration.', 'replacement': 'int draft = 1;\n'}
        if data['model'] == 'workspace':
            messages = data['messages']
            initial = json.loads(messages[1]['content'])
            if len(messages) == 3:
                answer = {'search': ['helper_function']}
            elif len(messages) == 5:
                hits = json.loads(messages[-1]['content'])['search_results']
                assert hits[0]['path'] == 'helper.c'
                answer = {'read': ['source.c', 'helper.c']}
            else:
                sources = {item['path']: item['text'] for item in
                           json.loads(messages[-1]['content'])['requested_sources']}
                assert 'helper.c:1:2: error' in initial['console']
                assert sources['source.c'] == 'int value = 9;\n'
                assert 'helper_function' in sources['helper.c']
                answer = {'explanation': 'Verified the captured compiler error and unsaved source.',
                          'files': [{'path': 'source.c', 'text': 'int value = 42;\n'},
                                    {'path': 'src/generated.c', 'text': 'int generated = 1;\n'}]}
        if data['model'] == 'context-history':
            messages = data['messages']
            initial = json.loads(messages[1]['content'])
            assert initial['source_location'] == 'source.c'
            assert initial['console'] == 'source.c:1'
            assert initial['question'] == '~~~\nvalue\n~~~\n\nChange the selected value.\nUse the helper if needed.'
            if len(messages) == 3:
                answer = {'read': ['source.c', 'helper.c'], 'relations': ['helper_function']}
            else:
                context = json.loads(messages[-1]['content'])
                sources = {item['path']: item['text'] for item in context['requested_sources']}
                assert sources['source.c'] == 'int value = 9;\n'
                assert 'helper_function' in sources['helper.c']
                assert any(row['path'] == 'helper.c' and row['symbol'] == 'helper_function'
                           for row in context['project_relations'])
                answer = {'explanation': 'Read both files and their indexed relationships.',
                          'files': [{'path': 'source.c', 'text': 'int value = 42;\n'},
                                    {'path': 'helper.c', 'text': 'int helper_function(void) { return 1; }\n'},
                                    {'path': 'src/added.c', 'text': 'int added = 1;\n'}]}
        if data['model'] == 'project-diagram':
            messages = data['messages']
            if len(messages) == 3:
                answer = {'read': ['source.c', 'helper.c']}
            else:
                sources = {item['path']: item['text'] for item in
                           json.loads(messages[-1]['content'])['requested_sources']}
                assert 'int value' in sources['source.c']
                assert 'helper_function' in sources['helper.c']
                answer = {'explanation': 'Two source locations.',
                          'action': {'kind': 'source-graph', 'title': 'Fixture data flow',
                                     'nodes': [{'id': 'write', 'label': 'Initialize', 'path': 'source.c', 'line': 1, 'role': 'write'},
                                               {'id': 'read', 'label': 'Use', 'path': 'helper.c', 'line': 1}],
                                     'edges': [{'from': 'write', 'to': 'read', 'label': 'When enabled'}]}}
        if data['model'] in ('project-class', 'project-method'):
            files = json.loads(data['messages'][2]['content'])['project_files']
            origin = next(path for path in files if path.startswith('class_origin.'))
            methods = data['model'] == 'project-method'
            answer = {'explanation': 'Opening the native class inspector.',
                      'action': {'kind': 'class-inspector', 'path': origin, 'symbol': 'Engine',
                                 'show_data': origin.endswith('.cpp') and not methods,
                                 'show_methods': methods, 'member_filter': 'reset' if methods else 'counter'}}
        if data['model'] == 'project-format':
            messages = data['messages']
            if len(messages) == 3:
                answer = {'read': ['source.c']}
            else:
                source = json.loads(messages[-1]['content'])['requested_sources'][0]['text']
                answer = {'explanation': 'Comment added to the branch.',
                          'files': [{'path': 'source.c', 'text': source.replace('    if (enabled)',
                                     '    // Return the active value only in enabled mode.\n    if (enabled)')}]}
        if data['model'] == 'project-native-flow':
            answer = {'explanation': 'Opening the native control-flow graph.',
                      'action': {'kind': 'control-flow', 'at': {'path': 'source.c', 'line': 5}}}
        if data['model'] in ('roadmap-repair', 'roadmap-working', 'roadmap-options'):
            messages = data['messages']
            initial = json.loads(messages[1]['content'])
            if data['model'] == 'roadmap-repair':
                assert 'score needs repair' in initial['console']
            if len(messages) == 3:
                answer = {'read': ['source.c']}
            else:
                source = json.loads(messages[-1]['content'])['requested_sources'][0]['text']
                assert 'return helper_function();' in source
                changed = source.replace('old.h', 'new.h').replace('    return helper_function();',
                                          '    int value = 2;\n    return value;').replace('    return 7;', '    return 42;')
                if data['model'] == 'roadmap-options' and 'option 2 of' in initial['question']:
                    changed = changed.replace('int value = 2;', 'int value = 3;')
                answer = {'explanation': 'Updated the two independent functions.',
                          'files': [{'path': 'source.c', 'text': changed}]}
        if data['model'] in ('automatic', 'automatic-policy'):
            messages = data['messages']
            context = json.loads(messages[1]['content'])['console']
            if 'Generate only a minimal regression test' in context:
                path = context.split('Return one Python file at ', 1)[1].split('. Define', 1)[0]
                answer = {'explanation': 'Reproduce the fixture with the original input.',
                          'files': [{'path': path, 'text': 'import subprocess\n\ndef check():\n'
                                     '    assert subprocess.run(["./fixture"]).returncode == 0, "fixture regression"\n'}]}
            elif len(messages) == 3:
                answer = {'read': ['source.c', 'helper.c'] if data['model'] == 'automatic-policy' else ['source.c']}
            else:
                source = json.loads(messages[-1]['content'])['requested_sources'][0]['text']
                if 'return 0;' in source and 'Fixture frames' not in context:
                    assert 'Fixture inferior failed' in context and 'fixture regression' in context
                    assert 'debugger-probe' in messages[0]['content']
                    answer = {'explanation': 'Inspect the failing value.', 'files': [],
                              'action': {'kind': 'debugger-probe', 'at': {'path': 'source.c', 'line': 3},
                                         'step': 'next'}}
                elif 'return 0;' in source and 'Fixture selected frame 1' not in context:
                    answer = {'explanation': 'Inspect the caller.', 'files': [],
                              'action': {'kind': 'debugger-probe', 'thread': 1, 'frame': 1}}
                else:
                    if 'return 0;' in source:
                        assert 'Fixture frames: line 3 after next' in context
                        old, new = 'return 0;', 'return 2;'
                    elif 'return 2;' in source:
                        assert 'Current benchmark median:' in context
                        assert 'HOT\tCPU\t44.5%\tscore' in context
                        old, new = 'return 2;', 'return 3;'
                    else:
                        assert 'return 3;' in source
                        old, new = 'return 3;', 'return 1;'
                    updated = source.replace(old, new)
                    if new == 'return 3;':
                        updated = updated.replace('return 17;', 'return 19;')
                    answer = {'explanation': 'Fixture attempt ' + new,
                              'files': [{'path': 'source.c', 'text': updated}]}
                    if data['model'] == 'automatic-policy' and new == 'return 1;':
                        answer['files'].append({'path': 'helper.c', 'text': 'int proposed_protected_edit = 1;\n'})
        if data['model'] in ('webdebug-auto', 'webdebug-analysis', 'swiftdebug-auto', 'swiftdebug-analysis'):
            messages = data['messages']
            context = json.loads(messages[1]['content'])['console']
            swift = data['model'].startswith('swift')
            target = 'Sources/Demo/Score.swift' if swift else 'source.ts'
            old, new = ('Int = 1', 'Int = 2') if swift else ('number = 1', 'number = 2')
            if len(messages) == 3:
                answer = {'read': [target]}
            else:
                source = json.loads(messages[-1]['content'])['requested_sources'][0]['text']
                if data['model'].endswith('-analysis'):
                    assert 'score = 2' in context and new in source
                    answer = {'explanation': 'Observed repaired code at its exact commit.', 'files': []}
                elif 'score = 1' not in context:
                    assert 'fixture before repair' in context
                    answer = {'explanation': 'Inspect the value before the branch.', 'files': [],
                              'action': {'kind': 'debugger-probe', 'at': {'path': target, 'line': 3}}}
                else:
                    answer = {'explanation': 'Repaired the initial value.',
                              'files': [{'path': target, 'text': source.replace(old, new)}]}
        if data['model'] == 'experiment-fix':
            content = json.loads(data['messages'][1]['content'])
            assert 'fixture failure' in content['console']
            assert 'experiment_a = 9' in content['attached_code']
            answer = {'explanation': 'Fixed the fixture in the experiment.',
                      'replacement': 'int experiment_a = 17;\n'}
        if data['model'] == 'project-search-locations':
            messages = data['messages']
            if len(messages) == 3:
                answer = {'read': ['helper.c'], 'search': ['helper_function']}
            else:
                context = json.loads(messages[-1]['content'])
                assert any(hit['path'] == 'helper.c' for hit in context['search_results'])
                assert 'helper_function' in context['requested_sources'][0]['text']
                answer = {'explanation': 'Found the helper definition.',
                          'action': {'kind': 'search-results', 'matches': [
                              {'path': 'helper.c', 'line': 2, 'label': 'Helper definition'},
                              {'path': 'helper.c', 'line': 2, 'label': 'Duplicate'}]}}
        if data['model'] in ('project-search-repeat', 'project-search-repeat-experiment'):
            messages = data['messages']
            if len(messages) == 3:
                answer = {'read': ['helper.c', 'source.c']}
            else:
                context = json.loads(messages[-1]['content'])
                captured = {item['path']: item['text'] for item in context['requested_sources']}
                if data['model'] == 'project-search-repeat-experiment':
                    assert 'return 0;' in captured['helper.c']
                    matches = []
                else:
                    assert captured['helper.c'].startswith('/* moved match */')
                    matches = [{'path': 'helper.c', 'line': 3, 'label': 'Moved definition'},
                               {'path': 'source.c', 'line': 1, 'label': 'New candidate'}]
                answer = {'explanation': 'Search repeated.',
                          'action': {'kind': 'search-results', 'matches': matches}}
        if data['model'] in ('project-report', 'project-empty-report'):
            day = 'today' if data['model'] == 'project-report' else '2001-01-01'
            answer = {'explanation': 'Opening the local report.',
                      'action': {'kind': 'work-report', 'start': day, 'end': day}}
        if data['model'].startswith('placement-'):
            initial = json.loads(data['messages'][1]['content'])
            assert 'C files and one Lua file' in initial['question']
            folders = {'placement-draft': 'drafts', 'placement-saved': 'saved', 'placement-editor': 'editor'}
            folder = folders[data['model']]
            answer = {'explanation': 'Prepared two C files and a Lua source.',
                      'files': [{'path': folder + '/first.c', 'text': 'int ai_target(void) { return 7; }\n'},
                                {'path': folder + '/second.c', 'text': 'int ai_entry(void) { return ai_target(); }\n'},
                                {'path': folder + '/tool.lua', 'text': 'local greeting = "hello"\nreturn greeting\n'}]}
            if data['model'] == 'placement-draft':
                answer['files'].append({'path': folder + '/temporary.c', 'text': 'int temporary;\n'})
        if data['model'] == 'scaffold':
            answer = {'explanation': 'Prepared two starter sources.',
                      'files': [{'path': 'src/main.c', 'text': 'int main(void) { return 0; }\n'},
                                {'path': 'README.md', 'text': '# Generated\n'}]}
        raw=json.dumps({'choices':[{'message':{'content':json.dumps(answer)},'finish_reason':'stop'}]}).encode()
        self.send_response(200);self.end_headers()
        try:self.wfile.write(raw)
        except (BrokenPipeError,ConnectionResetError):pass
wizard = '--wizard' in sys.argv
server = ThreadingHTTPServer(('127.0.0.1', 1234 if wizard else 0), Handler)
server.wizard = wizard
print(server.server_port,flush=True)
server.serve_forever()
