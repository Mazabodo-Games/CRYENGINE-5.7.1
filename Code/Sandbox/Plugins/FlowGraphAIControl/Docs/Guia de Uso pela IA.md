# Guia de uso pela IA: FlowGraph AI Control

Como um assistente de IA deve ver, editar, organizar e criar flow graphs da CRYENGINE 5.7.1 com esta ferramenta.

## 0. Estado e limites (ler antes de tudo)

- **O plugin do editor ainda não foi testado num Sandbox em execução.** A ponte (`bridge`) e o `flowgraph_ai.run` foram escritos a partir do código da engine. A ponte só foi exercitada contra um script que imita o editor. Trate o primeiro uso de cada comando como teste: confira o resultado e avise o usuário.
- A ferramenta offline `fgtool.py` foi testada em cópias de arquivos (3 UI Actions, 2 camadas, 1 biblioteca de prefab, 1 `.prefab`). Nada gravado por ela foi carregado pelo editor ou pelo jogo.
- Os tamanhos dos nós são **estimados**. Um layout sem sobreposição na ferramenta ainda não foi confirmado dentro do Sandbox.
- Nunca diga ao usuário que algo "funciona no editor" sem ter visto a resposta do editor ou a confirmação dele.

## 1. Arquivos

| O quê | Onde |
| --- | --- |
| Plugin (C++) | `E:\CRYENGINE-5.7.1\Code\Sandbox\Plugins\FlowGraphAIControl` |
| Ferramenta offline | `...\FlowGraphAIControl\Tools\fgtool.py` (Python 3; Pillow só para PNG) |
| Catálogo de nós | `...\FlowGraphAIControl\Tools\node_catalog.json` (usado automaticamente; `--catalog` troca) |
| Lista de nós comentada | `...\FlowGraphAIControl\Docs\Lista de Nós do Flow Graph.md` |

O catálogo tem cerca de 1 MB: **não leia inteiro**. Consulte só as classes que precisa:

```powershell
$fg = 'E:\CRYENGINE-5.7.1\Code\Sandbox\Plugins\FlowGraphAIControl\Tools'
python -c "import json,sys; [print(n['class'], [p['name'] for p in n['inputs']], [p['name'] for p in n['outputs']]) for n in json.load(open(sys.argv[1],encoding='utf-8'))['nodes'] if n['class'] in sys.argv[2:]]" "$fg\node_catalog.json" Debug:Log Time:Delay
```

## 2. Duas vias de acesso

| Via | Como | Quando usar |
| --- | --- | --- |
| **Offline** (arquivos) | `python fgtool.py <comando> <arquivo>` | Editor fechado, ou arquivo que o editor não está usando. Ler e entender sempre pode ser offline. |
| **Editor** (ponte) | `python fgtool.py bridge <comando> ... --project <PROJETO>` | Editor aberto no projeto. Criar módulo ou portas, criar objeto no cenário, graph carregado na memória. |
| **Editor** (Python interno) | `flowgraph_ai.run("comando", "{json}")` | Script rodando dentro do Sandbox. Mesmos comandos da ponte. |

Regra principal: **com o editor aberto no mesmo nível ou arquivo, não edite o arquivo por fora**. O editor mantém a cópia dele na memória e a sobrescreve ao salvar. Use a ponte. Com o editor fechado, use a via offline.

`<PROJETO>` é a pasta que contém o `.cryproject` (o caminho do próprio `.cryproject` também serve).

### 2.1 Comandos offline

```text
list    <arquivo>
show    <arquivo> [--entity SEL] [--layers PASTA]
check   <arquivo> [--entity SEL]
render  <arquivo> <saida.png> [--entity SEL]
preview <arquivo> <saida.html> [--entity SEL]
diff    <antes> <depois> <saida[.png|.html]> [--entity SEL]      (sem extensão grava os dois)
apply   <arquivo> <edicoes.json> [--entity SEL] [--out ARQ] [--create] [--preview P.html|P.png] [--backup PASTA]
arrange <arquivo> [--entity SEL] [--nodes "1,2,3"] [--out ARQ] [--preview P.html|P.png] [--backup PASTA]
new     <arquivo.xml> [--group NOME]
```

- Arquivos aceitos: XML `<Graph>` (UI Action, módulo, AI Action, XML exportado pelo editor), camada `.lyr`, biblioteca de prefab `.xml` e `.prefab`.
- `--entity SEL` é obrigatório em camada e prefab: nome da entidade, GUID ou `Prefab/Nome`.
- `--layers PASTA` (pasta `layers` do nível) troca GUIDs por nomes e permite citar objetos pelo nome. Num `.lyr` a pasta dele já é usada.
- Backup antes de sobrescrever: `--backup`, senão a variável `FLOWGRAPH_AI_BACKUP`, senão `<temp do sistema>\flowgraph_ai_backups`. Aponte para fora do projeto. O comando imprime o caminho do backup.
- `--preview` grava só a comparação antes/depois e **não modifica o arquivo**.
- No PowerShell, `--nodes "1,2,3"` precisa de aspas.

### 2.2 Comandos do editor

| Comando | Argumentos | Efeito |
| --- | --- | --- |
| `ping` | | Nível aberto, pasta do nível, pasta do jogo, número de graphs. |
| `list_graphs` | `type` (opcional) | Graphs carregados, com `id`, grupo, arquivo, nós, ligações, `modified`. |
| `export_graph` | `graph`, `path` | Grava o graph como XML. |
| `import_graph` | `graph`, `path`, `allow_drop` (opcional) | Substitui o conteúdo do graph pelo XML. **Não salva.** |
| `save_graph` | `graph` | Grava no lugar certo conforme o tipo (seção 4). |
| `create_graph` | `type`, `name`; `group` (entity); `global`, `ports` (module) | `type`: `ui_action`, `entity`, `module`, `ai_action`. |
| `set_module_ports` | `name`, `ports` | **Substitui todas** as portas e salva o módulo. |
| `open_graph` | `graph` | Abre o graph na janela do Flow Graph. |
| `export_node_catalog` | `path` | Catálogo de nós do projeto aberto. |
| `list_objects` | `filter`, `limit` (padrão 200) | Objetos do nível (filtra por nome e tipo). |
| `describe_object` | `object` (nome ou GUID) | GUID, tipo, camada, posição, `flow_node_class`, `guid_in_prefab`. |
| `add_object` | `type` (padrão `Entity`), `class`, `name`, `pos` | Cria objeto no nível. **Não salva.** |
| `save_level` | | Salva o nível inteiro. |

- `type` de `list_graphs`: `ui_action`, `ai_action`, `custom_action`, `entity`, `module`, `material_fx`, `other`.
- Seletor `graph`: `tipo:nome`, `entity:<GUID>` ou só o nome quando é único. Copie o campo `id` de `list_graphs`.
- `ports`: lista de `{"name": "...", "type": "any|int|float|entityid|vec3|string|bool", "input": true|false}`. Tipo desconhecido vira `any`; `input` omitido vale `true`.
- Toda resposta tem `"ok"`; quando é `false`, tem `"error"`. A ponte sai com código 1.

Na ponte, argumentos vão como `nome=valor` ou num arquivo JSON com `--args-file` (preferível quando há aspas ou listas, porque o PowerShell altera aspas). `--timeout` padrão: 15 segundos. Caminhos em `path=` são convertidos para absolutos.

```powershell
$p = '<PROJETO>'
python "$fg\fgtool.py" bridge ping --project $p
python "$fg\fgtool.py" bridge list_graphs type=ui_action --project $p
python "$fg\fgtool.py" bridge export_graph graph=ui_action:Sys_StateControl path=antes.xml --project $p
```

Dentro do Sandbox (use caminhos absolutos):

```python
import json, flowgraph_ai
r = json.loads(flowgraph_ai.run("export_graph", json.dumps({"graph": "ui_action:Sys_StateControl", "path": "C:/temp/antes.xml"})))
print(r)
```

A ponte grava pedidos em `<PROJETO>\user\flowgraph_ai\requests` e lê respostas em `...\responses`. Só funciona com o plugin carregado e a CVar `fg_ai_bridge 1` (padrão). Em modo de jogo ou com um diálogo aberto o pedido espera. Se houver dois editores no mesmo projeto, qualquer um pode pegar o pedido: deixe só um.

## 3. Fluxo de trabalho obrigatório

1. **Ver.** `show` (texto, barato). PNG/HTML só quando o usuário precisa ver.
2. **Planejar.** Dizer ao usuário, em poucas linhas, o que vai mudar.
3. **Prévia.** `apply ... --preview previa.html` (ou `.png`) e mostrar.
4. **Esperar a aprovação.** Sem um "sim" do usuário, não grave, não importe, não crie e não salve.
5. **Aplicar.** O mesmo JSON, agora sem `--preview`.
6. **Mostrar antes/depois** e informar o caminho do arquivo alterado e do backup.

Também exigem aprovação antes, porque escrevem em disco ou no nível na hora: `new`, `create_graph`, `set_module_ports`, `add_object`, `save_graph`, `save_level`.

Prévias, XML exportados e JSON de edição são temporários: grave-os fora da engine e do projeto. Entregue ao usuário o caminho absoluto.

### 3.1 O fluxo pela ponte

```powershell
$p = '<PROJETO>'; $g = 'ui_action:Sys_StateControl'
python "$fg\fgtool.py" bridge export_graph graph=$g path=antes.xml --project $p
python "$fg\fgtool.py" apply antes.xml edicoes.json --preview previa.html          # mostrar e esperar aprovação
python "$fg\fgtool.py" apply antes.xml edicoes.json --out depois.xml
python "$fg\fgtool.py" check depois.xml
python "$fg\fgtool.py" bridge import_graph graph=$g path=depois.xml --project $p
python "$fg\fgtool.py" bridge export_graph graph=$g path=conferencia.xml --project $p
python "$fg\fgtool.py" diff antes.xml conferencia.xml comparacao                   # grava comparacao.png e .html
python "$fg\fgtool.py" bridge save_graph graph=$g --project $p
```

Rode `check` **antes** de importar: o editor ignora sem avisar um valor de porta de entrada com nome errado.

## 4. Como cada tipo de graph é salvo

| Tipo | Arquivo | `save_graph` faz | Offline |
| --- | --- | --- | --- |
| `ui_action` | `<jogo>\Libs\UI\UIActions\<Nome>.xml` (base na CVar `gfx_uiaction_folder`) | Grava o XML da UI Action | Editar o XML |
| `module` | pasta de módulos globais do jogo, ou a do nível | Grava cabeçalho do módulo, portas e graph | Editar o XML de um módulo existente |
| `ai_action` | `<jogo>\Libs\ActionGraphs\<Nome>.xml` | Grava o XML e invalida a AI Action | Editar o XML |
| `custom_action`, `material_fx` | arquivo do próprio graph | Grava o arquivo; erro se o graph não tiver um | Editar o XML |
| `entity` | dentro do `<Object>` no `.lyr` do nível | **Salva o nível inteiro** | Editar o `.lyr` com `--entity` |
| `entity` em prefab | biblioteca do prefab | **Salva o nível**; confira se o arquivo do prefab mudou | Editar a biblioteca com `--entity Prefab/Nome` |

Antes de `save_graph` de uma entidade, avise que ele salva também as outras alterações pendentes do nível. Um `import_graph` pode ser desfeito no editor ("AI Flow Graph Edit") antes de salvar.

## 5. Formato do arquivo de edição

```json
{"ops": [ {"op": "..."} ]}
```

| Op | Campos (obrigatórios; [opcionais]) |
| --- | --- |
| `add_node` | `class`; [`id`, `pos` [x,y], `name`, `inputs` {porta: valor}, `entity` `"graph"`\|GUID\|nome] |
| `link` | `from` [id, saída], `to` [id, entrada]; [`enabled`] |
| `unlink` | `from` [id, saída], `to` [id, entrada] |
| `remove_node` | `id` (remove também as ligações) |
| `set_input` | `id`, `port`, `value` |
| `move` | `id`, `pos` [x,y] |
| `comment` | `text`; [`id`, `pos`] |
| `comment_box` | `text`; [`id`, `around` [ids], `padding` (40), `pos`, `size` [l,a], `color` [r,g,b] de 0 a 1, `text_size`, `filled`, `sort_priority`] |
| `black_box` | `text`, `nodes` [ids]; [`id`, `pos`] |
| `set_graph` | [`description`, `group`, `enabled`, `multiplayer`] |
| `arrange` | [`nodes` [ids]] |

- `"id": "$nome"` numa op de criação dá um apelido ao nó novo para usar nas ops seguintes.
- Nomes de porta não diferenciam maiúsculas. Erro de porta devolve a lista válida.
- Qualquer erro cancela o lote inteiro; nada é gravado.
- `apply` recusa só problemas que a própria edição cria. Ele **avisa** (`warning: nodes A and B overlap`) e mesmo assim grava: ajuste o `pos` na prévia.

## 6. Casos prontos

Os ids dos exemplos (`60`, `338`...) são da `Sys_StateControl.xml`. Em outro graph, pegue os ids no `show`.

### 6.1 Entender uma UI Action existente

```powershell
python "$fg\fgtool.py" show Sys_StateControl.xml
python "$fg\fgtool.py" preview Sys_StateControl.xml sys.html     # só se o usuário quiser ver
```

O `show` lista, nesta ordem: Comment Boxes com os ids dos nós dentro, comentários, BlackBoxes, nós (`[id] Classe @(x,y) inputs`) e ligações (`id:Classe.saida -> id:Classe.entrada`). Explique por Comment Box, seguindo as ligações a partir dos nós de evento. Não altere nada: entender não é pedido de edição.

### 6.2 Adicionar nós e ligações

`ui_add.json`:

```json
{"ops": [
  {"op": "add_node", "id": "$log", "class": "Debug:Log", "pos": [-360, -200], "inputs": {"message": "Gameplay started"}},
  {"op": "link", "from": [60, "onEvent"], "to": ["$log", "input"]}
]}
```

```powershell
python "$fg\fgtool.py" apply Sys_StateControl.xml ui_add.json --preview ui_add.html
python "$fg\fgtool.py" apply Sys_StateControl.xml ui_add.json          # só depois da aprovação
```

### 6.3 Comentário, Comment Box e BlackBox

```json
{"ops": [
  {"op": "add_node", "id": "$delay", "class": "Time:Delay", "pos": [1400, -400], "inputs": {"delay": 0.5}},
  {"op": "add_node", "id": "$log", "class": "Debug:Log", "pos": [1700, -400], "inputs": {"message": "HUD ready"}},
  {"op": "link", "from": [338, "OnEnd"], "to": ["$delay", "in"]},
  {"op": "link", "from": ["$delay", "out"], "to": ["$log", "input"]},
  {"op": "comment", "text": "Log half a second after the HUD action ends", "pos": [1400, -460]},
  {"op": "comment_box", "text": "Debug: HUD ready", "around": ["$delay", "$log"], "padding": 60, "color": [0.2, 0.5, 0.3]}
]}
```

BlackBox (recolhe nós existentes; os membros precisam ter id menor que o da caixa, o que já acontece com caixas novas):

```json
{"ops": [ {"op": "black_box", "text": "Ingame menu DOF", "nodes": [333, 331]} ]}
```

Use `apply` como em 6.2. A correção que faz o editor salvar **todos** os filhos da BlackBox está no código-fonte (`BlackBoxNode.cpp`); um Sandbox compilado sem ela guarda só o último.

### 6.4 Reorganizar um graph

```powershell
python "$fg\fgtool.py" arrange MM_Main.xml --preview organizado.html
python "$fg\fgtool.py" arrange MM_Main.xml                                  # só depois da aprovação
python "$fg\fgtool.py" arrange Sys_StateControl.xml --nodes "68" --preview bloco.png
```

- Layout da esquerda para a direita seguindo as ligações; comentários acompanham o nó logo abaixo.
- Com `--nodes`, só esses nós se movem; o id de uma Comment Box significa o conteúdo dela. O bloco pode ser **empurrado bem para baixo** para não cobrir os outros (no exemplo da caixa 68, de y≈357 para y≈1764). Sempre mostre a prévia.
- Organizar não muda ligações nem valores. Se o usuário pediu só para organizar, não faça mais nada.
- Graphs muito grandes (centenas de nós) ficam com ligações cruzadas; use a prévia HTML, que permite zoom.

### 6.5 Criar uma UI Action nova

Offline (editor fechado). Crie e monte o arquivo numa pasta temporária, mostre com `preview` e, depois da aprovação, copie-o para a pasta `Libs\UI\UIActions` do jogo.

```powershell
python "$fg\fgtool.py" new MM_Example.xml
python "$fg\fgtool.py" apply MM_Example.xml new_ui.json
python "$fg\fgtool.py" preview MM_Example.xml nova.html
```

```json
{"ops": [
  {"op": "add_node", "id": "$start", "class": "UI:Action:Start"},
  {"op": "add_node", "id": "$show", "class": "UI:Display:Display", "inputs": {"uiElements_Element": "MainMenu"}},
  {"op": "add_node", "id": "$end", "class": "UI:Action:End"},
  {"op": "link", "from": ["$start", "StartAction"], "to": ["$show", "show"]},
  {"op": "link", "from": ["$show", "onShow"], "to": ["$end", "EndAction"]},
  {"op": "arrange"}
]}
```

Com o editor aberto: `bridge create_graph type=ui_action name=MM_Example --project $p`, depois o fluxo 3.1 com `graph=ui_action:MM_Example`. Falha se o nome já existir (`.xml` ou `.lua`).

### 6.6 Criar um graph de entidade

Offline, numa entidade sem graph (`--create`):

```powershell
python "$fg\fgtool.py" list main.lyr
python "$fg\fgtool.py" apply main.lyr ent_create.json --entity primitive_cube-77 --create --preview ent.html
python "$fg\fgtool.py" apply main.lyr ent_create.json --entity primitive_cube-77 --create
```

```json
{"ops": [
  {"op": "add_node", "id": "$start", "class": "Game:Start", "pos": [0, 0]},
  {"op": "add_node", "id": "$get", "class": "Entity:GetPos", "entity": "SpawnPoint-1", "pos": [306, 0]},
  {"op": "add_node", "id": "$log", "class": "Debug:Log", "pos": [612, 0], "inputs": {"message": "Spawn position read"}},
  {"op": "link", "from": ["$start", "output"], "to": ["$get", "Get"]},
  {"op": "link", "from": ["$get", "Pos"], "to": ["$log", "input"]},
  {"op": "set_graph", "description": "Reads the spawn point position at start"}
]}
```

Para comparar depois de gravar, use o backup impresso: `diff <backup> main.lyr ent_diff.html --entity primitive_cube-77 --create`.

Com o editor aberto: `bridge create_graph type=entity name=<Entidade> group=<Grupo> --project $p`, depois o fluxo 3.1 usando o `id` da resposta. Um graph de entidade **vazio não é gravado no nível**: coloque ao menos um nó antes de salvar.

### 6.7 Criar um módulo com portas

Só pelo editor (a via offline não cria o cabeçalho do módulo nem portas). `mod.json`:

```json
{"type": "module", "name": "DoorLogic", "global": true,
 "ports": [{"name": "Locked", "type": "bool", "input": true},
           {"name": "Result", "type": "bool", "input": false}]}
```

```powershell
python "$fg\fgtool.py" bridge create_graph --args-file mod.json --project $p
python "$fg\fgtool.py" bridge export_node_catalog path=catalogo_atual.json --project $p
python "$fg\fgtool.py" bridge export_graph graph=module:DoorLogic path=mod_antes.xml --project $p
python "$fg\fgtool.py" show mod_antes.xml --catalog catalogo_atual.json
```

- O módulo nasce com os nós `Module:Start_DoorLogic` e `Module:End_DoorLogic`; quem chama usa `Module:Call_DoorLogic`.
- O catálogo que acompanha a ferramenta não conhece classes de módulos novos: exporte um atualizado e passe `--catalog`.
- `"global": false` cria o módulo no nível aberto.
- Para mudar portas, envie a lista **completa** em `set_module_ports` (`{"name": "DoorLogic", "ports": [...]}`). Ligações em portas removidas se perdem: avise antes.

Com os ids vistos no `show` (aqui 1 = Start, 2 = End; confirme), edite e importe pelo fluxo 3.1:

```json
{"ops": [ {"op": "link", "from": [1, "Locked"], "to": [2, "Result"]},
          {"op": "link", "from": [1, "Start"],  "to": [2, "Success"]} ]}
```

### 6.8 Criar uma AI Action

```powershell
python "$fg\fgtool.py" bridge create_graph type=ai_action name=ExampleAction --project $p
```

Nasce vazia. Use o fluxo 3.1 com `graph=ai_action:ExampleAction`; o começo é `AI:ActionStart` (saídas `UserId`, `ObjectId`, `Position`) e o fim `AI:ActionEnd` (entradas `end`, `cancel`):

```json
{"ops": [
  {"op": "add_node", "id": "$start", "class": "AI:ActionStart"},
  {"op": "add_node", "id": "$log", "class": "Debug:Log"},
  {"op": "add_node", "id": "$end", "class": "AI:ActionEnd"},
  {"op": "link", "from": ["$start", "UserId"], "to": ["$log", "input"]},
  {"op": "link", "from": ["$start", "UserId"], "to": ["$end", "end"]},
  {"op": "arrange"}
]}
```

`Debug:Log` não tem saídas, por isso o `AI:ActionEnd` é ligado direto no `AI:ActionStart`. Em AI Action e Custom Action os nós não podem apontar para uma entidade específica do nível.

### 6.9 Referenciar um objeto do cenário

Editor aberto:

```powershell
python "$fg\fgtool.py" bridge list_objects filter=Spawn limit=20 --project $p
python "$fg\fgtool.py" bridge describe_object object=SpawnPoint-1 --project $p
```

No `add_node`, `"entity"` recebe `"graph"` (a entidade dona do graph), o `guid` devolvido ou o nome (nome exige `--layers` com a pasta `layers` do nível):

`ref.json`:

```json
{"ops": [ {"op": "add_node", "class": "Entity:GetPos", "entity": "SpawnPoint-1", "pos": [0, 300]} ]}
```

```powershell
python "$fg\fgtool.py" apply MM_Example.xml ref.json --layers "<pasta do nível>\layers" --preview ref.html
```

A classe do nó que representa o objeto vem em `flow_node_class` (`entity:<Classe>`). Entre objetos do mesmo prefab use `guid_in_prefab`, não o `guid` da instância.

### 6.10 Criar um objeto no cenário e ligá-lo

`obj.json`:

```json
{"type": "Entity", "class": "Light", "name": "DoorLight", "pos": [512, 530, 34]}
```

```powershell
python "$fg\fgtool.py" bridge add_object --args-file obj.json --project $p      # após aprovação
```

A resposta traz `guid` e `flow_node_class`. Depois, no graph desejado (fluxo 3.1):

```json
{"ops": [
  {"op": "add_node", "id": "$start", "class": "Game:Start", "pos": [0, 0]},
  {"op": "add_node", "id": "$light", "class": "entity:Light", "entity": "<guid devolvido>", "pos": [306, 0]},
  {"op": "link", "from": ["$start", "output"], "to": ["$light", "Enable"]}
]}
```

`add_object` não salva. Salve com `save_graph` (graph de entidade) ou `save_level`. O nome precisa ser único.

### 6.11 Graph de um membro de prefab

Offline, edite a biblioteca do prefab (a camada guarda só a instância):

```powershell
python "$fg\fgtool.py" list lighting_shape_trigger_logic.prefab
python "$fg\fgtool.py" apply lighting_shape_trigger_logic.prefab note.json --entity lighting_shape_trigger_logic/TOD_lighting_trigger --preview pf.html
```

```json
{"ops": [ {"op": "comment", "text": "Time of day lighting logic", "pos": [0, -200]} ]}
```

Pelo editor, use `list_graphs type=entity`: membros de prefab aparecem com o campo `prefab`; selecione pelo `id` (cada instância tem o seu). O XML exportado usa GUIDs relativos ao prefab: não os troque por GUIDs de instância. **A mudança vale para todas as instâncias do prefab**: diga isso ao pedir aprovação.

## 7. Recuperação de erros

| Mensagem | Causa | O que fazer |
| --- | --- | --- |
| `graph 'X' is ambiguous, use one of: ...` | Vários graphs com o mesmo nome | Repita com um dos `id` listados (`tipo:nome` ou `entity:<GUID>`). Na dúvida sobre qual, pergunte. |
| `Entity 'X' is ambiguous, use one of: ...` | Offline, nome repetido | Use `--entity <GUID>` ou `Prefab/Nome`. |
| `graph 'X' not found` / `Entity 'X' not found` | Nome errado ou nível não carregado | `list_graphs` / `list`; `ping` para ver o nível. |
| `... holds several graphs: pass --entity NAME` | Falta o seletor | `list` e `--entity`. |
| `... has no flow graph: pass --create` | Entidade sem graph | `--create`, se a intenção é criar. |
| `X has no input/output Y (...)` | Porta errada | Use um nome da lista mostrada. |
| `Unknown node class X` | Classe fora do catálogo | Confira o nome; para classes novas, `export_node_catalog` e `--catalog`. |
| `the editor kept N of M nodes and K of L links (wrong port names?); the previous graph was restored` | Importação rejeitada | Nada ficou aplicado. Rode `check` com o catálogo atual, corrija e importe de novo. `allow_drop=true` só se o usuário aceitar perder os itens. |
| `unknown class`, `missing or repeated Id`, `needs a <ResizeBorder>`, `black box ...`, `edge ... does not exist` | XML inválido barrado antes de carregar | Corrija o XML pela ferramenta, não à mão. |
| `no editor answered within N s ... The request was withdrawn` | Editor fechado, plugin não carregado, `fg_ai_bridge 0`, modo de jogo, diálogo aberto ou `--project` errado | Conferir esses pontos; pedir ao usuário para fechar o diálogo ou sair do jogo. Pode repetir: nada ficou na fila. |
| `the editor took '...' but gave no answer` | O editor pegou o pedido e ainda pode estar executando | **Não reenvie.** Procure o arquivo de resposta indicado; confira com `list_graphs`/`describe_object` o que foi feito. Depois use `--timeout` maior. |
| `leave game mode before editing flow graphs` | (Python interno) modo de jogo | Sair do jogo. |
| `no level is loaded` | Comando precisa de nível | Pedir para abrir o nível. |
| `a UI Action / module / AI Action / object with this name already exists` | Nome em uso | Outro nome, ou editar o existente se for isso que o usuário quer. |

Voltar atrás: offline, copie o backup impresso sobre o arquivo. No editor, antes de salvar, use desfazer; depois de salvar, importe o `antes.xml` e salve.
