# Lista de Nós do Flow Graph

## Como ler

- São 1241 nós do catálogo, agrupados pelo prefixo da classe (o texto antes do primeiro `:`).
- Cada item traz o nome da classe, o que o nó faz, as entradas e as saídas no formato `nome:Tipo` (nomes de portas como na engine, sem tradução) e, quando conhecida, a fonte `arquivo:linha`. Caminhos relativos partem da raiz da engine.
- A descrição de comportamento vem da leitura do código. Quando não há, usa-se o texto do catálogo; quando não há nenhum dos dois, o item diz que está sem descrição.
- Marcas entre parênteses: *avançado*, *depuração*, *obsoleto* (categoria do nó) e *oculto no menu*.
- O catálogo é uma foto de um projeto carregado: os nós `entity:`, `UI:` e `Module:` dependem do conteúdo desse projeto.
- Além destes, o editor tem `_comment`, `_commentbox`, `_blackbox`, que são elementos visuais do editor e não entram na contagem.

## Índice por categoria

| Categoria | Nós |
|---|---:|
| [Actor](#actor) | 30 |
| [AI](#ai) | 45 |
| [AIAssignments](#aiassignments) | 4 |
| [AISequence](#aisequence) | 16 |
| [Animations](#animations) | 13 |
| [Audio](#audio) | 10 |
| [Camera](#camera) | 5 |
| [CustomAction](#customaction) | 7 |
| [Debug](#debug) | 22 |
| [Dialog](#dialog) | 1 |
| [DynamicResponse](#dynamicresponse) | 5 |
| [Effects](#effects) | 1 |
| [Engine](#engine) | 7 |
| [Entity](#entity) | 43 |
| [Environment](#environment) | 14 |
| [FeatureTest](#featuretest) | 4 |
| [Game](#game) | 23 |
| [GameEntity](#gameentity) | 11 |
| [HUD](#hud) | 8 |
| [Image](#image) | 23 |
| [Input](#input) | 18 |
| [Interpol](#interpol) | 9 |
| [Inventory](#inventory) | 11 |
| [Iterator](#iterator) | 5 |
| [Logic](#logic) | 20 |
| [Material](#material) | 5 |
| [MaterialFX](#materialfx) | 5 |
| [Math](#math) | 48 |
| [Minimap](#minimap) | 3 |
| [Mission](#mission) | 9 |
| [Module](#module) | 8 |
| [Movement](#movement) | 3 |
| [Multiplayer](#multiplayer) | 14 |
| [Particle](#particle) | 2 |
| [Physics](#physics) | 34 |
| [PlayerProfile](#playerprofile) | 2 |
| [Prefab](#prefab) | 2 |
| [Stereo](#stereo) | 2 |
| [String](#string) | 4 |
| [System](#system) | 3 |
| [Time](#time) | 13 |
| [TrackEvent](#trackevent) | 1 |
| [Turret](#turret) | 1 |
| [Vec3](#vec3) | 15 |
| [Vehicle](#vehicle) | 29 |
| [Video](#video) | 2 |
| [VR](#vr) | 7 |
| [Weapon](#weapon) | 12 |
| [Xml](#xml) | 23 |
| [entity:* (nós de classes de entidade)](#entity-nós-de-classes-de-entidade) | 341 |
| [UI:* (nós de interface)](#ui-nós-de-interface) | 298 |
| **Total** | **1241** |

## Actor

- **`Actor:AliveCheck`**  
  Trigger verifica se o ator alvo está vivo: solta Status e dispara Alive ou Dead. Sem ator válido só avisa uma vez no log e não dispara nada.
  - Entradas: `entityId:EntityId`, `Trigger:Any`
  - Saídas: `Status:Bool`, `Alive:Void`, `Dead:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:139`
- **`Actor:Damage`**  
  Trigger causa dano ao ator alvo pelas GameRules: valor absoluto ou, se damage for 0, porcentagem da vida máxima; o próprio ator consta como atirador. Não tem saídas.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `damage:Int`, `damageRelative:Int`, `Position:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:129`
- **`Actor:EnslaveCharacter`** *(avançado)*  
  Enslave escraviza o controlador Mannequin do personagem Slave ao do alvo (animações sincronizadas) no scope context e banco dados; UnEnslave desfaz. Sempre ligue um alvo, pois o código não verifica se ele existe.
  - Entradas: `entityId:EntityId`, `Enslave:Any`, `UnEnslave:Any`, `Slave:EntityId`, `ScopeContext:String`, `DB:String`
  - Saídas: `Success:Void`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryAction/Mannequin/FlowMannequinNodes.cpp:186`
- **`Actor:FacialAnim`**  
  Start carrega e toca uma sequência facial no personagem alvo, na camada escolhida, com loop e exclusividade; Stop para a camada. Só funciona em personagens com o sistema facial; sem saídas.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `Sequence:String`, `Layer:Int`, `Exclusive:Bool`, `Loop:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:294`
- **`Actor:FacialExpression`** *(depuração)*  
  Start aplica uma expressão (effector) no rosto do alvo com peso e fade, substituindo a anterior deste nó; Stop a remove com o mesmo fade. Sem saídas.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `Expression:String`, `Weight:Float`, `FadeTime:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:375`
- **`Actor:GetNearestActor`**  
  Trigger procura o ator com IA mais próximo de CenterPos, filtrando por distância (0 = sem limite), facção e vivo/morto, e solta ID, facção, posição, distância e estado. Se nada for encontrado, nenhuma saída dispara.
  - Entradas: `Trigger:Any`, `CenterPos:Vec3`, `MaxDist:Float`, `Faction:String`, `FactionFilterType:Int`, `DeadAliveFilter:Int`
  - Saídas: `ActorId:EntityId`, `Faction:Int`, `Pos:Vec3`, `Distance:Float`, `Alive:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:1018`
- **`Actor:GrabObject`**  
  grab ou drop chama GrabObject/DropObject no script Lua do ator alvo (throw diz se é arremesso) e solta success e o ID do objeto segurado. Depende de o script do ator ter essas funções.
  - Entradas: `entityId:EntityId`, `objectId:EntityId`, `grab:Any`, `drop:Any`, `throw:Bool`
  - Saídas: `success:Bool`, `grabbedObjId:EntityId`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:262`
- **`Actor:HealthCheck`**  
  Trigger informa em InRange se a vida do ator alvo está entre MinHealth e MaxHealth, inclusive.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `MinHealth:Float`, `MaxHealth:Float`
  - Saídas: `InRange:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:453`
- **`Actor:HealthGet`**  
  Trigger solta a vida atual do ator alvo.
  - Entradas: `entityId:EntityId`, `Trigger:Any`
  - Saídas: `Health:Int`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:348`
- **`Actor:HealthSet`**  
  Trigger define a vida do ator alvo e solta o valor resultante (limitado pela vida máxima). É ignorado, sem saída, se o ator estiver morto.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Value:Float`
  - Saídas: `Health:Float`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:398`
- **`Actor:KillInfo`** *(avançado)*  
  Com Enable verdadeiro, avisa cada morte de ator, opcionalmente filtrada por KillerId e VictimId (0 = qualquer): dispara Kill, se foi por colisão, e os IDs.
  - Entradas: `Enable:Bool`, `KillerId:EntityId`, `VictimId:EntityId`
  - Saídas: `Kill:Void`, `CollisionKill:Bool`, `KillerId:EntityId`, `VictimId:EntityId`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:1195`
- **`Actor:KillPlayer`**  
  Kill aplica um dano enorme no jogador local (duas vezes no single player, para furar a proteção). Não tem saídas.
  - Entradas: `Kill:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:803`
- **`Actor:LocalPlayer`**  
  Solta o entityId do jogador local na inicialização do grafo (ou no frame seguinte, se ainda não existir) e novamente quando update é ativado.
  - Entradas: `update:Any`
  - Saídas: `entityId:EntityId`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:20`
- **`Actor:LocalPlayerMovementParameter`** *(avançado)*  
  Set altera altura do pulo e velocidades (em pé, agachado, nadando) do ator alvo, ignorando valores 0; Get devolve os valores atuais apenas se o alvo for o jogador.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Get:Any`, `JumpHeight:Float`, `WalkSpeed:Float`, `CrouchSpeed:Float`, `SwimSpeed:Float`
  - Saídas: `JumpHeight:Float`, `WalkSpeed:Float`, `CrouchSpeed:Float`, `SwimSpeed:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:1484`
- **`Actor:OnDeath`**  
  Depois de enable, informa vítima e matador a cada morte registrada pelas GameRules, podendo filtrar pela classe de munição; o alvo do nó não filtra. Várias mortes no mesmo frame saem uma por frame.
  - Entradas: `enable:Any`, `disable:Any`, `Ammo:String`
  - Saídas: `victim:EntityId`, `killer:EntityId`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1377`
- **`Actor:PlayerCinematicControl`**  
  Liga restrições no jogador local para cenas: guardar ou abaixar arma, restringir movimento (sem sprint nem ataque corpo a corpo; não trava o andar), andar a 50% e modo tutorial (só abaixa a arma); LowerWeapon também restringe o movimento. Valem até ResetAll.
  - Entradas: `HolsterWeapon:Any`, `LowerWeapon:Any`, `RestrictMovement:Any`, `RestrictToWalk:Any`, `TutorialMode:Any`, `ResetAll:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:605`
- **`Actor:PlayerDropObject`**  
  DropIt faz o jogador local soltar o objeto se estiver no modo pegar-e-arremessar. Sem saídas.
  - Entradas: `DropIt:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:963`
- **`Actor:PlayerInteractiveAnimation`**  
  Play inicia no jogador local a ação interativa pelo nome e dispara Done quando o jogo a considera concluída.
  - Entradas: `Play:Any`, `InteractionName:String`
  - Saídas: `Done:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:528`
- **`Actor:PlayerIsInAir`**  
  Trigger informa se o jogador local está no ar ou em queda livre: Status e o pulso InAir ou NotInAir.
  - Entradas: `Trigger:Any`
  - Saídas: `Status:Bool`, `InAir:Void`, `NotInAir:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:224`
- **`Actor:PlayerKnockDown`**  
  KnockDown derruba o jogador local com o impulso para trás informado. Sem saídas.
  - Entradas: `KnockDown:Any`, `Impulse:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:472`
- **`Actor:PlayerLink`** *(obsoleto)*  
  Link prende o jogador local à entidade Target (DrawPlayer -1 esconde, 1 mostra); Unlink solta, opcionalmente mantendo a transformação. Dispara Linked ou Unlinked.
  - Entradas: `Link:Any`, `Unlink:Any`, `Target:EntityId`, `DrawPlayer:Int`, `KeepTransfromDetach:Bool`
  - Saídas: `Linked:Void`, `Unlinked:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowPlayerStagingNode.cpp:11`
- **`Actor:PlayerLookAt`**  
  Enable faz a visão do jogador local girar para a entidade alvo no tempo dado (Force obriga); Disable libera.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Force:Bool`, `InterpolationTime:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:726`
- **`Actor:PlayerOnPickUpAmmo`**  
  Depois de enable, dispara picked quando o jogador local pega munição do chão; Ammo vazio aceita qualquer tipo.
  - Entradas: `enable:Any`, `disable:Any`, `Ammo:String`
  - Saídas: `picked:Any`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1239`
- **`Actor:PlayerStumble`**  
  Enable liga no jogador local um cambaleio (balanço periódico com força, amortecimento e aleatoriedade); Disable desliga. Sem saídas.
  - Entradas: `Enable:Any`, `Disable:Any`, `MinDamping:Float`, `MaxDamping:Float`, `PeriodicTime:Float`, `StrengthX:Float`, `StrengthY:Float`, `Randomness:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowPlayerStumble.cpp:9`
- **`Actor:PlayMannequinFragment`** *(avançado)*  
  Play enfileira um fragmento Mannequin no ator alvo com tags (separadas por +) e prioridade; Pause, Resume e ForceFinish controlam. Success significa apenas que o comando foi aceito, não que a animação terminou.
  - Entradas: `entityId:EntityId`, `Play:Any`, `Fragment:String`, `Tags:String`, `Priority:Int`, `Pause:Any`, `Resume:Any`, `ForceFinishLastQueued:Any`
  - Saídas: `Success:Void`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryAction/Mannequin/FlowMannequinNodes.cpp:13`
- **`Actor:ProcClipEventListener`** *(avançado)*  
  Start passa a ouvir os procedural clips FlowGraphEvent das animações Mannequin do alvo e solta o nome de cada evento que contenha o texto de Filter. Exige alvo válido.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `Filter:String`
  - Saídas: `Event:String`
  - Fonte: `Code/CryEngine/CryAction/Mannequin/FlowMannequinNodes.cpp:376`
- **`Actor:RagdollizeCharacter`** *(avançado)*  
  Ragdollize transforma o ator em ragdoll com impulsos aleatórios entre os mínimos e máximos; Unragdollize o levanta se não estiver morto (IA é revivida como em um spawn). A entrada ImpulseOrigin não é lida pelo código.
  - Entradas: `entityId:EntityId`, `Ragdollize:Any`, `ImpulseMin:Vec3`, `ImpulseMax:Vec3`, `AngImpulseMin:Vec3`, `AngImpulseMax:Vec3`, `ImpulseOrigin:Vec3`, `Unragdollize:Any`
  - Saídas: `OnRagdollize:Void`, `UnRagdollize:Void`, `Impulse:Vec3`, `AngImpulse:Vec3`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:1332`
- **`Actor:Sensor`**  
  Enable passa a relatar eventos do ator alvo (veículo, itens, postura, pulo, morte, vida, água etc.); Get solta o estado atual e Disable para. Só funciona se o alvo for um jogador.
  - Entradas: `entityId:EntityId`, `Get:Any`, `Enable:Any`, `Disable:Any`
  - Saídas: `EnterVehicle:EntityId`, `ExitVehicle:EntityId`, `SeatChange:Int`, `ItemPickedUp:EntityId`, `ItemDropped:EntityId`, `ItemUsed:EntityId`, `NPCGrabbed:EntityId`, `NPCThrown:EntityId`, `ObjectGrabbed:EntityId`, `ObjectThrown:EntityId`, `StanceChanged:Int`, `Jump:Int`, `Sprint:Int`, `SpecialMove:Int`, `OnDeath:Int`, `OnRevive:Int`, `OnEnterSpecator:Int`, `OnLeaveSpecator:Bool`, `OnHealthChange:Int`, `OnSprintStaminaChange:Float`, `OnToggleThirdPerson:Bool`, `MaxHealth:Int`, `IsInWater:Bool`, `IsHeadUnderwater:Bool`, `OxygenLevel:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:34`
- **`Actor:SetPlayerModel`**  
  Set troca o modelo do jogador local, refaz a física e dispara Set ou Fail. O modelo é pré-carregado na inicialização do grafo a partir do valor de Model.
  - Entradas: `Set:Any`, `Model:String`
  - Saídas: `Set:Bool`, `Fail:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:865`
- **`Actor:VisualDetector`**  
  enable transforma a entidade alvo em observador no VisionMap e avisa seenEntity quando ela vê o que procura (cone e alcance) e notSeen quando perde de vista. observerFOV é o meio-ângulo do cone, em graus.
  - Entradas: `entityId:EntityId`, `enable:Any`, `disable:Any`, `observerFOV:Float`, `sightRange:Float`, `entityToLookFor:EntityId`
  - Saídas: `seenEntity:EntityId`, `notSeen:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1016`

## AI

- **`AI:ActionAbort`**  
  Só funciona dentro de um grafo de AI Action: quando a ação é abortada, solta UserId e ObjectId uma única vez, para fazer a limpeza. A entrada Abort aborta a ação em andamento.
  - Entradas: `Abort:Any`
  - Saídas: `UserId:EntityId`, `ObjectId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1046`
- **`AI:ActionEnd`**  
  Encerra a AI Action dona do grafo: end termina normalmente e cancel cancela. Fora de um grafo de AI Action não faz nada.
  - Entradas: `end:Any`, `cancel:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1002`
- **`AI:ActionStart`**  
  Nó inicial de um grafo de AI Action: na primeira atualização após a inicialização solta o usuário (UserId) e o objeto (ObjectId) da ação. Position sai sempre zerada e só dispara se o usuário tiver IA; UserId e ObjectId saem mesmo sem isso.
  - Entradas: nenhuma
  - Saídas: `UserId:EntityId`, `ObjectId:EntityId`, `Position:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:930`
- **`AI:ActiveCount`**  
  Recalcula a cada frame quantas IAs (não jogadores) estão ativas e vivas e quantas delas são hostis ao jogador local. As saídas Total e Enemy disparam só quando o número muda.
  - Entradas: nenhuma
  - Saídas: `Total:Int`, `Enemy:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:74`
- **`AI:ActiveCountInFaction`**  
  Conta a cada frame os atores ativos e vivos da facção, podendo incluir jogadores humanos. Count dispara todo frame e CountChanged só quando muda; facção e opção são lidas apenas na inicialização do grafo.
  - Entradas: `Faction:String`, `IncludeHumanPlayers:Bool`
  - Saídas: `Count:Int`, `CountChanged:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:203`
- **`AI:ActiveCountMonitor`**  
  Start verifica imediatamente o número de IAs ativas: abaixo de MaxActiveAIs dispara SlotsFree e para; senão dispara SlotsFull e, com Loop, repete a cada LoopPeriod segundos. Stop interrompe; serve para controlar ondas de spawn.
  - Entradas: `Start:Any`, `Stop:Any`, `MaxActiveAIs:Int`, `Loop:Bool`, `LoopPeriod:Float`
  - Saídas: `SlotsFree:Void`, `SlotsFull:Void`, `CurrentActiveAIs:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:322`
- **`AI:AIAwarenessToPlayer`**  
  Enquanto Enabled for verdadeiro, escuta o sistema do jogo e solta o valor de percepção dos inimigos sobre o jogador sempre que ele muda. Green, yellow (1 a 50) ou red (acima de 50) disparam só quando a faixa muda. Depende do GameSDK e do jogo rodando.
  - Entradas: `Enabled:Bool`
  - Saídas: `Awareness:Int`, `green:Void`, `yellow:Void`, `red:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/AINodes.cpp:177`
- **`AI:AIGlobalPerceptionScaling`**  
  Enable multiplica globalmente a visão e a audição das IAs (valores limitados de 0 a 1), filtrando por todas, inimigas, amigas ou uma facção; Disable desfaz. Enabled e Disabled vêm de um aviso global, então disparam mesmo quando outro nó fez a mudança.
  - Entradas: `Enable:Any`, `Disable:Any`, `AudioScale:Float`, `VisualScale:Float`, `FilterAI:Int`, `Faction:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2201`
- **`AI:AlertMe`**  
  Ao receber sink, envia à IA alvo o sinal interno de "ficar alerta". Não tem saídas, pode ser reutilizado e, pela checagem padrão, é cancelado se o agente já estiver alerta em um grafo de entidade.
  - Entradas: `entityId:EntityId`, `sink:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.h:187`
- **`AI:AlertnessState`**  
  Informa o nível de alerta das IAs (todas, inimigas, amigas ou de uma facção) quando muda (com Enabled) ou quando Check é ativado. Solta o número e um dos pulsos green, orange ou red.
  - Entradas: `FilterAI:Int`, `Faction:String`, `Enabled:Bool`, `Check:Any`
  - Saídas: `alertness:Int`, `green:Void`, `orange:Void`, `red:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/AINodes.cpp:313`
- **`AI:AttentionTarget`**  
  Enquanto Active, lê a cada frame o alvo de atenção da IA alvo e solta a posição e o entityId (0 se não for agente nem jogador). Sem alvo, solta entityId 0 e dispara none.
  - Entradas: `entityId:EntityId`, `Active:Bool`
  - Saídas: `pos:Vec3`, `entityId:EntityId`, `none:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1121`
- **`AI:AutoDisable`**  
  Controla a economia de atualização da IA alvo: ON permite que ela seja desativada automaticamente e OFF força atualização permanente. Os nomes das entradas são em relação ao auto-disable, não à IA.
  - Entradas: `entityId:EntityId`, `ON:Any`, `OFF:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1422`
- **`AI:BattleFrontControl`** *(avançado)*  
  Activate fixa na posição dada a linha de frente do grupo, controlada pelo designer; enquanto ativo, mudar Position move a frente e Deactivate devolve o controle. O grupo precisa existir no módulo BattleFront do GameSDK.
  - Entradas: `Group:Int`, `Position:Vec3`, `Activate:Any`, `Deactivate:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AINodes.cpp:32`
- **`AI:BehaviorTree`**  
  Reset reinicia a árvore de comportamento modular da IA alvo. Done dispara mesmo que a entidade não seja IA (só gera um aviso).
  - Entradas: `entityId:EntityId`, `Reset:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2598`
- **`AI:BodyCount`**  
  Depois de Enable, conta toda morte de ator com IA (Total) e as dos hostis ao jogador (Enemy), atualizando a cada morte. Disable para de escutar e Reset zera; precisa do jogo rodando (GameRules).
  - Entradas: `Enable:Any`, `Disable:Any`, `Reset:Any`
  - Saídas: `Total:Int`, `Enemy:Int`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorNodes.cpp:19`
- **`AI:Communication`**  
  Start toca uma comunicação (fala/animação) da configuração da IA alvo no canal escolhido; Stop interrompe. Done dispara logo após a tentativa de início (ou ao parar), e Finished só quando a comunicação termina; Fail se a IA não conseguir tocar.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `Communication:String`, `Channel:String`, `ContextExpirity:Float`, `SkipSound:Bool`, `SkipAnim:Bool`, `TargetId:EntityId`, `TargetPos:Vec3`
  - Saídas: `Done:Void`, `Started:EntityId`, `Stopped:EntityId`, `Finished:EntityId`, `Fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1891`
- **`AI:Corpses`**  
  CleanCorpses remove de uma vez todos os cadáveres controlados pelo gerenciador de corpos do GameSDK. Não tem saídas.
  - Entradas: `CleanCorpses:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AINodes.cpp:506`
- **`AI:EventListener`** *(avançado)*  
  Registra na inicialização uma área que ouve estímulos de IA (som, colisão, impacto de bala, explosão) e dispara a saída correspondente quando a intensidade, atenuada pela distância, passa do limiar. Limiar 0 desliga aquele tipo.
  - Entradas: `Pos:Vec3`, `Radius:Float`, `ThresholdSound:Float`, `ThresholdCollision:Float`, `ThresholdBullet:Float`, `ThresholdExplosion:Float`
  - Saídas: `Sound:Void`, `Collision:Void`, `Bullet:Void`, `Explosion:Void`
  - Fonte: `Code/CryPlugins/CryPerceptionSystem/Module/PerceptionFlowNodes.cpp:95`
- **`AI:Execute`**  
  No sink, manda a IA alvo executar a ação de smart object indicada usando objectId; done/succeed disparam quando o goal pipe termina e done/fail se falhar ou for cancelado. Falha se o alerta do agente for maior que maxAlertness; cancel aborta a ação.
  - Entradas: `entityId:EntityId`, `sink:Any`, `cancel:Any`, `objectId:EntityId`, `soaction_action:String`, `maxAlertness:Int`, `HighPriority:Bool`, `Force:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:1025`
- **`AI:Faction`**  
  Apenas repassa o nome da facção para a saída quando Trigger é ativado; serve para escolher a facção em uma lista e evitar erro de digitação.
  - Entradas: `Trigger:Any`, `Faction:String`
  - Saídas: `Faction:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2534`
- **`AI:FactionReaction`**  
  Get lê e Set altera como a facção Source reage à facção Target; dispara Neutral, Friendly ou Hostile conforme o resultado. Set muda o mapa de facções global e a relação vale só no sentido Source para Target.
  - Entradas: `Source:String`, `Target:String`, `Reaction:Int`, `Get:Any`, `Set:Any`
  - Saídas: `Neutral:Bool`, `Friendly:Bool`, `Hostile:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1560`
- **`AI:GroupAlertness`**  
  A cada frame calcula o maior nível de alerta entre os membros ativos do grupo e, quando muda, solta o valor e o pulso green, orange ou red. playerSighted dispara uma única vez quando o alerta é 2 e alguém do grupo vê o jogador.
  - Entradas: `groupID:Int`
  - Saídas: `alertness:Int`, `green:Void`, `orange:Void`, `red:Void`, `playerSighted:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:555`
- **`AI:GroupCount`**  
  Acompanha a cada frame o número de membros do grupo e solta count quando muda. empty só dispara quando a contagem cai até zero, não se o grupo já começar vazio.
  - Entradas: `groupID:Int`
  - Saídas: `count:Int`, `empty:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:847`
- **`AI:GroupIDGet`**  
  Mostra o ID de grupo da IA alvo quando o alvo é definido e sempre que ele mudar. A entrada sink grava no agente o valor de groupID, portanto o nó também altera o grupo.
  - Entradas: `entityId:EntityId`, `sink:Any`, `groupID:Int`
  - Saídas: `groupID:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:751`
- **`AI:GroupIDSet`** *(avançado)*  
  No sink, move todos os membros do grupo fromID para toID e envia a eles o sinal de mudança de grupo. Com enableFromGroup, ativa antes as entidades (evento Enable do script); não tem saídas.
  - Entradas: `sink:Any`, `fromID:Int`, `toID:Int`, `enableFromGroup:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:678`
- **`AI:IgnoreState`**  
  Ignore marca a IA alvo para ser ignorada pelas outras (e ignorar), Hostile remove essa marca e ResetPerception apaga o que ela percebeu.
  - Entradas: `entityId:EntityId`, `Hostile:Any`, `Ignore:Any`, `ResetPerception:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1483`
- **`AI:IsAliveCheck`**  
  Trigger testa até 8 atores e compacta os vivos nas saídas Alive_0 em diante, zerando as restantes, com o total em AliveCount. A posição de saída não corresponde à entrada de mesmo número.
  - Entradas: `Trigger:Any`, `Actor_0:EntityId`, `Actor_1:EntityId`, `Actor_2:EntityId`, `Actor_3:EntityId`, `Actor_4:EntityId`, `Actor_5:EntityId`, `Actor_6:EntityId`, `Actor_7:EntityId`
  - Saídas: `AliveCount:Int`, `Alive_0:EntityId`, `Alive_1:EntityId`, `Alive_2:EntityId`, `Alive_3:EntityId`, `Alive_4:EntityId`, `Alive_5:EntityId`, `Alive_6:EntityId`, `Alive_7:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2107`
- **`AI:LookAt`**  
  Faz a IA alvo olhar para uma posição, direção ou entidade (acompanhando-a) por Duration segundos; Duration 0 termina assim que o olhar é alcançado. Sem nenhum alvo, reseta o olhar; termina em done/succeed, ou done/fail se cancelado.
  - Entradas: `entityId:EntityId`, `sink:Any`, `cancel:Any`, `pos:Vec3`, `Direction:Vec3`, `objectId:EntityId`, `Duration:Float`, `Force:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:1214`
- **`AI:NavCostFactor`**  
  Não altera nada na navegação: o código real está comentado e o nó só dispara Done. Não usar.
  - Entradas: `sink:Any`, `Factor:Float`, `NavModifierName:String`
  - Saídas: `Done:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1826`
- **`AI:ObjectDrop`**  
  Envia à IA alvo o sinal para largar o objeto que carrega, com o impulso informado. Só conclui (done/succeed) se o comportamento da IA responder ao sinal.
  - Entradas: `entityId:EntityId`, `sink:Any`, `cancel:Any`, `impulse:Vec3`, `Force:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:1562`
- **`AI:ObjectUse`**  
  Envia à IA alvo o sinal para usar o objeto objectId e espera o goal pipe terminar (done/succeed) ou falhar. Depende de o comportamento da IA tratar o sinal.
  - Entradas: `entityId:EntityId`, `sink:Any`, `cancel:Any`, `objectId:EntityId`, `Force:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:1611`
- **`AI:PerceptionScale`**  
  Trigger ajusta os multiplicadores individuais de visão (Scale) e audição (Audio) da IA alvo. Não tem saídas.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Scale:Float`, `Audio:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1749`
- **`AI:PerceptionState`** *(avançado)*  
  Enable ou Disable liga e desliga a percepção do agente alvo no sistema de percepção; Reset limpa o que foi percebido. Cuidado: o código não verifica se a entidade tem IA, então um alvo sem IA pode derrubar o programa.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Reset:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryPlugins/CryPerceptionSystem/Module/PerceptionFlowNodes.cpp:15`
- **`AI:RadioChatter`**  
  Set ou Enable define o som de conversa de rádio das IAs e o intervalo de silêncio (valores negativos ou som vazio voltam ao padrão); Enable e Disable ligam e desligam o módulo inteiro. Específico do GameSDK.
  - Entradas: `Set:Any`, `Enable:Any`, `Disable:Any`, `sound_Sound:String`, `SilenceDurationMin:Float`, `SilenceDurationMax:Float`
  - Saídas: `Set:Any`, `Enabled:Any`, `Disabled:Any`
  - Fonte: `Code/GameSDK/GameDll/AI/RadioChatter/RadioChatterFlowNode.cpp:9`
- **`AI:RegenerateMNM`**  
  Start marca a caixa entre Min e Max como alterada para o sistema de navegação refazer o MNM daquela região, na ativação final do frame. Não tem saída de conclusão e exige o sistema de IA ligado.
  - Entradas: `Start:Any`, `Min:Vec3`, `Max:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2470`
- **`AI:RequestReinforcementReadability`**  
  Trigger envia ao grupo um sinal para os agentes encenarem o pedido de reforço (não cria reforços) e dispara Done se o grupo tiver membro. Há um bug de clonagem: em grafos clonados o nó vira um AI:SetCommunicationVariable.
  - Entradas: `Trigger:Any`, `GroupId:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2403`
- **`AI:SetCommunicationVariable`**  
  Set grava um valor booleano em uma variável global do gerenciador de comunicação, usada nas condições das falas. Não tem saídas.
  - Entradas: `Set:Any`, `communicationVariable_VariableName:String`, `VariableValue:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:2343`
- **`AI:SetFaction`**  
  Set troca a facção da IA alvo pela escolhida ou, com SetToDefault, pela esFaction das propriedades Lua da entidade. Não tem saídas.
  - Entradas: `entityId:EntityId`, `Faction:String`, `SetToDefault:Bool`, `Set:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1668`
- **`AI:SetState`** *(avançado)*  
  No sink, grava o estado de smart object informado na entidade alvo e dispara done e succeed logo em seguida. Pela checagem padrão, falha se o agente estiver alerta em um grafo de entidade.
  - Entradas: `entityId:EntityId`, `sink:Any`, `sostate_State:String`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:1164`
- **`AI:SetTurretFaction`**  
  Set troca a facção de uma torreta (classes Turret, AutoTurret ou HumanTurret). Qualquer outra entidade só gera erro no log.
  - Entradas: `entityId:EntityId`, `Faction:String`, `Set:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AINodes.cpp:98`
- **`AI:ShapeState`** *(avançado)*  
  enable ou disable ativa ou desativa a AI shape pelo nome. Não tem saídas.
  - Entradas: `enable:Any`, `disable:Any`, `ShapeName:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1872`
- **`AI:Signal`**  
  No sink, envia à IA alvo um sinal com o texto e os dados extras, mais um sinal ACT_DUMMY com o ID do goal pipe: succeed quando esse goal pipe termina, fail se for descartado; só conclui se os scripts de IA tratarem o ACT_DUMMY. Force ignora a checagem de alerta; no jogador conclui na hora.
  - Entradas: `entityId:EntityId`, `sink:Any`, `signal:String`, `posValue:Vec3`, `posValue2:Vec3`, `iValue:Int`, `fValue:Float`, `sValue:String`, `id:EntityId`, `Force:Bool`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:952`
- **`AI:SmartObjectEvent`**  
  Trigger dispara um evento de smart object, opcionalmente limitado a um usuário e um objeto. Se alguma regra casar, solta userId, objectId e ruleName; senão, noRule.
  - Entradas: `soevent_event:String`, `trigger:Any`, `userId:EntityId`, `objectId:EntityId`
  - Saídas: `userId:EntityId`, `objectId:EntityId`, `ruleName:Void`, `noRule:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1340`
- **`AI:SmartObjectHelper`**  
  Calcula posição, frente e cima (no mundo) de um helper de smart object na entidade alvo. Recalcula quando o alvo é definido ou se move; mudar só a classe ou o helper não recalcula.
  - Entradas: `entityId:EntityId`, `soclass_class:String`, `sonavhelper_helper:String`
  - Saídas: `pos:Vec3`, `fwd:Vec3`, `up:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAI.cpp:1216`
- **`AI:Stance`**  
  No sink, muda a postura da IA alvo (deitado, agachado, combate, combate alerta, relaxado, furtivo) e dispara done e succeed imediatamente, sem esperar a animação.
  - Entradas: `entityId:EntityId`, `sink:Any`, `stance:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeAIAction.cpp:1462`

## AIAssignments

- **`AIAssignments:Clear`**  
  Set chama SetAssignment no script Lua da entidade alvo para remover a tarefa atual. Só tem efeito se o script da entidade implementar essa função; não há saídas.
  - Entradas: `entityId:EntityId`, `Set:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AIAssignmentNodes.h:27`
- **`AIAssignments:CombatMove`**  
  Set atribui à entidade alvo a tarefa de avançar em combate até Position, com ou sem cobertura, via SetAssignment do script Lua. Não informa conclusão.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Position:Vec3`, `UseCover:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AIAssignmentNodes.h:93`
- **`AIAssignments:DefendArea`**  
  Set atribui à entidade alvo a tarefa de defender a área (posição e raio inteiro) via SetAssignment do script Lua. Não informa conclusão.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Position:Vec3`, `Radius:Int`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AIAssignmentNodes.h:47`
- **`AIAssignments:HoldPosition`**  
  Set atribui à entidade alvo a tarefa de manter posição, com raio, direção e uso de cobertura, via SetAssignment do script Lua. Não informa conclusão.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Position:Vec3`, `Radius:Int`, `Direction:Vec3`, `UseCover:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AIAssignmentNodes.h:69`

## AISequence

- **`AISequence:Animation`**  
  Dentro de uma sequência, leva a IA até o ponto (entidade ou posição/direção) e toca a animação com posicionamento exato, uma vez (OneShot) ou em loop. Done sai quando o movimento/animação conclui ou em Stop; se não houver caminho, a IA é teleportada.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `animstateEx_Animation:String`, `DestinationEntity:EntityId`, `Position:Vec3`, `Direction:Vec3`, `Speed:Int`, `Stance:Int`, `OneShot:Bool`, `StartRadius:Float`, `DirectionTolerance:Float`, `LoopDuration:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:617`
- **`AISequence:ApproachAndEnterVehicle`**  
  Dentro de uma sequência, a IA anda até o assento e entra no veículo (Fast teleporta; o jogador entra direto; sem caminho, teleporta). Done sai quando o passageiro entra e também quando falha (veículo, assento ou tripulação hostil), cancelando a sequência.
  - Entradas: `entityId:EntityId`, `Start:Any`, `VehicleId:EntityId`, `SeatNumber:String`, `Speed:Int`, `Stance:Int`, `Fast:Bool`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowNodesAIActionSequence.cpp:180`
- **`AISequence:Bookmark`**  
  Set grava este ponto como retomada da sequência e dispara Link na hora. Se a sequência interrompida for retomada, ela recomeça daqui em vez do início.
  - Entradas: `entityId:EntityId`, `Set:Any`
  - Saídas: `Link:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:221`
- **`AISequence:End`**  
  End cancela e remove a sequência, devolvendo o controle ao comportamento normal da IA, e dispara Done. Sem sequência atribuída só gera aviso.
  - Entradas: `entityId:EntityId`, `End:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:173`
- **`AISequence:HoldFormation`**  
  Start cria a formação informada no agente da sequência, que passa a ser o líder, e dispara Done na hora. Precisa estar ligado a um AISequence:Start.
  - Entradas: `entityId:EntityId`, `Start:Any`, `formation_FormationName:String`
  - Saídas: `Done:EntityId`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:1063`
- **`AISequence:JoinFormation`**  
  Start manda a IA alvo entrar na formação do líder LeaderId e dispara Done imediatamente com verdadeiro ou falso conforme o sinal tenha sido enviado, sem esperar ela chegar.
  - Entradas: `entityId:EntityId`, `Start:Any`, `LeaderId:EntityId`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:1118`
- **`AISequence:Move`**  
  Dentro de uma sequência, move a IA até a entidade ou posição com a velocidade e postura escolhidas; Done sai ao chegar ou ao entrar no raio EndDistance. Se o caminho falhar, ela é teleportada e a sequência segue.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Speed:Int`, `Stance:Int`, `DestinationEntity:EntityId`, `Position:Vec3`, `Direction:Vec3`, `EndDistance:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:333`
- **`AISequence:MoveAlongPath`**  
  Faz a IA seguir o AI Path com o nome dado, dentro de uma sequência, e dispara Done no fim. Se falhar, ela é teleportada para o último ponto do caminho.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Speed:Int`, `Stance:Int`, `PathName:String`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:487`
- **`AISequence:Shoot`**  
  Faz a IA atirar de forma forçada na entidade ou posição por Duration segundos (sai da postura relaxada se preciso) e dispara Done. Com Duration 0 ou negativa termina quase de imediato sem desligar explicitamente o modo de tiro.
  - Entradas: `entityId:EntityId`, `Start:Any`, `TargetEntity:EntityId`, `TargetPosition:Vec3`, `Duration:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:930`
- **`AISequence:Stance`**  
  Dentro de uma sequência, define a postura do corpo da IA com o valor de Stance e dispara Done imediatamente, sem esperar a transição.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stance:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:1190`
- **`AISequence:Start`**  
  Um frame depois de Start, registra a sequência para a IA alvo (cancelando outra ativa) e dispara Link quando a árvore de comportamento assumir ExecuteSequence. Só aceita nós compatíveis até o End; Interruptible e ResumeAfterInterruption definem o que ocorre em interrupções.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Interruptible:Bool`, `ResumeAfterInterruption:Bool`
  - Saídas: `Link:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:77`
- **`AISequence:VehicleRotateTurret`**  
  Dentro de uma sequência, gira a torreta do assento em que a IA está para mirar AimPos e dispara Done quando o erro fica abaixo dos limiares. Se ela não estiver em veículo com torreta, cancela a sequência (Done também dispara).
  - Entradas: `entityId:EntityId`, `Start:Any`, `AimPos:Vec3`, `ThresholdPitch:Float`, `ThresholdYaw:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowNodesAIActionSequence.cpp:517`
- **`AISequence:Wait`**  
  Dentro de uma sequência, espera Time segundos e dispara Done.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Time:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAISystem/Sequence/SequenceFlowNodes.cpp:855`
- **`AISequence:WeaponDraw`**  
  Dentro de uma sequência, faz o ator sacar a arma guardada (opcionalmente sem animação) e dispara Done na hora.
  - Entradas: `entityId:EntityId`, `Start:Any`, `SkipDrawAnimation:Bool`
  - Saídas: `Done:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesAIActionSequence.cpp:121`
- **`AISequence:WeaponDrawFromInventory`**  
  Dentro de uma sequência, seleciona no inventário do ator a arma com o nome dado e dispara Done na hora, mesmo que ele não possua essa arma.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Weapon:String`
  - Saídas: `Done:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesAIActionSequence.cpp:383`
- **`AISequence:WeaponHolster`**  
  Dentro de uma sequência, faz o ator guardar a arma (opcionalmente sem animação) e dispara Done na hora.
  - Entradas: `entityId:EntityId`, `Start:Any`, `SkipHolsterAnimation:Bool`
  - Saídas: `Done:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesAIActionSequence.cpp:252`

## Animations

- **`Animations:AnimationEventListener`**  
  Enable faz o nó escutar no personagem alvo o evento de animação EventName (sem diferenciar maiúsculas) e disparar EventTriggered quando ele ocorre. Com Once ligado (padrão) desativa sozinho após o primeiro evento; Disable para a escuta.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `EventName:String`, `Once:Bool`
  - Saídas: `Enabled:Void`, `Disabled:Void`, `EventTriggered:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/AnimationEventListenerNode.cpp:193`
- **`Animations:AttachmentControl`** *(avançado)*  
  Show/Hide mostra ou esconde um attachment (por nome) do personagem no slot 0 do alvo e dispara Shown ou Hidden. Se o alvo, o personagem ou o attachment não existirem, não faz nada e nenhuma saída dispara.
  - Entradas: `entityId:EntityId`, `Attachment:String`, `Show:Any`, `Hide:Any`
  - Saídas: `Shown:Void`, `Hidden:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1704`
- **`Animations:BoneInfo`**  
  Lê posição e rotação (local e mundo) de um osso do personagem alvo: a cada frame enquanto Enabled for verdadeiro (padrão), ou uma vez por Get quando Enabled for falso. Atenção: a saída é calculada pelo nome do osso, e BoneId é ignorado nela.
  - Entradas: `entityId:EntityId`, `bone_BoneName:String`, `BoneId:Int`, `Enabled:Bool`, `Get:Any`
  - Saídas: `LocalPos:Vec3`, `LocalRot:Vec3`, `WorldPos:Vec3`, `WorldRot:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1694`
- **`Animations:CheckAnimPlaying`**  
  Check consulta uma vez (ou CheckAlways a cada frame) se a animação informada está tocando na camada escolhida do personagem alvo. Responde por Playing (e junto TopOfStack, se for a do topo da pilha) ou NotPlaying.
  - Entradas: `entityId:EntityId`, `Check:Any`, `CheckAlways:Bool`, `anim_Animation:String`, `Layer:Int`
  - Saídas: `Playing:Void`, `NotPlaying:Void`, `TopOfStack:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1696`
- **`Animations:CooperativeAnimation`**  
  Start inicia uma animação cooperativa alinhada entre até 4 atores (Entity_01 é obrigatório e todos precisam ser atores, não entidades comuns); Stop interrompe. Finished_0X dispara quando cada ator termina e Done quando todos terminam; com um só ator, só funciona se Alignment for a posição do primeiro ator.
  - Entradas: `Start:Any`, `Stop:Any`, `Loop:Bool`, `ForceStart:Bool`, `AdjustToTerrain:Bool`, `IgnoreCharactersDeath:Bool`, `NoCollisionBetween:Bool`, `Location:Vec3`, `Rotation:Vec3`, `Alignment:Int`, `Entity_01:EntityId`, `AnimationName_01:String`, `SlideDuration_01:Float`, `HorizPhysics1:Bool`, `Entity_02:EntityId`, `AnimationName_02:String`, `SlideDuration_02:Float`, `HorizPhysics2:Bool`, `Entity_03:EntityId`, `AnimationName_03:String`, `SlideDuration_03:Float`, `HorizPhysics3:Bool`, `Entity_04:EntityId`, `AnimationName_04:String`, `SlideDuration_04:Float`, `HorizPhysics4:Bool`
  - Saídas: `Finished_01:Void`, `Finished_02:Void`, `Finished_03:Void`, `Finished_04:Void`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1697`
- **`Animations:LookAt`** *(avançado)*  
  Start faz o personagem alvo olhar a cada frame para a entidade Target, para TargetPos ou para o olho do jogador (LookAtPlayer), dentro de FieldOfView; Stop desliga o look IK. A porta Blending não é usada pelo código e não há saídas.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `FieldOfView:Float`, `Blending:Float`, `Target:EntityId`, `TargetPos:Vec3`, `LookAtPlayer:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1698`
- **`Animations:NoAiming`** *(avançado)*  
  Ao ser ativado, pede ao controlador de movimento do personagem alvo que pare de mirar e dispara Done na mesma hora. Só faz efeito em entidades com controlador de movimento (atores/IA), mas Done dispara mesmo sem alvo.
  - Entradas: `entityId:EntityId`, `Enable:Void`
  - Saídas: `Done:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1701`
- **`Animations:PlayAnimation`**  
  Start toca uma animação no personagem (slot 0) do alvo, com blend, camada 0-15, Loop, velocidade e opção de a animação mover a entidade (ControlMovement); Stop interrompe. AlmostDone dispara na fração configurada (padrão 0,85) e Done quando ela sai da fila (nunca em loop); se não conseguir iniciar, as duas disparam imediatamente.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `anim_Animation:String`, `BlendInTime:Float`, `Layer:Int`, `Loop:Bool`, `StayOnLastFrame:Bool`, `ForceUpdate:Bool`, `PauseAnimGraph:Bool`, `ControlMovement:Bool`, `AlmostDonePercentage:Float`, `PlaybackSpeedMultiplier:Float`
  - Saídas: `Done:Void`, `AlmostDone:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1695`
- **`Animations:PlayCGA`**  
  Carrega o arquivo CGA no slot 0 da entidade alvo (também na inicialização do grafo, substituindo a geometria) e Trigger toca a animação. A saída Done nunca é disparada como verdadeira no código, então não serve para saber quando terminou.
  - Entradas: `entityId:EntityId`, `CGA_File:String`, `anim_CGA_Animation:String`, `Trigger:Bool`
  - Saídas: `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1693`
- **`Animations:PlaySequence`**  
  Trigger toca uma sequência do Track View a partir de StartTime com PlaySpeed; Pause pausa (Trigger retoma), Stop encerra (Done e Aborted; BreakOnStop mantém o tempo atual) e há salto no tempo ou para o fim. Emite Started, Finished, Done e o tempo a cada frame; avisa se a sequência não existir e o cvar g_disableSequencePlayback faz pular direto ao fim.
  - Entradas: `seq_Sequence_File:String`, `Trigger:Any`, `Pause:Any`, `Stop:Any`, `Precache:Any`, `BreakOnStop:Bool`, `BlendPosSpeed:Float`, `BlendRotSpeed:Float`, `PerformBlendOut:Bool`, `StartTime:Float`, `PlaySpeed:Float`, `JumpToTime:Float`, `TriggerJumpToTime:Any`, `seqid_SequenceId:Int`, `TriggerJumpToEnd:Any`
  - Saídas: `Started:Void`, `Done:Void`, `Finished:Void`, `Aborted:Void`, `SequenceTime:Void`, `CurrentSpeed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlaySequenceNode.cpp:521`
- **`Animations:StopAnimation`**  
  Ao ser ativado, para as animações de todas as camadas do personagem (slot 0) do alvo e dispara Done. Done dispara mesmo se o alvo não tiver personagem.
  - Entradas: `entityId:EntityId`, `Stop:Void`
  - Saídas: `Done:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1700`
- **`Animations:SynchronizeTwoAnimations`** *(avançado)*  
  Enquanto as duas animações informadas estiverem na camada 0 das entidades Entity1 e Entity2, ajusta a cada frame a velocidade de ambas para ficarem em fase, limitado por MaxPercentSpeedChange em cerca de ResyncTime segundos. Não tem gatilho nem saídas: roda sozinho desde o início do grafo.
  - Entradas: `Entity1:EntityId`, `Entity2:EntityId`, `anim_Animation1:String`, `anim_Animation2:String`, `ResyncTime:Float`, `MaxPercentSpeedChange:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1702`
- **`Animations:TriggerOnKeyTime`** *(avançado)*  
  Vigia a cada frame a animação na camada 0 do personagem alvo e dispara Trigger uma vez quando o tempo normalizado passa de TriggerTime (dentro de uma janela de 0,5). Rearma quando o tempo volta a ficar abaixo do ponto; roda sozinho, sem entrada de gatilho.
  - Entradas: `entityId:EntityId`, `anim_Animation:String`, `TriggerTime:Float`
  - Saídas: `Trigger:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/PlayCGANode.cpp:1703`

## Audio

- **`Audio:DefaultTrigger`**  
  Execute envia o comando global escolhido ao sistema de áudio: silenciar tudo, reativar, pausar tudo ou retomar. Afeta o jogo inteiro e não tem saídas.
  - Entradas: `Trigger:Int`, `Execute:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioDefaultTriggerNode.cpp:117`
- **`Audio:Parameter`**  
  Ao ativar value, define o valor do parâmetro de áudio pelo nome no componente de áudio da entidade alvo (criado se faltar) ou, sem alvo, globalmente. Mudar só o nome não aplica o valor; não há saídas.
  - Entradas: `entityId:EntityId`, `audioParameter_Name:String`, `value:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioParameter.cpp:159`
- **`Audio:Preload`**  
  Load carrega um preload request de áudio e Unload o descarrega; Loading Done dispara quando o carregamento termina, com sucesso ou falha. Um segundo Load sem Unload é ignorado.
  - Entradas: `audioPreloadRequest_Name:String`, `Load:Any`, `Unload:Any`
  - Saídas: `Loading Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioPreload.cpp:250`
- **`Audio:PreloadData`** *(obsoleto)*  
  Load carrega de uma vez até 8 preload requests nomeados e Unload os descarrega, sem saída de conclusão. O nó guarda um estado ligado/desligado, então repetir Load não faz nada.
  - Entradas: `audioPreloadRequest_PreloadRequest0:String`, `audioPreloadRequest_PreloadRequest1:String`, `audioPreloadRequest_PreloadRequest2:String`, `audioPreloadRequest_PreloadRequest3:String`, `audioPreloadRequest_PreloadRequest4:String`, `audioPreloadRequest_PreloadRequest5:String`, `audioPreloadRequest_PreloadRequest6:String`, `audioPreloadRequest_PreloadRequest7:String`, `Load:Any`, `Unload:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioPreloadData.cpp:149`
- **`Audio:Rtpc`** *(obsoleto)*  
  Faz o mesmo que Audio:Parameter: ao ativar value, ajusta o parâmetro (RTPC) nomeado na entidade alvo ou globalmente quando não há alvo. Não tem saídas.
  - Entradas: `entityId:EntityId`, `audioRTPC_Name:String`, `value:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioRtpcNode.cpp:159`
- **`Audio:Setting`**  
  Load ativa a configuração (setting) de áudio nomeada e Unload a remove, globalmente. Sem saídas.
  - Entradas: `audioSetting_Name:String`, `Load:Any`, `Unload:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioSettingNode.cpp:115`
- **`Audio:Switch`** *(obsoleto)*  
  Escolhido um switch de áudio e até 4 nomes de estado, ativar SetState1..4 aplica o estado correspondente na entidade alvo ou globalmente. Sem saídas.
  - Entradas: `entityId:EntityId`, `audioSwitch_SwitchName:String`, `audioSwitchState_SwitchStateName1:String`, `audioSwitchState_SwitchStateName2:String`, `audioSwitchState_SwitchStateName3:String`, `audioSwitchState_SwitchStateName4:String`, `audioSwitchState_SetState1:Any`, `audioSwitchState_SetState2:Any`, `audioSwitchState_SetState3:Any`, `audioSwitchState_SetState4:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioSwitchNode.cpp:239`
- **`Audio:SwitchState`**  
  Ativar Set aplica um par switch/estado escolhido em um único campo, na entidade alvo ou globalmente. Sem saídas.
  - Entradas: `entityId:EntityId`, `audioSwitchAndState_Name:String`, `audioSwitchAndState_Set:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioSwitchStateNode.cpp:173`
- **`Audio:Trigger`**  
  Play executa o trigger de áudio na entidade alvo (ou global); Stop executa o trigger de parada se houver, senão corta o som iniciado, e só age se algo foi tocado por este nó. Done dispara quando o trigger de play termina, mas só tocando numa entidade (no modo global nunca dispara); trocar o nome do play ou reiniciar o grafo também para o som.
  - Entradas: `entityId:EntityId`, `audioTrigger_PlayTrigger:String`, `audioTrigger_StopTrigger:String`, `Play:Any`, `Stop:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioTriggerNode.cpp:356`
- **`Audio:TriggerWithCallbacks`**  
  Igual a Audio:Trigger, mas além de Done emite eventos musicais do middleware (OnBar, OnBeat, OnEntry, OnExit, OnGrid, OnSyncPoint, OnUserMarker). Cada evento só chega se a entrada booleana de mesmo nome estiver ligada e o middleware o fornecer.
  - Entradas: `entityId:EntityId`, `audioTrigger_PlayTrigger:String`, `audioTrigger_StopTrigger:String`, `Play:Any`, `Stop:Any`, `OnBar:Bool`, `OnBeat:Bool`, `OnEntry:Bool`, `OnExit:Bool`, `OnGrid:Bool`, `OnSyncPoint:Bool`, `OnUserMarker:Bool`
  - Saídas: `Done:Void`, `OnBar:Void`, `OnBeat:Void`, `OnEntry:Void`, `OnExit:Void`, `OnGrid:Void`, `OnSyncPoint:Void`, `OnUserMarker:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAudioTriggerWithCallbacksNode.cpp:555`

## Camera

- **`Camera:GetTransform`**  
  Get devolve posição, direção e rotação (em graus) da câmera de visão atual naquele instante.
  - Entradas: `Get:Any`
  - Saídas: `Pos:Vec3`, `Dir:Vec3`, `Rot:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCameraNodes.cpp:526`
- **`Camera:OverrideFOV`** *(avançado)*  
  SetFOV sobrescreve o cvar cl_fov (guardando o original), GetFOV devolve CurFOV e ResetFOV restaura o valor. Também restaura na inicialização/destruição do grafo; pensado para cutscenes. A saída ResetDone nunca é disparada pelo código.
  - Entradas: `SetFOV:Float`, `GetFOV:Any`, `ResetFOV:Any`
  - Saídas: `CurFOV:Float`, `ResetDone:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1791`
- **`Camera:ScreenToWorld`** *(avançado)*  
  Enable passa a converter a cada frame o ponto de tela (Px,Py de 0 a 1) a uma profundidade Depth em posição de mundo (WorldPos); Disable para. Só faz sentido com renderização ativa.
  - Entradas: `Enable:Any`, `Disable:Any`, `Px:Float`, `Py:Float`, `Depth:Float`
  - Saídas: `WorldPos:Vec3`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1796`
- **`Camera:View`**  
  Enable ativa uma visão própria presa à entidade alvo, com FOV e parâmetros de blend; Disable volta à visão do jogador anterior. Alterar FOV atualiza a visão; não há saídas.
  - Entradas: `entityId:EntityId`, `Enable:Bool`, `Disable:Bool`, `FOV:Float`, `Blend:Bool`, `BlendFOVSpeed:Float`, `BlendFOVOffset:Float`, `BlendPosSpeed:Float`, `BlendPosOffset:Vec3`, `BlendRotSpeed:Float`, `BlendRotOffset:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCameraNodes.cpp:525`
- **`Camera:ViewShakeEx`**  
  Trigger inicia um tremor de câmera (ângulo, deslocamento, frequência, fade in/out) na visão em primeira pessoa ou na atual, atenuado pela distância entre RangeMin e RangeMax; com entidade alvo usa a distância até ela. SustainDuration -1 é permanente até Stop, e um Preset diferente de zero substitui os parâmetros.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Restrict:Int`, `View:Int`, `GroundOnly:Bool`, `Smooth:Bool`, `Angle:Vec3`, `Shift:Vec3`, `Frequency:Float`, `Randomness:Float`, `Distance:Float`, `RangeMin:Float`, `RangeMax:Float`, `SustainDuration:Float`, `FadeInDuration:Float`, `FadeOutDuration:Float`, `Stop:Any`, `Preset:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCameraNodes.cpp:524`

## CustomAction

- **`CustomAction:Abort`**  
  Entrada do caminho de aborto num grafo de Custom Action: não tem portas de entrada; dispara ObjectId uma vez quando a ação passa ao estado Aborted (o aborto só é aceito no estado Start).
  - Entradas: nenhuma
  - Saídas: `ObjectId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:318`
- **`CustomAction:Control`**  
  Controla de fora as Custom Actions da entidade alvo: Start inicia o grafo pelo nome, outras entradas avançam, abortam ou encerram, e as saídas espelham os estados. Succeed só cria ação nova já em sucesso (falha se já houver uma ativa); só ouve ações que ele mesmo iniciou.
  - Entradas: `entityId:EntityId`, `Start:String`, `Succeed:String`, `SucceedWait:String`, `SucceedWaitComplete:String`, `Abort:Any`, `EndSuccess:Any`, `EndFailure:Any`
  - Saídas: `Started:Void`, `Succeeded:Void`, `SucceedWait:Void`, `SucceedWaitComplete:Void`, `Aborted:Void`, `EndedSuccess:Void`, `EndedFailure:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:433`
- **`CustomAction:End`**  
  Avança a Custom Action: Succeed, SucceedWait, SucceedWaitComplete, Abort, EndSuccess ou EndFailure. Fora do grafo da ação, exige entidade alvo com uma ação ativa.
  - Entradas: `entityId:EntityId`, `Succeed:Any`, `SucceedWait:Any`, `SucceedWaitComplete:Any`, `Abort:Any`, `EndSuccess:Any`, `EndFailure:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:241`
- **`CustomAction:Start`**  
  Ponto de entrada do grafo de Custom Action: quando a ação passa ao estado Start, solta o entityId do objeto.
  - Entradas: nenhuma
  - Saídas: `ObjectId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:25`
- **`CustomAction:Succeed`**  
  Entrada do caminho de sucesso: dispara ObjectId quando a ação passa ao estado Succeed.
  - Entradas: nenhuma
  - Saídas: `ObjectId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:79`
- **`CustomAction:SucceedWait`**  
  Dispara ObjectId quando a ação passa ao estado SucceedWait (sucesso aguardando).
  - Entradas: nenhuma
  - Saídas: `ObjectId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:133`
- **`CustomAction:SucceedWaitComplete`**  
  Dispara ObjectId quando a espera do sucesso é concluída (estado SucceedWaitComplete).
  - Entradas: nenhuma
  - Saídas: `ObjectId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCustomActionNodes.cpp:187`

## Debug

- **`Debug:ConsoleVariable`** *(depuração)*  
  Set grava Value na CVar de nome CVar e Get apenas lê; nos dois casos CurValue devolve o valor atual como texto. CVar inexistente só gera mensagem no log e nenhuma saída. A alteração permanece depois que o graph termina.
  - Entradas: `Set:Void`, `Get:Void`, `CVar:String`, `Value:String`
  - Saídas: `CurValue:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowCVarsNode.cpp:85`
- **`Debug:CSVDumper`** *(avançado)*  
  Na primeira ativação cria (sobrescrevendo) o arquivo indicado e grava o cabeçalho com os nomes das colunas; cada ativação acrescenta uma linha com os valores atuais. Qualquer porta ativada grava uma linha e o arquivo só fecha quando o nó é destruído.
  - Entradas: `filename:String`, `name:String`, `value0:Any`, `name:String`, `value1:Any`, `name:String`, `value2:Any`, `name:String`, `value3:Any`, `name:String`, `value4:Any`, `name:String`, `value5:Any`, `name:String`, `value6:Any`, `name:String`, `value7:Any`, `name:String`, `value8:Any`, `name:String`, `value9:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogNode.cpp:146`
- **`Debug:DisplayMessage`** *(depuração)*  
  Show desenha o texto na tela por DisplayTime segundos (0 = até Hide) e dispara a saída de mostrado; a saída de escondido dispara no Hide ou no fim do tempo. Posições menores que 1 são frações da tela; só vale para o jogador local e pode ser desativado por CVars de debug.
  - Entradas: `entityId:EntityId`, `Show:Any`, `Hide:Any`, `message:String`, `DisplayTime:Float`, `posX:Float`, `posY:Float`, `fontSize:Float`, `clr_Color:Vec3`, `centered:Bool`
  - Saídas: `Show:Any`, `Hide:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowHUDNodes.cpp:219`
- **`Debug:Draw:AABB`** *(depuração)*  
  Na ativação de Draw, desenha uma caixa alinhada aos eixos entre os pontos mínimo e máximo com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `MinPos:Vec3`, `MaxPos:Vec3`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:719`
- **`Debug:Draw:Cone`** *(depuração)*  
  Na ativação de Draw, desenha um cone com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `Pos:Vec3`, `Dir:Vec3`, `Radius:Float`, `Height:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:715`
- **`Debug:Draw:Cylinder`** *(depuração)*  
  Na ativação de Draw, desenha um cilindro com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `Pos:Vec3`, `Dir:Vec3`, `Radius:Float`, `Height:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:716`
- **`Debug:Draw:Direction`** *(depuração)*  
  Na ativação de Draw, desenha uma seta na posição e direção informadas com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `Pos:Vec3`, `Dir:Vec3`, `Radius:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:714`
- **`Debug:Draw:EntityTag`** *(depuração)*  
  No Draw, mostra um texto acima da entidade alvo com fade de Time segundos (Time negativo deixa permanente) e dispara Done quando o tempo acaba. Precisa de entidade alvo. Some em build release.
  - Entradas: `entityId:EntityId`, `Draw:Any`, `Message:String`, `FontSize:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: `Done:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:721`
- **`Debug:Draw:EntityTagAdvanced`** *(depuração)*  
  No Draw, mostra texto acima da entidade alvo com tempo visível, fade, distância de visão, coluna e id estático, e dispara Done ao fim de visível + fade. Precisa de entidade alvo. Some em build release.
  - Entradas: `entityId:EntityId`, `Draw:Any`, `Message:String`, `FadeTime:Float`, `FontSize:Float`, `ViewDistance:Float`, `StaticID:String`, `ColumnNum:Int`, `Color:Vec3`, `Time:Float`
  - Saídas: `Done:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:722`
- **`Debug:Draw:Line`** *(depuração)*  
  Na ativação de Draw, desenha uma linha de Pos1 a Pos2 (se Pos2 for zero, usa Pos1 + Dir × Length) com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `Pos1:Vec3`, `Pos2:Vec3`, `Dir:Vec3`, `Length:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:717`
- **`Debug:Draw:PlanarDisc`** *(depuração)*  
  Na ativação de Draw, desenha um disco plano com raio interno e externo com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `Pos:Vec3`, `InnerRadius:Float`, `OuterRadius:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:720`
- **`Debug:Draw:Sphere`** *(depuração)*  
  Na ativação de Draw, desenha uma esfera com a cor dada, por Time segundos, para depuração. Sem saídas. Some em build release.
  - Entradas: `Draw:Void`, `Pos:Vec3`, `Radius:Float`, `Color:Vec3`, `Time:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDebugNodes.cpp:718`
- **`Debug:ExecuteString`** *(depuração)*  
  Ao ativar Set, executa a string como comando de console (silencioso), no frame seguinte se a opção estiver marcada. Sem saída de resultado.
  - Entradas: `Set:Void`, `String:String`, `NextFrame:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowExecuteStringNode.cpp:57`
- **`Debug:FloatToString`** *(depuração)*  
  Converte o número em texto com a quantidade de casas decimais pedida, na ativação e também no initialize.
  - Entradas: `Number:Float`, `AmountOfDecimals:Int`
  - Saídas: `out:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2947`
- **`Debug:Frame`** *(depuração)*  
  A partir do initialize, envia todo frame o tempo de frame, o FPS e o número do frame.
  - Entradas: nenhuma
  - Saídas: `frametime:Float`, `framerate:Float`, `frameid:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStatsNodes.cpp:322`
- **`Debug:FrameExtended`** *(depuração)*  
  Só mede após Start (Stop pausa, Reset zera) e envia por frame tempo, FPS, número do frame e FPS mínimo, máximo e médio desde o reset.
  - Entradas: `Start:Any`, `Stop:Any`, `Reset:Any`
  - Saídas: `FrameTime:Float`, `FrameRate:Float`, `FrameId:Int`, `MinFrameRate:Float`, `MaxFrameRate:Float`, `AverageFrameRate:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStatsNodes.cpp:323`
- **`Debug:InputKey`** *(depuração)*  
  Escuta o teclado e controles e envia o nome da tecla em Pressed quando a tecla de Key é pressionada (vazio = qualquer tecla). Já começa ativo no initialize; fora do dev mode exige a porta de permissão, e ignora com o console aberto. A saída Released praticamente só sai no estado de soltar.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Key:String`, `NonDevMode:Bool`
  - Saídas: `Pressed:String`, `Released:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInputNode.cpp:327`
- **`Debug:InputXboxAnalog`** *(depuração)*  
  Envia os valores X e Y do analógico ou gatilho escolhido a cada evento de entrada; ativo desde o initialize nas mesmas condições do nó de botões.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Key:Int`, `NonDevMode:Bool`
  - Saídas: `ChangedX:Float`, `ChangedY:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesInput.cpp:762`
- **`Debug:InputXboxKey`** *(depuração)*  
  Envia Pressed/Released do botão escolhido do controle. Ativo desde o initialize (só em dev mode, a não ser que a porta de não-dev esteja ligada), apenas para o jogador local.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Key:Int`, `NonDevMode:Bool`
  - Saídas: `Pressed:Void`, `Released:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesInput.cpp:761`
- **`Debug:Log`** *(depuração)*  
  Quando a porta input é ativada, escreve o texto de message no console e no log com o prefixo [flow-log]. Não tem saídas, e mudar só a porta message não imprime nada.
  - Entradas: `input:Any`, `message:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/FlowSystem.cpp:244`
- **`Debug:Memory`** *(depuração)*  
  A partir do initialize, envia todo frame a memória de sistema usada, a memória de vídeo do frame e recente e a memória de meshes. Não tem como parar.
  - Entradas: nenhuma
  - Saídas: `sysmem:Int`, `videomem_thisframe:Int`, `videomem_recently:Int`, `meshmem:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStatsNodes.cpp:321`
- **`Debug:TextureStreaming`**  
  A partir do initialize, envia todo frame o número de pedidos de streaming de textura.
  - Entradas: nenhuma
  - Saídas: `CurrentRequestCount:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStatsNodes.cpp:324`

## Dialog

- **`Dialog:PlayDialog`** *(avançado)*  
  Play toca um script do sistema de diálogos com até 8 atores, esperando a fila do buffer se ocupada, e reporta início, linha atual, fim, aborto e motivo. Play ou Stop encerram a sessão anterior; atores exigidos faltando impedem o diálogo e geram aviso.
  - Entradas: `Play:Any`, `Stop:Any`, `dialog_Dialog:String`, `StartLine:Int`, `AIInterrupt:Int`, `AwareDistance:Float`, `AwareAngle:Float`, `AwareTimeout:Float`, `Flags:Int`, `Buffer:Int`, `BufferDelay:Float`, `Actor1:EntityId`, `Actor2:EntityId`, `Actor3:EntityId`, `Actor4:EntityId`, `Actor5:EntityId`, `Actor6:EntityId`, `Actor7:EntityId`, `Actor8:EntityId`
  - Saídas: `Started:Void`, `DoneFOA:Void`, `Done:Void`, `Aborted:Void`, `PlayerAbort:Int`, `AIAbort:Void`, `ActorDied:Void`, `LastLine:Int`, `CurLine:Int`
  - Fonte: `Code/GameSDK/GameDll/DialogSystem/FlowDialogNode.cpp:420`

## DynamicResponse

- **`DynamicResponse:CancelSignalProcessing`**  
  Cancel pede o cancelamento do processamento do sinal pelo nome, só no ator alvo ou, sem alvo, em todos. Canceled indica que o pedido foi enviado.
  - Entradas: `entityId:EntityId`, `Cancel:Any`, `SignalName:String`
  - Saídas: `Canceled:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDynamicResponseSignal.cpp:160`
- **`DynamicResponse:SendSignal`**  
  Send enfileira um sinal no ator de resposta dinâmica da entidade alvo (criando o componente), com uma variável de contexto texto e uma inteira opcionais. Sent sai na hora com o ID e Done quando o processamento termina (só se Done estiver conectado).
  - Entradas: `entityId:EntityId`, `Send:Any`, `SignalName:String`, `StringContextVariableName:String`, `StringContextVariableValue:String`, `IntContextVariableName:String`, `IntContextVariableValue:Int`
  - Saídas: `Sent:Int`, `Done:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDynamicResponseSignal.cpp:9`
- **`DynamicResponse:SetFloatVariable`**  
  Set grava um float na coleção local da entidade EntityID ou, sem ela, na coleção global CollectionName (criada se não existir); ResetTime restaura depois. Solta o nome da coleção usada.
  - Entradas: `Set:Any`, `EntityID:EntityId`, `CollectionName:String`, `VariableName:String`, `FloatValue:Float`, `ResetTime:Float`
  - Saídas: `UsedCollectionName:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDynamicResponseVariable.cpp:38`
- **`DynamicResponse:SetIntegerVariable`**  
  Set grava um inteiro na coleção local da entidade EntityID ou na coleção global CollectionName (criada se não existir), com ResetTime opcional. Solta o nome da coleção usada.
  - Entradas: `Set:Any`, `EntityID:EntityId`, `CollectionName:String`, `VariableName:String`, `IntegerValue:Int`, `ResetTime:Float`
  - Saídas: `UsedCollectionName:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDynamicResponseVariable.cpp:147`
- **`DynamicResponse:SetStringVariable`**  
  Set grava um texto (armazenado como hash) na coleção local da entidade EntityID ou na global CollectionName (criada se não existir), com ResetTime opcional. Solta o nome da coleção usada.
  - Entradas: `Set:Any`, `EntityID:EntityId`, `CollectionName:String`, `VariableName:String`, `StringValue:String`, `ResetTime:Float`
  - Saídas: `UsedCollectionName:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDynamicResponseVariable.cpp:256`

## Effects

- **`Effects:SpawnParticleEffect`**  
  Nó feito em Lua: ao ativar t_Activate, cria o efeito de partículas Effect na posição Position, apontando para cima e com escala 1. A função não retorna valor, então Done sai sem dado logo após a chamada; não há como parar o efeito por este nó. Só existe se o projeto tiver o script em Scripts/FlowNodes (o GameSDK tem).
  - Entradas: `t_Activate:Bool`, `Position:Vec3`, `Effect:String`
  - Saídas: `Done:Bool`
  - Fonte: E:/archived-gamesdk-sample-57/gamesdk/Scripts/FlowNodes/SpawnParticleEffect.lua:20 (executado por Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowScriptedNode.cpp:617)

## Engine

- **`Engine:LayerSetSwitch`**  
  No Set, lê o arquivo .lvp do conjunto de layers do nível (e opcionalmente o de escopo) e habilita exatamente essas layers. Cuidado: no código atual o indicador de sucesso nunca vira verdadeiro, então a saída Failed dispara mesmo quando a troca é aplicada e Done não dispara.
  - Entradas: `Set:Any`, `LayerSetName:String`, `LayerSetScopeName:String`, `Serialize:Bool`
  - Saídas: `Done:Any`, `Failed:Any`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEngineCustomNodes.cpp:394`
- **`Engine:LayerSwitch`** *(avançado)*  
  Mostra (Unhide) ou esconde (Hide) a layer pelo nome, opcionalmente marcando se entra no save; ativar só Layer, EnableSerialization ou DisableSerialization mantém o estado atual de visibilidade. Dispara Unhidden ou Hidden; Unhide reaplica a layer no frame seguinte forçando serialização.
  - Entradas: `Layer:String`, `Hide:Any`, `Unhide:Any`, `EnableSerialization:Any`, `DisableSerialization:Any`
  - Saídas: `Hidden:Void`, `Unhidden:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:768`
- **`Engine:OcclusionAreaSwitch`** *(avançado)*  
  Activate/Deactivate ligam ou desligam as occlusion areas que tenham algum ponto dentro da área (area proxy) da entidade alvo. Precisa de entidade de área e começa desativado em cada initialize.
  - Entradas: `entityId:EntityId`, `Activate:Void`, `Deactivate:Void`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:766`
- **`Engine:PortalSwitch`** *(avançado)*  
  Activate abre e Deactivate fecha o portal de VisArea que está na posição da entidade alvo. Todo initialize fecha o portal, então é preciso ativar de novo em cada partida; o estado vai no save.
  - Entradas: `entityId:EntityId`, `Activate:Void`, `Deactivate:Void`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:765`
- **`Engine:PrecacheArea`**  
  Ao ativar, pede ao motor 3D que faça precache em torno da posição como se a câmera estivesse lá. A porta Timeout é ignorada pelo código e não há saída de conclusão.
  - Entradas: `Position:Vec3`, `Timeout:Float`, `Activate:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:770`
- **`Engine:ShadowCacheParams`**  
  No Apply, grava as CVars de cache de sombra (r_ShadowsCache, resoluções, e_GsmLodsNum, e_GsmRange, e_GsmRangeStep), força e_ShadowsCacheUpdate=1 e dispara Done. As CVars ficam alteradas depois.
  - Entradas: `ShadowCachesCascade:Int`, `ShadowCachesResolution:String`, `GsmLodsNum:Int`, `GsmRange:Float`, `GsmRangeStep:Float`, `Apply:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:772`
- **`Engine:Viewport`**  
  No Get, devolve X e Y (sempre 0) e a largura e altura da superfície de render da câmera atual.
  - Entradas: `Get:Any`
  - Saídas: `x:Int`, `y:Int`, `width:Int`, `height:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:771`

## Entity

- **`Entity:Attachment`**  
  Attach prende a entidade Item a um attachment (BoneName, no CharacterSlot) do personagem alvo, com offsets de rotação e translação; Detach solta, Hide/UnHide escondem o attachment e a entidade presa. O attachment precisa já existir no personagem (o slot padrão -1 não funciona) e no editor o vínculo é limpo no reset.
  - Entradas: `entityId:EntityId`, `Item:EntityId`, `BoneName:String`, `CharacterSlot:Int`, `Attach:Void`, `Detach:Void`, `Hide:Any`, `UnHide:Any`, `RotationOffset:Vec3`, `TranslationOffset:Vec3`
  - Saídas: `Attached:Void`, `Detached:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAttachmentNodes.cpp:241`
- **`Entity:AttachmentEx`**  
  Cria um attachment no osso escolhido (nome ou id) do personagem (slot 0) alvo e prende nele a entidade TargetId, com offsets ajustáveis; oferece Attach, Detach, DetachAllOwned, Show e Hide. Devolve o nome criado em AttachmentName e Done/Failed; o que foi criado é removido ao descarregar o nível ou sair do modo jogo.
  - Entradas: `entityId:EntityId`, `TargetId:EntityId`, `AttachmentName:String`, `bone_JointName:String`, `JointId:Int`, `TranslationOffset:Vec3`, `RotationOffset:Vec3`, `Attach:Any`, `Detach:Any`, `DetachAllOwned:Any`, `Show:Any`, `Hide:Any`
  - Saídas: `Done:Any`, `Failed:Any`, `Attached:Any`, `Detached:Any`, `Shown:Any`, `Hidden:Any`, `AttachmentName:String`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEntityCustomNodes.cpp:1633`
- **`Entity:BeamEntity`**  
  Beam teleporta a entidade alvo para Position (sempre aplicada, mesmo zero) e dispara Done. Rotation só é aplicada se diferente de zero ou com UseZeroRot, e Scale só se diferente de zero.
  - Entradas: `entityId:EntityId`, `Beam:Any`, `CoordSys:Int`, `Position:Vec3`, `Rotation:Vec3`, `UseZeroRot:Bool`, `Scale:Vec3`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3555`
- **`Entity:BroadcastEvent`**  
  send chama o evento de script indicado em todas as entidades cujo nome contém o texto de name (diferencia maiúsculas; vazio atinge todas). Sem saídas.
  - Entradas: `send:Any`, `event:String`, `name:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3546`
- **`Entity:CallScriptFunction`**  
  call executa a função FuncName do script Lua da entidade alvo com até 5 argumentos. Cuidado: o código dispara Failed sempre, mesmo após Success, e Success dispara sempre que há tabela de script, exista a função ou não; alvo sem componente de script pode travar o jogo.
  - Entradas: `entityId:EntityId`, `call:Any`, `FuncName:String`, `Argument1:Any`, `Argument2:Any`, `Argument3:Any`, `Argument4:Any`, `Argument5:Any`
  - Saídas: `Success:Void`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3573`
- **`Entity:CharacterAttachmentControl`**  
  Show, Hide ou Replace (troca o objeto cdf/cgf/skin e o material) de um attachment do personagem alvo, respondendo Done ou Failed. Informe um CharacterSlot válido: com -1 o código chama o slot -1 e tende a não fazer nada.
  - Entradas: `entityId:EntityId`, `CharacterSlot:Int`, `AttachmentName:String`, `Show:Any`, `Hide:Any`, `Replace:Any`, `ObjectName:String`, `MaterialName:String`
  - Saídas: `Done:Any`, `Failed:Any`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEntityCustomNodes.cpp:1632`
- **`Entity:CharAttachmentMaterialParam`**  
  No attachment nomeado do personagem alvo, clona o material na primeira vez e permite trocar o material, definir ou ler um parâmetro float ou de cor. Pensado para cutscenes; a alteração não é salva no savegame.
  - Entradas: `entityId:EntityId`, `CharSlot:Int`, `Attachment:String`, `SetMaterial:Any`, `ForcedMaterial:String`, `SubMtlId:Int`, `Get:Any`, `ParamFloat:String`, `ValueFloat:Float`, `ParamColor:String`, `color_ValueColor:Vec3`, `StartFromDefaultMaterial:Bool`
  - Saídas: `ValueFloat:Float`, `ValueColor:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3562`
- **`Entity:CheckArea`**  
  Observa os eventos de entrar e sair de área recebidos pela entidade alvo (área ou quem recebe os eventos dela) para saber se a entidade Entity está dentro. Check responde Result com Inside/Outside, e Automatic dispara a cada entrada ou saída; antes do primeiro evento o estado é fora.
  - Entradas: `entityId:EntityId`, `Check:Any`, `Entity:EntityId`, `Automatic:Bool`
  - Saídas: `Result:Bool`, `Inside:Void`, `Outside:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowCheckAreaNode.cpp:165`
- **`Entity:CheckDistance`**  
  Check mede a distância da entidade alvo a até 16 entidades, filtrando por MinDistance/MaxDistance (0 = sem máximo), e devolve a mais próxima e a mais distante com as distâncias. Se nenhuma estiver na faixa dispara NoEntInRange.
  - Entradas: `entityId:EntityId`, `Check:Any`, `MinDistance:Float`, `MaxDistance:Float`, `Entity1:EntityId`, `Entity2:EntityId`, `Entity3:EntityId`, `Entity4:EntityId`, `Entity5:EntityId`, `Entity6:EntityId`, `Entity7:EntityId`, `Entity8:EntityId`, `Entity9:EntityId`, `Entity10:EntityId`, `Entity11:EntityId`, `Entity12:EntityId`, `Entity13:EntityId`, `Entity14:EntityId`, `Entity15:EntityId`, `Entity16:EntityId`
  - Saídas: `NearEntity:EntityId`, `NearEntityDist:Float`, `FarEntity:EntityId`, `FarEntityDist:Float`, `NoEntInRange:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3558`
- **`Entity:CheckProjection`**  
  Com Enable, calcula a cada frame o ângulo entre a frente da entidade alvo (ou da câmera, sem alvo) e até 16 entidades, dentro de Threshold graus. Emite a melhor entidade, aviso de mudança e o valor de cada uma em graus ou porcentagem, com opção de ordenação e desenho de debug.
  - Entradas: `entityId:EntityId`, `Enable:Bool`, `Output:Int`, `Threshold:Float`, `Sort:Bool`, `Debug:Bool`, `Entity1:EntityId`, `Entity2:EntityId`, `Entity3:EntityId`, `Entity4:EntityId`, `Entity5:EntityId`, `Entity6:EntityId`, `Entity7:EntityId`, `Entity8:EntityId`, `Entity9:EntityId`, `Entity10:EntityId`, `Entity11:EntityId`, `Entity12:EntityId`, `Entity13:EntityId`, `Entity14:EntityId`, `Entity15:EntityId`, `Entity16:EntityId`
  - Saídas: `Best Entity:EntityId`, `Best Projection:Float`, `Best Entity Changed:Any`, `Entity1:EntityId`, `Entity1 Projection:Float`, `Entity2:EntityId`, `Entity2 Projection:Float`, `Entity3:EntityId`, `Entity3 Projection:Float`, `Entity4:EntityId`, `Entity4 Projection:Float`, `Entity5:EntityId`, `Entity5 Projection:Float`, `Entity6:EntityId`, `Entity6 Projection:Float`, `Entity7:EntityId`, `Entity7 Projection:Float`, `Entity8:EntityId`, `Entity8 Projection:Float`, `Entity9:EntityId`, `Entity9 Projection:Float`, `Entity10:EntityId`, `Entity10 Projection:Float`, `Entity11:EntityId`, `Entity11 Projection:Float`, `Entity12:EntityId`, `Entity12 Projection:Float`, `Entity13:EntityId`, `Entity13 Projection:Float`, `Entity14:EntityId`, `Entity14 Projection:Float`, `Entity15:EntityId`, `Entity15 Projection:Float`, `Entity16:EntityId`, `Entity16 Projection:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3559`
- **`Entity:ChildAttach`**  
  Attach torna a entidade Child filha da entidade alvo, com opções de manter a transformação e desligar a física da filha. Sem saídas.
  - Entradas: `entityId:EntityId`, `Attach:Any`, `Child:EntityId`, `KeepTransform:Bool`, `DisablePhysics:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3553`
- **`Entity:ChildDetach`**  
  Detach solta a entidade alvo (que é a filha) do seu pai, podendo manter a transformação e religar a física. Sem saídas.
  - Entradas: `entityId:EntityId`, `Detach:Any`, `KeepTransform:Bool`, `EnablePhysics:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3554`
- **`Entity:Damage`**  
  Trigger aplica um golpe na entidade alvo com o dano damage ou, se for 0, damageRelative por cento da vida máxima informada pelo script, na posição Position. O próprio alvo é registrado como atirador; sem saídas.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `damage:Int`, `damageRelative:Int`, `Position:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:830`
- **`Entity:ElectricConnector`**  
  Ativar Emitter, Receiver ou Disabled ajusta os links ElectricSource/ElectricTarget da entidade alvo, usados pelo sistema de cordas elétricas do GameSDK. ElectricFlow só muda quando o código do jogo envia o evento à entidade.
  - Entradas: `entityId:EntityId`, `Emitter:Bool`, `Receiver:Bool`, `Disabled:Bool`
  - Saídas: `ElectricFlow:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/G2FlowEntityElectricConnector.cpp:250`
- **`Entity:EntitiesInRange`**  
  Trigger mede a distância entre Entity1 e Entity2 e emite InRange (distância menor ou igual a Range), o pulso True ou False, Distance e o vetor de 1 para 2. Se uma entidade for inválida apenas registra um aviso, sem saídas.
  - Entradas: `Trigger:Any`, `Entity1:EntityId`, `Entity2:EntityId`, `Range:Float`
  - Saídas: `InRange:Bool`, `False:Void`, `True:Void`, `Distance:Float`, `DistVec:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/EntitiesInRangeNode.cpp:112`
- **`Entity:EntityFaceAt`**  
  Activate passa a girar a entidade alvo a cada frame para encarar a entidade target ou a posição pos, usando o eixo FwdDir e BlendSpeed em graus por segundo (0 = instantâneo), e emite a rotação atual. Continua sobrescrevendo a rotação até Deactivate.
  - Entradas: `entityId:EntityId`, `target:EntityId`, `pos:Vec3`, `Activate:Void`, `Deactivate:Void`, `FwdDir:Int`, `ReferenceVec:Vec3`, `BlendSpeed:Float`
  - Saídas: `current:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3564`
- **`Entity:EntityId`**  
  Emite em Id o identificador (inteiro) da entidade alvo quando ela é atribuída ao nó, tipicamente na inicialização do grafo. Não tem gatilho.
  - Entradas: `entityId:EntityId`
  - Saídas: `Id:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3547`
- **`Entity:EntityInfo`**  
  Get devolve Id, Name, Class e Archetype (vazio se não houver) da entidade alvo.
  - Entradas: `entityId:EntityId`, `Get:Any`
  - Saídas: `Id:EntityId`, `Name:String`, `Class:String`, `Archetype:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3548`
- **`Entity:EntityPos`**  
  Ativar pos, rotate ou scale move, gira ou escala a entidade alvo em coordenadas de mundo (padrão) ou do pai; componente 0 de escala vira 1. As saídas, inclusive vetores de direção, atualizam sozinhas sempre que a entidade muda de transformação.
  - Entradas: `entityId:EntityId`, `pos:Vec3`, `rotate:Vec3`, `scale:Vec3`, `CoordSys:Int`
  - Saídas: `pos:Vec3`, `rotate:Vec3`, `scale:Vec3`, `fwdDir:Vec3`, `rightDir:Vec3`, `upDir:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3544`
- **`Entity:EntityScreenPos`** *(avançado)*  
  Enable projeta a cada frame o centro dos limites da entidade alvo na tela: Px,Py de 0 a 1 (limitados), VisibleOnScreen e FalloffX/Y (-1, 0, 1) indicando de que lado saiu. Disable para.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`
  - Saídas: `Px:Float`, `Py:Float`, `VisibleOnScreen:Bool`, `FalloffX:Int`, `FalloffY:Int`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1795`
- **`Entity:FindEntityByName`**  
  Set procura a primeira entidade com o nome Name e devolve seu EntityId, ou 0 se não achar.
  - Entradas: `Set:Any`, `Name:String`
  - Saídas: `EntityId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3566`
- **`Entity:FlashInvoke`** *(avançado)*  
  Invoke chama uma função ActionScript (até 4 parâmetros de texto, parando no primeiro vazio) na textura Flash do material da entidade alvo (Slot, SubMtlId, TexSlot) e devolve Result; os métodos vPlay/vStop ligam e desligam a renderização por frame. Sem textura Flash no slot apenas emite aviso; um resultado em texto pode ser sobrescrito por verdadeiro.
  - Entradas: `entityId:EntityId`, `Slot:Int`, `SubMtlId:Int`, `TexSlot:Int`, `Invoke:Any`, `Method:String`, `Param1:String`, `Param2:String`, `Param3:String`, `Param4:String`
  - Saídas: `Result:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowFlashInvokeNode.cpp:249`
- **`Entity:GameVolumes:DistanceTest`**  
  GetDistance calcula, para EntityReference ou WorldPosition, se está dentro do game volume alvo, a distância ao volume e ao segmento mais próximo, o ponto mais próximo e a direção do segmento. Precisa de um volume com mais de um ponto; o código descreve o nó como apenas para prototipagem.
  - Entradas: `entityId:EntityId`, `GetDistance:Any`, `EntityReference:EntityId`, `WorldPosition:Vec3`
  - Saídas: `Inside:Any`, `Outside:Any`, `DistanceToVolume:Float`, `DistanceToSegment:Float`, `ClosestPointOnSegment:Vec3`, `SegmentDirection:Vec3`, `Failed:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowGameVolumesNodes.cpp:467`
- **`Entity:GameVolumes:GetInfo`**  
  Lê dados do game volume alvo: altura, se é fechado, número de pontos e um ponto por índice ou o último (local e mundo). Responde Success ou Failed.
  - Entradas: `entityId:EntityId`, `GetHeight:Any`, `IsClosed:Any`, `GetPointCount:Any`, `GetPointByIndex:Any`, `PointIndex:Int`, `GetLastPoint:Any`
  - Saídas: `Success:Any`, `Failed:Any`, `Height:Float`, `IsClosed:Bool`, `PointCount:Int`, `LocalPoint:Vec3`, `WorldPoint:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowGameVolumesNodes.cpp:468`
- **`Entity:GameVolumes:PositionTest`**  
  TestWorldPosition verifica se WorldPosition está dentro do game volume alvo (polígono 2D mais altura) e dispara Inside, Outside ou Failed. O alvo precisa ser um game volume.
  - Entradas: `entityId:EntityId`, `TestWorldPosition:Any`, `WorldPosition:Vec3`
  - Saídas: `Inside:Any`, `Outside:Any`, `Failed:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowGameVolumesNodes.cpp:466`
- **`Entity:GetBounds`**  
  Get devolve a caixa envolvente (Min/Max) da entidade alvo em coordenadas de mundo (padrão) ou locais.
  - Entradas: `entityId:EntityId`, `Get:Any`, `CoordSys:Int`
  - Saídas: `Min:Vec3`, `Max:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3560`
- **`Entity:GetChildrenInfo`**  
  GetChildCount devolve quantos filhos a entidade alvo tem; GetChildByIndex devolve o id do filho no índice ChildIndex (começa em 0) ou 0.
  - Entradas: `entityId:EntityId`, `GetChildCount:Any`, `GetChildByIndex:Any`, `ChildIndex:Int`
  - Saídas: `ChildCount:Int`, `ChildId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3550`
- **`Entity:GetPos`**  
  Somente ao receber Get devolve posição, rotação, escala e os vetores frente, direita e cima da entidade alvo.
  - Entradas: `entityId:EntityId`, `Get:Any`, `CoordSys:Int`
  - Saídas: `Pos:Vec3`, `Rotate:Vec3`, `Scale:Vec3`, `FwdDir:Vec3`, `RightDir:Vec3`, `UpDir:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3545`
- **`Entity:GlobalLayerListener`**  
  Dispara Hidden ou Unhidden quando a layer LayerName é escondida ou mostrada; ForceGet consulta o estado atual. O registro é feito só na inicialização do grafo, então mudar o nome em execução não troca a layer observada.
  - Entradas: `LayerName:String`, `ForceGet:Any`
  - Saídas: `Hidden:Void`, `Unhidden:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEntityCustomNodes.cpp:1637`
- **`Entity:LayerSwitchListener`**  
  Dispara HiddenByLayer ou UnhiddenByLayer quando a troca de layer esconde ou mostra a entidade alvo. Não tem entradas além do alvo.
  - Entradas: `entityId:EntityId`
  - Saídas: `HiddenByLayer:Void`, `UnhiddenByLayer:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEntityCustomNodes.cpp:1636`
- **`Entity:LinksGet`**  
  Lê os Entity Links da entidade alvo: total, quantidade com um nome, link por índice ou por nome e índice, devolvendo nome e entidade ligada com Succeeded ou Failed.
  - Entradas: `entityId:EntityId`, `GetCount:Any`, `GetLinkByIndex:Any`, `LinkIndex:Int`, `GetLinkByName:Any`, `LinkName:String`, `NameIndex:Int`, `GetNameCount:Any`
  - Saídas: `Failed:Void`, `Succeeded:Void`, `LinkCount:Int`, `LinkName:String`, `LinkTarget:EntityId`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEntityCustomNodes.cpp:1634`
- **`Entity:LinksSet`**  
  Adiciona (nome e Target obrigatórios), remove, renomeia (Index -1 = todos) ou restaura os Entity Links da entidade alvo, com Succeeded ou Failed. No editor os links originais são restaurados ao trocar de modo de jogo.
  - Entradas: `entityId:EntityId`, `Name:String`, `Index:Int`, `Target:EntityId`, `Add:Any`, `Remove:Any`, `Reset:Any`, `Rename:Any`, `NewName:String`
  - Saídas: `Failed:Void`, `Succeeded:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowEntityCustomNodes.cpp:1635`
- **`Entity:ParentId`**  
  Get devolve o id do pai da entidade alvo, ou 0 se não tiver pai.
  - Entradas: `entityId:EntityId`, `Get:Any`
  - Saídas: `parentId:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3549`
- **`Entity:PropertyGet`**  
  Get (ou trocar o nome da propriedade) lê a propriedade de script da entidade alvo, de Properties ou PropertiesInstance conforme perArchetype, e emite Value já tipado (cores multiplicadas por 255). Dispara Error se a propriedade não existir.
  - Entradas: `entityId:EntityId`, `Get:Void`, `entityProperties_Property:String`, `perArchetype:Bool`
  - Saídas: `Value:Any`, `Error:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3552`
- **`Entity:PropertySet`**  
  Set (ou trocar a propriedade) grava Value numa propriedade de script da entidade alvo e chama OnPropertyChange; cores clr* usam texto r,g,b de 0 a 255. Error se não existir; a mudança não vai para o savegame e o editor restaura o original ao reinicializar o grafo.
  - Entradas: `entityId:EntityId`, `Set:Void`, `entityProperties_Property:String`, `Value:String`, `perArchetype:Bool`
  - Saídas: `Error:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3551`
- **`Entity:RenderParams`**  
  Set altera um parâmetro de renderização da entidade alvo; na prática só o parâmetro 1 (Opacidade, limitado de 0 a 1) funciona. Success indica se foi aplicado.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Param:Int`, `Value:Float`
  - Saídas: `Success:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3556`
- **`Entity:Spawn`** *(avançado)*  
  Spawn cria uma entidade da classe Class com nome, posição, rotação em graus e escala, e emite Succeeded (com o id) ou Failed, depois Done. Cada disparo cria outra entidade e não há entrada de propriedades.
  - Entradas: `Spawn:Any`, `Class:String`, `Name:String`, `Pos:Vec3`, `Rot:Vec3`, `Scale:Vec3`
  - Saídas: `Done:Void`, `Succeeded:EntityId`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3569`
- **`Entity:SpawnArchetype`** *(avançado)*  
  Spawn cria uma entidade a partir do arquétipo Biblioteca.Nome, com nome, posição, rotação e escala, aplicando algumas variáveis de objeto (sombra, vento, distâncias, oculto). Emite Succeeded(id) ou Failed e Done; nome vazio usa o nome do arquétipo.
  - Entradas: `Spawn:Any`, `Archetype:String`, `Name:String`, `Pos:Vec3`, `Rot:Vec3`, `Scale:Vec3`
  - Saídas: `Done:Void`, `Succeeded:EntityId`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3570`
- **`Entity:TacticalScan`**  
  Enable faz o nó emitir o EntityId de cada entidade que o jogador escanear no HUD do GameSDK; Disable para. Não usa entidade alvo.
  - Entradas: `Enable:Any`, `Disable:Any`
  - Saídas: `EntityId:EntityId`
  - Fonte: `Code/GameSDK/GameDll/Nodes/TacticalScanNode.cpp:552`
- **`Entity:TacticalScanComplete`**  
  Com Enable, dispara OnEvent e EntityId quando o scan da entidade alvo termina. DelayResult segura o resultado até um TacticalScanCurrentControl decidir.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `DelayResult:Bool`, `Disable:Any`
  - Saídas: `OnEvent:Void`, `EntityId:EntityId`
  - Fonte: `Code/GameSDK/GameDll/Nodes/TacticalScanNode.cpp:554`
- **`Entity:TacticalScanCurrentControl`**  
  FailCurrentScan ou SucceedCurrentScan encerra o scan em andamento como falha ou sucesso, enviando o evento ao HUD, e ecoa em Failed ou Succeeded.
  - Entradas: `FailCurrentScan:Any`, `SucceedCurrentScan:Any`
  - Saídas: `Failed:Void`, `Succeeded:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/TacticalScanNode.cpp:555`
- **`Entity:TacticalScanStart`**  
  Com Enable, dispara OnEvent e EntityId quando o scan da entidade alvo começa. DelayResult segura o resultado até um TacticalScanCurrentControl decidir.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `DelayResult:Bool`, `Disable:Any`
  - Saídas: `OnEvent:Void`, `EntityId:EntityId`
  - Fonte: `Code/GameSDK/GameDll/Nodes/TacticalScanNode.cpp:553`
- **`Entity:Velocity`**  
  Enquanto Enabled (padrão), lê da física da entidade alvo a cada frame a velocidade horizontal, vertical, frente/trás e direita/esquerda. Há um descuido no arredondamento: a horizontal é arredondada duas vezes e RightLeft não é.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`
  - Saídas: `Velocity_Horizontal:Float`, `Velocity_Vertical:Float`, `Velocity_ForwardBackward:Float`, `Velocity_RightLeft:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/G2FlowEntityVelocity.cpp:168`

## Environment

- **`Environment:ComputeLighting`**  
  Na ativação, pergunta ao motor 3D a quantidade de luz na posição, raio e modo accurate informados e envia o número na saída. Na inicialização a saída recebe 0; não atualiza sozinho.
  - Entradas: `Position:Vec3`, `Radius:Float`, `Accuracy:Bool`
  - Saídas: `Light:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/ComputeLightingNode.cpp:296`
- **`Environment:GetCurrentPreset`** *(avançado)*  
  No Get, devolve o nome do preset de Time of Day em uso (vazio se não houver).
  - Entradas: `Get:Any`
  - Saídas: `PresetName:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:992`
- **`Environment:MoonDirection`**  
  Get lê e Set grava latitude e longitude da rotação da lua, repetindo os valores nas saídas. ForceUpdate atualiza o Time of Day para o céu refletir a mudança na hora.
  - Entradas: `Get:Any`, `Set:Any`, `Latitude:Float`, `Longitude:Float`, `ForceUpdate:Bool`
  - Saídas: `Latitude:Float`, `Longitude:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:984`
- **`Environment:OceanSwitch`** *(avançado)*  
  Ao ativar a porta de entrada, liga (true) ou desliga (false) a renderização do oceano. Sem saídas e não restaura sozinho.
  - Entradas: `Enable:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:767`
- **`Environment:PerEntityShadows`**  
  No trigger, adiciona (Enable verdadeiro) ou remove (falso) uma sombra dedicada de alta qualidade no render node da entidade alvo, com bias, jitter, escala de caixa e tamanho de shadow map. Precisa de entidade com render node e só age se o sistema de IA estiver habilitado.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Trigger:Any`, `ConstBias:Float`, `SlopeBias:Float`, `Jittering:Float`, `BBoxScale:Vec3`, `ShadowMapSize:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/ComputeLightingNode.cpp:299`
- **`Environment:PresetSwitch`** *(avançado)*  
  Ao ativar, torna atual o preset de Time of Day com o nome dado e dispara Success ou Failed.
  - Entradas: `Activate:Any`, `Preset:String`
  - Saídas: `Success:Void`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:991`
- **`Environment:RainProperties`**  
  No trigger, grava quantidades de chuva, poças, ondulações e gotas nas Properties da entidade de chuva alvo e a reseta para aplicar. Precisa da entidade Rain como alvo.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Amount:Float`, `PuddlesAmount:Float`, `PuddlesRippleAmount:Float`, `RainDropsAmount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Environment/Rain.cpp:328`
- **`Environment:RecomputeStaticShadows`**  
  Na ativação do trigger, define a caixa Min/Max e a escala da próxima cascata para as sombras cacheadas, o que força o recálculo dessas sombras. A chamada é feita na fase final do frame e o nó não tem retorno de conclusão.
  - Entradas: `Trigger:Any`, `Min:Vec3`, `Max:Vec3`, `NextCascadesScale:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/ComputeLightingNode.cpp:297`
- **`Environment:RefreshStaticShadows`**  
  Ao ativar Apply, põe e_ShadowsCacheUpdate em 1 para recalcular os mapas de sombra cacheados e dispara Triggered (ou Failed sem console) seguido de Done. Done sai na hora, não quando o recálculo termina.
  - Entradas: `Apply:Any`
  - Saídas: `Done:Any`, `Triggered:Any`, `Failed:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/ComputeLightingNode.cpp:298`
- **`Environment:SetOceanMaterial`**  
  No Set, carrega o material pelo caminho e troca o material do oceano, disparando Success ou Failed. A troca não é desfeita automaticamente.
  - Entradas: `Set:Any`, `Material:String`
  - Saídas: `Success:Void`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:988`
- **`Environment:SkyMaterialSwitch`** *(avançado)*  
  No trigger, grava ângulo e esticamento do skybox e define os materiais de céu normal e HDR pelos caminhos informados. Sem saídas.
  - Entradas: `hdr_mat_Material:String`, `mat_Material:String`, `Start:Bool`, `Angle:Float`, `Stretching:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:989`
- **`Environment:Sun`**  
  Get lê e Set grava latitude e longitude do sol no Time of Day e atualiza o ambiente; ForceUpdate força recálculo completo. As saídas devolvem os valores lidos ou gravados.
  - Entradas: `Get:Any`, `Set:Any`, `Latitude:Float`, `Longitude:Float`, `ForceUpdate:Bool`
  - Saídas: `Latitude:Float`, `Longitude:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:985`
- **`Environment:VolumetericCloudSwitch`**  
  Ativar TilingSize/TilingOffset grava os parâmetros das nuvens volumétricas; ativar Texture carrega a textura em streaming (vazio desliga) e dispara Success ou Failed. Success indica que a leitura começou; erro posterior vai só para o log.
  - Entradas: `Texture:String`, `TilingSize:Vec3`, `TilingOffset:Vec3`
  - Saídas: `Success:Void`, `Failed:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:990`
- **`Environment:Wind`**  
  Get devolve o vento global e os parâmetros do gerador de brisas; Set grava o vetor de vento e sobrescreve todos os parâmetros de brisa com o que está nas portas, inclusive os padrões que você não mexeu.
  - Entradas: `Get:Any`, `Set:Any`, `WindVector:Vec3`, `BreezeGeneration:Bool`, `BreezeStrength:Float`, `BreezeMovementSpeed:Float`, `BreezeVariance:Float`, `BreezeLifeTime:Float`, `BreezeCount:Int`, `BreezeSpawnRadius:Float`, `BreezeSpread:Float`, `BreezeRadius:Float`, `BreezeAwakeThreshold:Float`, `FixedHeight:Float`
  - Saídas: `WindVector:Vec3`, `BreezeGeneration:Bool`, `BreezeStrength:Float`, `BreezeMovementSpeed:Float`, `BreezeVariance:Float`, `BreezeLifeTime:Float`, `BreezeCount:Int`, `BreezeSpawnRadius:Float`, `BreezeSpread:Float`, `BreezeRadius:Float`, `BreezeAwakeThreshold:Float`, `FixedHeight:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:987`

## FeatureTest

- **`FeatureTest:FeatureTest`** *(depuração)*  
  Controla um teste automatizado: quando o sistema de testes o executa, dispara "Start" (um por entidade se "Sequential"), espera "Succeeded"/"Failed" ou o "MaxTime", emite "Cleanup" e os resultados e move a câmera para acompanhar. Só funciona em builds com o feature tester ativo. Requer o GameSDK.
  - Entradas: `Name:String`, `Description:String`, `Ready:Bool`, `MaxTime:Float`, `LabelProfileData:Bool`, `Owners:String`, `Sequential:Bool`, `Camera:EntityId`, `Entity1:EntityId`, `Entity2:EntityId`, `Entity3:EntityId`, `Entity4:EntityId`, `Entity5:EntityId`, `Entity6:EntityId`, `Succeeded:Any`, `Failed:Any`
  - Saídas: `Start:Void`, `SequenceEntity:EntityId`, `Cleanup:Void`, `Entity1Passed:Bool`, `Entity2Passed:Bool`, `Entity3Passed:Bool`, `Entity4Passed:Bool`, `Entity5Passed:Bool`, `Entity6Passed:Bool`, `AllPassed:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FeatureTestNode.cpp:213`
- **`FeatureTest:ListenForCommunication`** *(depuração)*  
  Após "StartListening", espera a IA (qualquer uma ou "Entity") terminar a comunicação "Name" e dispara "CommunicationEncountered" e "Success". Atenção: o timeout compara o tempo de um quadro com "Timeout", então "Failure" praticamente nunca dispara. Requer o GameSDK.
  - Entradas: `StartListening:Any`, `StopListening:Any`, `Name:String`, `Timeout:Float`, `Entity:EntityId`
  - Saídas: `CommunicationEncountered:Bool`, `Success:Bool`, `Failure:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FeatureTestNode.cpp:1341`
- **`FeatureTest:SimulateInput`** *(depuração)*  
  Envia ao jogador local uma ação de input pelo nome ("Press", "Hold" ou "Release", com "Value" de 0 a 1) e dispara a saída correspondente. Serve para teste automatizado. Requer o GameSDK.
  - Entradas: `ActionInput:String`, `Press:Any`, `Hold:Any`, `Release:Any`, `Value:Float`
  - Saídas: `Pressed:Void`, `Held:Void`, `Released:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FeatureTestNode.cpp:1501`
- **`FeatureTest:WatchCodeCheckpoint`** *(depuração)*  
  Entre "StartWatching" e "StopWatching", conta quantas vezes um checkpoint de código C++ foi atingido; no Stop emite a contagem do intervalo, "Found"/"NotFound" e o total. Requer o GameSDK.
  - Entradas: `StartWatching:Any`, `Name:String`, `StopWatching:Any`
  - Saídas: `Count:Int`, `Found:Bool`, `NotFound:Bool`, `TotalHits:Int`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FeatureTestNode.cpp:1159`

## Game

- **`Game:CheckPlatform`**  
  Ao receber "Check", repassa o mesmo valor pela saída da plataforma em que o código foi compilado (PC, PS4 ou XboxOne). No Windows sempre sai por "PC".
  - Entradas: `Check:Any`
  - Saídas: `PC:Any`, `PS4:Any`, `XboxOne:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPlatformNode.cpp:65`
- **`Game:DifficultyLevel`**  
  Ao ativar "Trigger", pulsa a saída da dificuldade atual (g_difficultyLevel de 1 a 4 mapeia para Easy, Normal, Hard e Delta). Com o valor 0 nada dispara. Requer o GameSDK.
  - Entradas: `Trigger:Any`
  - Saídas: `Easy:Void`, `Normal:Void`, `Hard:Void`, `Delta:Void`, `PostHumanWarrior:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1790`
- **`Game:FireSystemEvent`**  
  Ao ativar "FireEvent" com "EventType" 0, emite o evento de sistema LEVEL_GAMEPLAY_START e dispara "FiredEvent"; outros valores não fazem nada. Requer o GameSDK.
  - Entradas: `FireEvent:Any`, `EventType:Int`
  - Saídas: `FiredEvent:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/GameNodes.cpp:551`
- **`Game:ForceFeedback`**  
  Toca, para ou para todos os efeitos de vibração do controle, escolhendo efeito, controle, intensidade e atraso. Só age quando a entrada de entidade corresponde ao jogador local; não tem saídas.
  - Entradas: `entityId:EntityId`, `Controller:Int`, `EffectName:String`, `Play:Any`, `Intensity:Float`, `Delay:Float`, `Stop:Any`, `StopAll:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInputNode.cpp:328`
- **`Game:ForceFeedbackTweaker`**  
  Depois de "Activate", adiciona a cada quadro uma vibração manual com as intensidades "HighPass" e "LowPass" até receber "Deactivate".
  - Entradas: `entityId:EntityId`, `LowPass:Float`, `HighPass:Float`, `Activate:Any`, `Deactivate:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInputNode.cpp:329`
- **`Game:GetEntityState`**  
  Ao ativar "Get", devolve o nome do estado Lua atual da entidade alvo, ou os textos "invalid entity" / "invalid script" em caso de falha.
  - Entradas: `entityId:EntityId`, `Get:Any`
  - Saídas: `State:String`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:837`
- **`Game:GetGameRulesEntityId`** *(depuração)*  
  Ao ativar "Get", devolve o EntityId da entidade de GameRules atual, ou 0 se não houver (normalmente só existe com o jogo rodando).
  - Entradas: `Get:Any`
  - Saídas: `EntityId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:3574`
- **`Game:GetSupportedGameRulesForMap`**  
  Ao ativar "Get", devolve os GameRules suportados pelo mapa informado, separados por "|". Se o nome estiver vazio ou o mapa não for encontrado, nenhuma saída dispara.
  - Entradas: `Get:Any`, `Mapname:String`
  - Saídas: `GameRules:String`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:836`
- **`Game:GiveAchievement`**  
  "Trigger" concede ao jogador a conquista escolhida (o código só aceita os valores 0-7 e 24-28; a opção "TheImproviser" (32) da lista é recusada, e os nomes das opções 24-28 não correspondem à enumeração atual de conquistas); "LevelComplete" registra a fase atual como concluída nas estatísticas, exceto a fase "tutorial". Sem saídas. Requer o GameSDK.
  - Entradas: `Trigger:Any`, `Achievement:Int`, `LevelComplete:Any`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/AchievementNode.cpp:201`
- **`Game:IsDemo`**  
  Ao ativar, pulsa "isDemo", "isDemo2" ou "isDemo3" conforme a CVar g_devDemo (1 a 3); com 0 nada dispara. Requer o GameSDK.
  - Entradas: `check:Any`
  - Saídas: `isDemo:Bool`, `isDemo2:Bool`, `isDemo3:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/GameNodes.cpp:553`
- **`Game:IsLevelOfType`**  
  Ao ativar "Check", informa se a fase carregada é do tipo "Type". O código não verifica se há fase carregada, então use só com um nível aberto.
  - Entradas: `Check:Any`, `Type:String`
  - Saídas: `Result:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:838`
- **`Game:IsZoomToggling`**  
  Ao ativar "Check", pulsa "Enabled" ou "Disabled" conforme o zoom por alternância (cl_zoomToggle) esteja ligado. Requer o GameSDK.
  - Entradas: `Check:Any`
  - Saídas: `Enabled:Bool`, `Disabled:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/GameNodes.cpp:554`
- **`Game:LockPlayer`**  
  "Enable" limita a visão do jogador a um cone de yaw/pitch em torno da direção atual e liga um action filter; "Disable" remove ambos. Dispara "Enabled"/"Disabled". Requer o GameSDK.
  - Entradas: `Enable:Any`, `Disable:Any`, `ViewLimitYaw:Float`, `ViewLimitPitch:Float`, `actionFilter_ActionFilter:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowLockPlayerNode.cpp:107`
- **`Game:MP:SetEquipmentLoadout`**  
  Ao ativar "Set" com uma entidade alvo (ator), seleciona o pacote de equipamento "pack" do jogador local e marca troca pendente nas GameRules. Destinado a multiplayer. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Set:Any`, `pack:Int`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/FlowWeaponCustomizationNodes.cpp:371`
- **`Game:ObjectEvent`** *(avançado)*  
  Ao ativar "Trigger", envia um evento de game object pelo nome, com um parâmetro de texto, para a entidade alvo; sem alvo, transmite para todos. Sem saídas.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `EventName:String`, `EventParam:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:835`
- **`Game:PauseGameUpdate`**  
  "Pause"/"Unpause" pausam ou retomam a atualização do jogo (opcionalmente desligando/ligando os action maps) e "Query" informa o estado. Destinado a grafos de UI: num grafo de fase a pausa pode impedir que o próprio grafo mande o "Unpause".
  - Entradas: `Pause:Any`, `Unpause:Any`, `AffectsActionMap:Bool`, `Query:Any`
  - Saídas: `IsPaused:Void`, `NotPaused:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowGameNodes.cpp:839`
- **`Game:RoundTrigger`** *(avançado)*  
  Dispara "Begin" (com atraso "DelayBegin") no início de partida ou rodada, "SuddenDeath" na morte súbita e "End" no fim. Depende dos eventos de rodada das GameRules. Requer o GameSDK.
  - Entradas: `DelayBegin:Float`
  - Saídas: `Begin:Any`, `SuddenDeath:Any`, `End:Any`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2397`
- **`Game:SaveGame`**  
  "Save" cria um save (opcionalmente esperando o jogador sair do ar) e "Load" carrega o save "Name" ("$LAST" carrega o último); "EnableSave"/"DisableSave" permitem ou bloqueiam salvar. No editor não salva de verdade, só dispara "SaveOrLoadDone". Requer o GameSDK.
  - Entradas: `Save:Any`, `Load:Any`, `Name:String`, `Desc:String`, `EnableSave:Any`, `DisableSave:Any`, `DelaySaveIfPlayerInAir:Bool`
  - Saídas: `SaveOrLoadDone:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/GameNodes.cpp:555`
- **`Game:ScriptCommand`** *(avançado)*  
  Fonte não encontrada: nenhum registro deste nó em Code/, Engine/, Editor/ ou Templates/, então o comportamento não foi verificado. O catálogo só mostra as entradas t_Activate e Command e a saída Done.
  - Entradas: `t_Activate:Bool`, `Command:String`
  - Saídas: `Done:Bool`
- **`Game:SetPostEffectParam`** *(depuração)*  
  Ao ser ativado em qualquer entrada, grava o valor "ParamFloat" no parâmetro de pós-efeito "ParamName" do motor 3D. O valor permanece até ser alterado de novo. Requer o GameSDK.
  - Entradas: `Set:Any`, `ParamName:String`, `ParamFloat:Float`
  - Saídas: `Set:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/GameNodes.cpp:552`
- **`Game:Start`**  
  Dispara "output" uma vez quando o jogo começa; "InGame" e "InEditor" dizem em qual ambiente pode disparar (no editor também pode disparar ao carregar ou reiniciar o grafo, mesmo sem entrar em jogo). Fora do editor não dispara se a entidade dona do grafo estiver marcada para não ser serializada (ex.: camada desativada).
  - Entradas: `InGame:Bool`, `InEditor:Bool`
  - Saídas: `output:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStartNode.cpp:52`
- **`Game:TutorialPlayedSP`**  
  Marca ou desmarca no perfil que o tutorial single player já foi jogado (salvando o perfil), e "GetFlagState" devolve essa marca em "HasBeenPlayed". Requer o GameSDK.
  - Entradas: `FlagTutorialAsPlayed:Any`, `FlagTutorialAsNOTPlayed:Any`, `GetFlagState:Any`
  - Saídas: `HasBeenPlayed:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/AchievementNode.cpp:202`
- **`Game:WeaponSensor`**  
  Monitora as armas do jogador alvo: após "Enable", avisa troca de arma, modo de disparo, tiros, zoom, recarga, falta de munição e dados atuais; "Get" lê na hora. A entidade alvo precisa ser o jogador (NPCs não funcionam). Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Get:Any`, `Enable:Any`, `Disable:Any`
  - Saídas: `OnWeaponChange:Void`, `OnFiremodeChange:Void`, `OnShoot:Void`, `OnZoom:Void`, `OnReloaded:Void`, `OnOutOfAmmo:Void`, `OnStartFire:Void`, `OnStopFire:Void`, `OnAmmoPoolChanged:Void`, `WeaponId:EntityId`, `WeaponName:String`, `FireModeName:String`, `IsMelee:Bool`, `AmmoName:String`, `AmmoCount:Int`, `ClipSize:Int`, `AmmoPool:Int`, `Spread:Float`, `Zoomed:Bool`, `ZoomMode:Int`, `ZoomName:String`, `CurrZoomStep:Int`, `MaxZoomStep:Int`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowActorSensor.cpp:1789`

## GameEntity

- **`GameEntity:Containers:Actions`** *(avançado)*  
  Age sobre todas as entidades do container alvo: esconder, mostrar (de uma vez ou NumEntitiesFrame por frame), remover do jogo (e esvaziar) ou chamar um módulo de Flow Graph para cada uma. Cada ação tem sua saída de confirmação; ModuleRun é falso se o módulo não existir.
  - Entradas: `entityId:EntityId`, `HideEntities:Any`, `NumEntitiesFrame:Int`, `UnhideEntities:Any`, `RemoveEntitiesFromGame:Any`, `RunModule:Any`, `ModuleName:String`
  - Saídas: `Hidden:Void`, `Unhidden:Void`, `Removed:Void`, `ModuleRun:Void`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1249`
- **`GameEntity:Containers:Add/Remove Entity`** *(avançado)*  
  Adiciona ou remove do container alvo a entidade InputEntityId, ou todas as entidades de outro container (SrcContainerId), e emite ContainerSize. O alvo deve ser uma entidade do tipo EntityContainer.
  - Entradas: `entityId:EntityId`, `InputEntityId:EntityId`, `AddEntity:Any`, `RemoveEntity:Any`, `SrcContainerId:EntityId`, `AddContainerOfEntities:Any`, `RemoveContainerOfEntities:Any`
  - Saídas: `ContainerSize:Int`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1246`
- **`GameEntity:Containers:Clear`** *(avançado)*  
  ClearContainer retira todas as entidades do container alvo, sem apagá-las do jogo, e dispara Done. O alvo deve ser uma entidade do tipo EntityContainer.
  - Entradas: `entityId:EntityId`, `ClearContainer:Any`
  - Saídas: `Done:Any`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1248`
- **`GameEntity:Containers:Filters`** *(avançado)*  
  Apply pega os membros do container alvo e os filtra por mais próximo, mais distante (limite FilterValue em relação a RefEntityId ou RefPosition) ou sorteio, devolvendo até 6 ids e Done. Pode copiar o resultado para OutputContainerId (opcionalmente limpando antes) ou movê-lo com SplitContainer.
  - Entradas: `entityId:EntityId`, `Apply:Any`, `Filters:Int`, `FilterValue:Float`, `RefEntityId:EntityId`, `RefPosition:Vec3`, `OutputContainerId:EntityId`, `OutputSize:Int`, `ClearOutputContainer:Bool`, `SplitContainer:Bool`
  - Saídas: `Done:Void`, `Member1:EntityId`, `Member2:EntityId`, `Member3:EntityId`, `Member4:EntityId`, `Member5:EntityId`, `Member6:EntityId`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1256`
- **`GameEntity:Containers:Listener`** *(avançado)*  
  Observa o container alvo e, a cada entidade adicionada, removida ou quando esvazia, emite o tamanho e o pulso do evento. Não tem gatilho.
  - Entradas: `entityId:EntityId`
  - Saídas: `ContainerSize:Int`, `EventEntityAdded:Void`, `EventEntityRemoved:Void`, `EventContainerEmpty:Void`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1255`
- **`GameEntity:Containers:Merge`** *(avançado)*  
  Junta no container alvo as entidades de SrcContainerId: Merge esvazia o container de origem e Copy o mantém; emite o tamanho resultante em GroupSize. Os dois precisam ser containers; se ambos os gatilhos chegarem juntos vale Copy.
  - Entradas: `entityId:EntityId`, `SrcContainerId:EntityId`, `Merge:Any`, `Copy:Any`
  - Saídas: `GroupSize:Int`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1247`
- **`GameEntity:Containers:QueryContainerId`** *(avançado)*  
  DoQuery informa a quantos containers a entidade alvo (aqui o membro, não o container) pertence e devolve até 4 ids, com 0 nas saídas que sobrarem.
  - Entradas: `entityId:EntityId`, `DoQuery:Any`
  - Saídas: `ContainerCount:Int`, `ContainerId1:Int`, `ContainerId2:Int`, `ContainerId3:Int`, `ContainerId4:Int`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1252`
- **`GameEntity:Containers:QueryContainerSize`** *(avançado)*  
  DoQuery devolve quantas entidades há no container alvo. O alvo deve ser uma entidade do tipo EntityContainer.
  - Entradas: `entityId:EntityId`, `DoQuery:Any`
  - Saídas: `ContainerSize:Int`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1250`
- **`GameEntity:Containers:QueryEntityByIndex`** *(avançado)*  
  DoQuery devolve o membro de número Index do container alvo (começa em 1) com Success; índice fora da faixa devolve 0 com Error.
  - Entradas: `entityId:EntityId`, `DoQuery:Any`, `Index:Int`
  - Saídas: `MemberId:EntityId`, `Success:Void`, `Error:Void`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1254`
- **`GameEntity:Containers:QueryIsInContainer`** *(avançado)*  
  DoQuery verifica se a entidade Id está no container alvo e emite Result mais True ou False. Com AutomaticCheck também dispara quando ela é adicionada ou removida.
  - Entradas: `entityId:EntityId`, `DoQuery:Any`, `Id:EntityId`, `AutomaticCheck:Bool`
  - Saídas: `Result:Bool`, `True:Void`, `False:Void`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1253`
- **`GameEntity:Containers:QueryRandomEntity`** *(avançado)*  
  DoQuery devolve uma entidade aleatória do container alvo, ou 0 se estiver vazio. O alvo deve ser uma entidade do tipo EntityContainer.
  - Entradas: `entityId:EntityId`, `DoQuery:Any`
  - Saídas: `RandomEntityId:EntityId`
  - Fonte: `Code/CryEngine/CryAction/EntityContainers/FlowEntityContainerNodes.cpp:1251`

## HUD

- **`HUD:AddModelToPostRender`**  
  Ao ativar "Add", acrescenta um modelo (com escala, posição, rotação, animação e área na tela) à cena criada pelo SetupModelPostRender. Sem esse setup não faz nada; sem saídas. Requer o GameSDK.
  - Entradas: `Add:Any`, `Model:String`, `Scale:Float`, `Animation:String`, `PlaySpeed:Float`, `EntityPos:Vec3`, `EntityRot:Vec3`, `EntityContinuousRot:Vec3`, `ScreenUV:Vec3`, `ScreenU2V2:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/ModelToHudFlowNodes.cpp:233`
- **`HUD:BattleAreaListener`**  
  Dispara quando o jogador sai ou volta à área de batalha, conforme "Event"; na saída também emite "DeathTimer". Requer o GameSDK.
  - Entradas: `Event:Int`
  - Saídas: `EventFired:Void`, `DeathTimer:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHudEventsNodes.cpp:781`
- **`HUD:EntityTrackedListener`**  
  Dispara quando entidades são adicionadas ou removidas do radar, filtrando por classe e, com "MissionOnly", por objetivos de missão. Processa um evento por quadro. Requer o GameSDK.
  - Entradas: `MissionOnly:Bool`, `Class:String`, `CustomClasses:String`
  - Saídas: `EntityAdded:Void`, `EntityRemoved:Void`, `Entity:EntityId`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHudEventsNodes.cpp:780`
- **`HUD:HUDEventListener`**  
  Após "Enable", dispara quando o evento de HUD escolhido ocorre, com o id da entidade, o nome e os parâmetros separados por vírgula. No código atual o filtro "Class" é ignorado (a condição é sempre verdadeira). Requer o GameSDK.
  - Entradas: `Enable:Any`, `Disable:Any`, `Event:String`, `Class:String`, `CustomClasses:String`
  - Saídas: `Fired:EntityId`, `EventName:String`, `Parameter:String`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHudEventsNodes.cpp:778`
- **`HUD:MissionStateListener`**  
  Dispara quando um objetivo de missão muda de estado (exceto mudanças silenciosas), com nome, descrição, status e se é secundário. Requer o GameSDK.
  - Entradas: nenhuma
  - Saídas: `StateChanged:Void`, `PrimaryName:String`, `PrimaryDescription:String`, `SecondaryName:String`, `SecondaryDescription:String`, `Status:Int`, `IsSecondary:Bool`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHudEventsNodes.cpp:779`
- **`HUD:SendHUDEvent`**  
  Ao ativar "Trigger", envia o evento de HUD escolhido, anexando o id da entidade alvo se houver, e emite "Sent" e o nome do evento. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Event:String`
  - Saídas: `Sent:EntityId`, `EventName:String`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHudEventsNodes.cpp:777`
- **`HUD:SetupModelPostRender`**  
  "Start" prepara a renderização de modelos 3D dentro de um movieclip da UI Flash, com três luzes e luz ambiente; "Shutdown" libera e desliga a textura. Use antes do AddModelToPostRender. Requer o GameSDK.
  - Entradas: `Start:Any`, `Shutdown:Any`, `uiMovieclips_MovieClip:String`, `AmbientLightColor:Vec3`, `AmbientLightStrength:Float`, `LightColor1:Vec3`, `LightColor2:Vec3`, `LightColor3:Vec3`, `DebugScale:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/ModelToHudFlowNodes.cpp:232`
- **`HUD:SilhouetteOutline`**  
  "Activate" aplica um contorno colorido na entidade alvo e "Deactivate" o remove. Precisa de alvo; sem saídas. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Activate:Any`, `Deactivate:Any`, `Color:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHudEventsNodes.cpp:782`

## Image

- **`Image:3DHudInterference`** *(avançado)*  
  Aplica interferência, falhas e barras coloridas no HUD 3D. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas. Ao carregar um save, a interferência é resetada para desligada.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `Amount:Float`, `DistruptScale:Float`, `DistruptMovementScale:Float`, `RandomGrainStrengthScale:Float`, `RandomFadeStrengthScale:Float`, `NoiseStrength:Float`, `ChromaShiftDistance:Float`, `ChromaShiftStrength:Float`, `RandFrequency:Float`, `ItemFilterStrength:Float`, `DofInterferenceStrength:Float`, `BarScale:Float`, `BarColorMultiplier:Float`, `clr_3DHudInterference_BarColor:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1083`
- **`Image:ColorCorrection`** *(avançado)*  
  Aplica correção global de cor (CMYK, brilho, contraste, saturação e matiz) pelos parâmetros de post-process; desligar volta esses valores ao padrão. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `Global_User_ColorC:Float`, `Global_User_ColorM:Float`, `Global_User_ColorY:Float`, `Global_User_ColorK:Float`, `Global_User_Brightness:Float`, `Global_User_Contrast:Float`, `Global_User_Saturation:Float`, `Global_User_ColorHue:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1065`
- **`Image:ColorGradient`** *(avançado)*  
  Ao ativar o trigger, faz a transição da LUT de color grading para a textura indicada no tempo dado. Sem saídas; a textura é pré-carregada no precache.
  - Entradas: `Trigger:Any`, `tex_TexturePath:String`, `TransitionTime:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/ColorGradientManager.cpp:93`
- **`Image:ControlPlayerHealthEffect`**  
  Assume o controle do efeito de tela de vida do jogador, com a intensidade informada; Disable devolve o controle ao jogo. Em cutscene também liga e desliga o efeito.
  - Entradas: `Enable:Any`, `Disable:Any`, `Intensity:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowPostFXNodes.cpp:72`
- **`Image:EffectAlienInterference`** *(avançado)*  
  Aplica interferência visual com cor de tinta; desligar zera a quantidade e restaura a cor. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `AlienInterference_Amount:Float`, `clr_AlienInterference_Color:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1080`
- **`Image:EffectBloodSplats`** *(avançado)*  
  Mostra manchas de sangue na tela; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `BloodSplats_Type:Int`, `BloodSplats_Amount:Float`, `BloodSplats_Spawn:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1074`
- **`Image:EffectDepthOfField`** *(avançado)*  
  Controla o depth of field do usuário (distância, faixa de foco, desfoque, CoC máximo); é preciso também Dof_User_Active verdadeiro para ver o efeito. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `Dof_User_Active:Bool`, `Dof_User_FocusDistance:Float`, `Dof_User_FocusRange:Float`, `Dof_User_BlurAmount:Float`, `Dof_MaxCoC:Float`, `Dof_CenterWeight:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1077`
- **`Image:EffectFrost`** *(avançado)*  
  Cobre a tela com o efeito de congelamento; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `ScreenFrost_Amount:Float`, `ScreenFrost_CenterAmount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1070`
- **`Image:EffectGhosting`** *(avançado)*  
  Deixa rastros da imagem anterior (ghosting); desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `ImageGhosting_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1075`
- **`Image:EffectGhostVision`** *(avançado)*  
  Efeito de visão fantasma sem as portas Enabled/Disabled que a classe base espera: a base trata GhostVision_Bool1 como o liga (falso desliga) e GhostVision_Bool2 ativado com verdadeiro, sem Bool1 ativado junto, como o desliga. Ao ligar, só GhostVision_Bool3, as três GhostVision_Amount e a cor são gravados no motor. Desligar zera as flags e restaura a cor de outro parâmetro (clr_GhostVision_TintColor), mas não zera as intensidades gravadas. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Não há saídas.
  - Entradas: `entityId:EntityId`, `GhostVision_Bool1:Bool`, `GhostVision_Bool2:Bool`, `GhostVision_Bool3:Bool`, `GhostVision_Amount1:Float`, `GhostVision_Amount2:Float`, `GhostVision_Amount3:Float`, `clr_GhostVision_Color:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1076`
- **`Image:EffectRainDrops`** *(avançado)*  
  Mostra pingos de chuva na lente e umidade; desligar zera as duas quantidades. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `RainDrops_Amount:Float`, `RainDrops_SpawnTimeDistance:Float`, `RainDrops_Size:Float`, `RainDrops_SizeVariation:Float`, `Moisture_Amount:Float`, `Moisture_Hardness:Float`, `Moisture_DropletAmount:Float`, `Moisture_Variation:Float`, `Moisture_Speed:Float`, `Moisture_FogAmount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1081`
- **`Image:EffectVolumetricScattering`** *(avançado)*  
  Liga o efeito de espalhamento volumétrico de tela; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `VolumetricScattering_Amount:Float`, `VolumetricScattering_Tilling:Float`, `VolumetricScattering_Speed:Float`, `clr_VolumetricScattering_Color:Vec3`, `VolumetricScattering_Type:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1078`
- **`Image:EffectWaterDroplets`** *(avançado)*  
  Mostra gotas de água na tela (saída da água); desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `WaterDroplets_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1072`
- **`Image:EffectWaterFlow`** *(avançado)*  
  Mostra água escorrendo na tela; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `WaterFlow_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1073`
- **`Image:FilterBlur`** *(avançado)*  
  Aplica desfoque de tela inteira; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `FilterBlurring_Type:Int`, `FilterBlurring_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1066`
- **`Image:FilterChromaShift`** *(avançado)*  
  Aplica separação cromática; desligar zera a quantidade do usuário. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `FilterChromaShift_User_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1069`
- **`Image:FilterDirectionalBlur`** *(avançado)*  
  Aplica desfoque direcional segundo o vetor informado; desligar zera o vetor. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `Global_DirectionalBlur_Vec:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1079`
- **`Image:FilterGrain`** *(avançado)*  
  Aplica granulação na imagem; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `FilterGrain_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1071`
- **`Image:FilterRadialBlur`** *(avançado)*  
  Aplica desfoque radial com quantidade, centro na tela e raio; desligar zera a quantidade. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `FilterRadialBlurring_Amount:Float`, `FilterRadialBlurring_ScreenPosX:Float`, `FilterRadialBlurring_ScreenPosY:Float`, `FilterRadialBlurring_Radius:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1067`
- **`Image:FilterSharpen`** *(avançado)*  
  Aplica nitidez à tela; desligar volta a quantidade para 1 (neutro). Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `FilterSharpening_Type:Int`, `FilterSharpening_Amount:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1068`
- **`Image:FilterVisualArtifacts`** *(avançado)*  
  Aplica artefatos de vídeo (vsync, interlace, onda de sincronismo, grão, chroma shift, máscara e tinta); desligar restaura todos os padrões. Só age na ativação, para o jogador local (com entidade alvo, ela precisa ser o jogador; sem alvo, apenas no cliente). Ativar Disabled, ou alterar parâmetros com Enabled falso, desliga o efeito; não há saídas.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `Disabled:Bool`, `VisualArtifacts_Vsync:Float`, `VisualArtifacts_VsyncFreq:Float`, `VisualArtifacts_Interlacing:Float`, `VisualArtifacts_InterlacingTile:Float`, `VisualArtifacts_InterlacingRot:Float`, `VisualArtifacts_SyncWavePhase:Float`, `VisualArtifacts_SyncWaveFreq:Float`, `VisualArtifacts_SyncWaveAmplitude:Float`, `FilterArtifacts_ChromaShift:Float`, `FilterArtifacts_Grain:Float`, `clr_VisualArtifacts_ColorTint:Vec3`, `tex_VisualArtifacts_Mask:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1082`
- **`Image:ScreenFader`** *(avançado)*  
  FadeOut escurece a tela até a cor/textura no tempo dado e FadeIn a revela, enviando a cor por frame e FadedOut ou FadedIn ao terminar. Após FadeOut a tela permanece coberta até um FadeIn ou reinício do graph.
  - Entradas: `FadeGroup:Int`, `FadeIn:Any`, `FadeOut:Any`, `UseCurColor:Bool`, `FadeInTime:Float`, `FadeOutTime:Float`, `color_FadeColor:Vec3`, `tex_TextureName:String`, `UpdateAlways:Bool`
  - Saídas: `FadedIn:Void`, `FadedOut:Void`, `CurColor:Vec3`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowFadeNode.cpp:528`
- **`Image:SetShadowMode`**  
  Ao ativar, troca o modo de sombras do motor 3D para o número em Mode. Sem saídas e sem restaurar o modo anterior.
  - Entradas: `Activate:Any`, `ShadowMode:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineEffectsNodes.cpp:1084`

## Input

- **`Input:ActionMaps:ActionFilter`** *(avançado)*  
  Enable/Disable ligam ou desligam o filtro de ações escolhido e disparam Enabled/Disabled. O filtro é desligado no initialize e quando o nó é destruído; o estado é salvo no save.
  - Entradas: `Enable:Any`, `Disable:Any`, `actionFilter_Filter:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowActionMapNodes.cpp:867`
- **`Input:ActionMaps:ActionListener`**  
  Depois de Enable, observa a ação "actionmap:acao" e dispara Pressed, Released e, via callback da ação, Hold e Value (as saídas Enabled e Disabled nunca são ativadas). Começa desligado a cada initialize; com entidade alvo só reage se ela for o listener da action map, e ignora com jogo pausado ou console aberto.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `actionMapActions_Action:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`, `Pressed:String`, `Released:String`, `Hold:String`, `Value:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowActionMapNodes.cpp:865`
- **`Input:ActionMaps:ActionMap`**  
  Enable/Disable ligam ou desligam uma action map e, com entidade alvo, a tornam listener dela. Com Except verdadeiro, todas as outras action maps são desabilitadas.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Except:Bool`, `actionMaps_ActionMap:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowActionMapNodes.cpp:868`
- **`Input:ActionMaps:ActionMapManager`**  
  Enable ou Disable liga/desliga o gerenciador de action maps inteiro, com opção de reset. Desligar bloqueia todas as ações do jogo até religar.
  - Entradas: `Enable:Any`, `Disable:Any`, `ResetState:Bool`
  - Saídas: `Enabled:Void`, `Disabled:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowActionMapNodes.cpp:866`
- **`Input:ActionMaps:GetDefaultActionEntity`**  
  Get devolve o id da entidade padrão das action maps; com AutoUpdate ligado, também avisa sempre que ela mudar.
  - Entradas: `Get:Any`, `AutoUpdate:Bool`
  - Saídas: `EntityId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowActionMapNodes.cpp:864`
- **`Input:ActionMaps:SetDefaultActionEntity`**  
  No Set, define a entidade alvo como entidade padrão das action maps, apenas se a porta de update for verdadeira, e dispara OnSet. OnSet sai mesmo quando update é falso e nada muda; precisa de entidade alvo.
  - Entradas: `entityId:EntityId`, `Set:Any`, `UpdateExisting:Bool`
  - Saídas: `OnSet:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowActionMapNodes.cpp:863`
- **`Input:ControlScheme`**  
  Em Check, repassa o sinal para a saída do esquema de controle atual: teclado, teclado e mouse, Xbox One ou PS4.
  - Entradas: `Check:Any`
  - Saídas: `Keyboard:Any`, `KeyboardMouse:Any`, `XBoxOneController:Any`, `PS4Controller:Any`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesInput.cpp:764`
- **`Input:ControlSchemeListener`**  
  Após StartListening dispara a saída do esquema atual e depois a cada troca de esquema; StopListening encerra.
  - Entradas: `StartListening:Any`, `StopListening:Any`
  - Saídas: `Keyboard:Any`, `KeyboardMouse:Any`, `XBoxOneController:Any`, `PS4Controller:Any`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesInput.cpp:765`
- **`Input:GrammarManagement`**  
  Habilita ou desabilita uma gramática de voz e reporta Enabled, Disabled ou NotLoaded. No PC apenas devolve Enabled/Disabled imediatamente, sem efeito real.
  - Entradas: `Enable:Any`, `Disable:Any`, `GrammarName:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`, `NotLoaded:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowKinectNodesDurango.cpp:404`
- **`Input:MouseButtonInfo`**  
  Depois de Enable, envia o número do botão (1 a 8) ao pressionar e soltar e o valor da roda, se as respectivas opções estiverem verdadeiras.
  - Entradas: `Enable:Any`, `Disable:Any`, `MouseButton:Bool`, `MouseWheel:Bool`
  - Saídas: `MousePressed:Int`, `MouseReleased:Int`, `MouseWheel:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMouseInfo.cpp:952`
- **`Input:MouseCoords`**  
  Envia posição do mouse na tela, ponto projetado no mundo (plano distante) e o deslocamento, quando o mouse se move. A leitura começa só depois de Enable e as opções World/Screen/Delta precisam estar verdadeiras.
  - Entradas: `Enable:Any`, `Disable:Any`, `World:Bool`, `Screen:Bool`, `Delta:Bool`
  - Saídas: `World:Vec3`, `ScreenX:Int`, `ScreenY:Int`, `DeltaScreenX:Int`, `DeltaScreenY:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMouseInfo.cpp:951`
- **`Input:MouseCursor`**  
  Show e Hide mostram ou escondem o cursor do sistema e disparam Done. O initialize e a destruição do nó desfazem o Show feito por ele.
  - Entradas: `Show:Any`, `Hide:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMouseInfo.cpp:954`
- **`Input:MouseEntitiesInBox`**  
  No Get, no frame seguinte coloca no container informado as entidades com física, visíveis, cuja projeção toca o retângulo de tela (o ator do jogador é ignorado). O container precisa ser criado antes e a saída Done nunca é ativada pelo código. A descrição registrada (cursor do mouse) está errada.
  - Entradas: `Get:Any`, `ContainerId:Int`, `ScreenX:Int`, `ScreenY:Int`, `ScreenX2:Int`, `ScreenY2:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMouseInfo.cpp:955`
- **`Input:MouseRayCast`**  
  Depois de Enable, a cada frame lança um raio a partir do cursor e, ao acertar, envia posição, normal e entidade atingida; o tipo de raio filtra terreno, rígidos, estáticos, água ou seres vivos. Pode ignorar entidades de um container; sem acerto não há saída.
  - Entradas: `Enable:Any`, `Disable:Any`, `RayType:Int`, `EntitiesToIgnore:Int`
  - Saídas: `HitPos:Vec3`, `HitNormal:Vec3`, `EntityId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMouseInfo.cpp:953`
- **`Input:MoveOverlay`**  
  Enable envia ao jogador local um movimento (X, Y e peso) que se mistura ao input dele; Disable ou o initialize removem. Os valores são lidos só na ativação de Enable.
  - Entradas: `Enable:Any`, `Disable:Any`, `MoveX:Float`, `MoveY:Float`, `Weight:Float`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowNodesInput.cpp:763`
- **`Input:SpeechRecognition`**  
  Enable/Disable ligam ou desligam o reconhecimento de voz do Kinect, sem saídas. Só funciona em Xbox One com Kinect.
  - Entradas: `Enable:Any`, `Disable:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowKinectNodesDurango.cpp:402`
- **`Input:SpeechRecognitionEnabled`**  
  Consulta se o Kinect está habilitado ou se a gramática foi inicializada e dispara True ou False; no PC sempre dispara False.
  - Entradas: `IsEnabled:Any`, `IsGrammarInitialised:Any`
  - Saídas: `True:Void`, `False:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowKinectNodesDurango.cpp:401`
- **`Input:SpeechRecognitionListener`**  
  Depois de Enable, dispara a saída quando o comando de voz recebido é igual ao da porta Command. Só funciona em Xbox One com Kinect.
  - Entradas: `Enable:Any`, `Disable:Any`, `CommandID:String`
  - Saídas: `Active:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowKinectNodesDurango.cpp:403`

## Interpol

- **`Interpol:Color`**  
  Ao ativar Start, interpola de StartValue a EndValue durante Time segundos com a curva escolhida, emitindo Value periodicamente; Stop interrompe e também dispara Done. No fim, Done é acionado junto com o último valor (antes dele na ordem interna). Igual ao Vec3, mas as entradas usam seletor de cor.
  - Entradas: `Start:Any`, `Stop:Any`, `color_StartValue:Vec3`, `color_EndValue:Vec3`, `Time:Float`, `UpdateFrequency:Float`, `Easing:Int`
  - Saídas: `Value:Vec3`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:352`
- **`Interpol:Easing`**  
  Ao ativar a razão (0 a 1), devolve o valor dela passado pela curva de easing escolhida. Só calcula; não anima no tempo.
  - Entradas: `Ratio:Float`, `Easing:Int`
  - Saídas: `Result:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:691`
- **`Interpol:Float`**  
  Ao ativar Start, interpola de StartValue a EndValue durante Time segundos com a curva escolhida, emitindo Value periodicamente; Stop interrompe e também dispara Done. No fim, Done é acionado junto com o último valor (antes dele na ordem interna). Trabalha com float.
  - Entradas: `Start:Any`, `Stop:Any`, `StartValue:Float`, `EndValue:Float`, `Time:Float`, `UpdateFrequency:Float`, `Easing:Int`
  - Saídas: `Value:Float`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:352`
- **`Interpol:Int`**  
  Ao ativar Start, interpola de StartValue a EndValue durante Time segundos com a curva escolhida, emitindo Value periodicamente; Stop interrompe e também dispara Done. No fim, Done é acionado junto com o último valor (antes dele na ordem interna). Trabalha com inteiro (as frações são cortadas).
  - Entradas: `Start:Any`, `Stop:Any`, `StartValue:Int`, `EndValue:Int`, `Time:Float`, `UpdateFrequency:Float`, `Easing:Int`
  - Saídas: `Value:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:352`
- **`Interpol:SmoothColor`**  
  Quando Value é ativada, a saída persegue o alvo suavemente (amortecimento com tempo Time), partindo de InitialValue, e emite a cada frame; dispara Done ao chegar a cerca de 1% do alvo. É o mesmo código do SmoothVec3, usado para cores.
  - Entradas: `InitialValue:Vec3`, `Value:Vec3`, `Time:Float`
  - Saídas: `Value:Vec3`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:565`
- **`Interpol:SmoothFloat`**  
  Quando Value é ativada, a saída persegue o alvo suavemente (amortecimento com tempo Time), partindo de InitialValue, e emite a cada frame; dispara Done ao chegar a cerca de 1% do alvo. Trabalha com float.
  - Entradas: `InitialValue:Float`, `Value:Float`, `Time:Float`
  - Saídas: `Value:Float`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:565`
- **`Interpol:SmoothInt`**  
  Versão inteira do suavizador; exige igualdade exata para terminar e corta as frações a cada frame, então (pelo código) pode parar 1 antes do alvo e nunca disparar Done. Prefira SmoothFloat.
  - Entradas: `InitialValue:Int`, `Value:Int`, `Time:Float`
  - Saídas: `Value:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:565`
- **`Interpol:SmoothVec3`**  
  Quando Value é ativada, a saída persegue o alvo suavemente (amortecimento com tempo Time), partindo de InitialValue, e emite a cada frame; dispara Done ao chegar a cerca de 1% do alvo. Trabalha com Vec3.
  - Entradas: `InitialValue:Vec3`, `Value:Vec3`, `Time:Float`
  - Saídas: `Value:Vec3`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:565`
- **`Interpol:Vec3`**  
  Ao ativar Start, interpola de StartValue a EndValue durante Time segundos com a curva escolhida, emitindo Value periodicamente; Stop interrompe e também dispara Done. No fim, Done é acionado junto com o último valor (antes dele na ordem interna). Trabalha com Vec3.
  - Entradas: `Start:Any`, `Stop:Any`, `StartValue:Vec3`, `EndValue:Vec3`, `Time:Float`, `UpdateFrequency:Float`, `Easing:Int`
  - Saídas: `Value:Vec3`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowInterpolNodes.cpp:352`

## Inventory

- **`Inventory:AmmoRemoveAll`**  
  Zera a munição do inventário do ator e, com "RemoveFromWeapon", também a dos pentes de todas as armas.
  - Entradas: `entityId:EntityId`, `Remove:Any`, `RemoveFromWeapon:Bool`
  - Saídas: `Out:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:854`
- **`Inventory:EquipPackAdd`**  
  Aplica um equipment pack ao ator: "Add" soma ao inventário (senão substitui) e "SelectPrimary" equipa a arma principal; depois dispara "Done".
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `equip_Pack:String`, `Add:Bool`, `SelectPrimary:Bool`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:855`
- **`Inventory:HolsterItem`**  
  "Holster" guarda e "UnHolster" volta a sacar o item do jogador local; a entrada de entidade é ignorada.
  - Entradas: `Holster:Any`, `UnHolster:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:851`
- **`Inventory:ItemAdd`**  
  Dá ao jogador local o item "item"; com "Unique" ligado não duplica e a saída sai falsa se já tiver. Não funciona com NPCs.
  - Entradas: `entityId:EntityId`, `add:Any`, `item:String`, `ItemType:String`, `Unique:Bool`
  - Saídas: `out:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:847`
- **`Inventory:ItemCheck`**  
  Ao ativar "check", verifica se o ator alvo (ou o jogador em singleplayer) tem o item e emite booleano, pulso "True"/"False" e o ItemId.
  - Entradas: `entityId:EntityId`, `check:Any`, `item:String`, `ItemType:String`
  - Saídas: `out:Bool`, `False:Void`, `True:Void`, `ItemId:EntityId`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:850`
- **`Inventory:ItemRemove`**  
  Remove o item do inventário do jogador local e informa se ele existia. Não funciona com NPCs.
  - Entradas: `entityId:EntityId`, `Remove:Any`, `item:String`, `ItemType:String`
  - Saídas: `out:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:848`
- **`Inventory:ItemRemoveAll`**  
  Remove todos os itens do inventário do jogador local e dispara "Done". Não funciona com NPCs.
  - Entradas: `entityId:EntityId`, `Activate:Any`
  - Saídas: `Done:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:849`
- **`Inventory:ItemSelect`**  
  Faz o ator equipar o item "Item" se ele estiver no inventário; a saída informa sucesso ou falha.
  - Entradas: `entityId:EntityId`, `Activate:Any`, `Item:String`
  - Saídas: `Done:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:852`
- **`Inventory:ItemSelected`**  
  Com "Active" recebendo verdadeiro, avisa classe, nome e id sempre que o ator troca de item; "Check" consulta o item atual na hora. A escuta só começa quando "Active" recebe um valor.
  - Entradas: `entityId:EntityId`, `Active:Bool`, `Check:Any`
  - Saídas: `ItemClass:String`, `ItemName:String`, `ItemId:EntityId`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:853`
- **`Inventory:PlayerInventoryRestore`** *(avançado)*  
  Ao ativar "Trigger", restaura o inventário guardado antes pelo nó Store e dispara "Done".
  - Entradas: `Trigger:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:857`
- **`Inventory:PlayerInventoryStore`** *(avançado)*  
  Ao ativar "Trigger", guarda o inventário do jogador para a transição de fase e dispara "Done".
  - Entradas: `Trigger:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowInventoryNodes.cpp:856`

## Iterator

- **`Iterator:GetEntities`**  
  Start monta a lista e emite a primeira entidade; cada Next emite a seguinte (ou Immediate emite todas de uma vez), com Count e Done. Se nada for encontrado, só Done é acionado (sem EntityId nem Count). Atenção (pelo código): Immediate com Limit > 0 e mais de Limit+1 resultados entra em loop infinito e trava; e Limit permite uma entidade a mais nesse modo. Percorre todas as entidades do nível, filtradas por Type.
  - Entradas: `Start:Any`, `Next:Any`, `Limit:Int`, `Immediate:Bool`, `Type:Int`
  - Saídas: `EntityId:EntityId`, `Count:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityIterator.cpp:672`
- **`Iterator:GetEntitiesInArea`**  
  Start monta a lista e emite a primeira entidade; cada Next emite a seguinte (ou Immediate emite todas de uma vez), com Count e Done. Se nada for encontrado, só Done é acionado (sem EntityId nem Count). Atenção (pelo código): Immediate com Limit > 0 e mais de Limit+1 resultados entra em loop infinito e trava; e Limit permite uma entidade a mais nesse modo. Acha a entidade de área pelo nome e usa apenas a caixa envolvente dela (não o formato exato; em área Shape a caixa vem só dos pontos, sem a altura), só entidades com física; se o nome estiver errado, consulta a origem do mundo.
  - Entradas: `Start:Any`, `Next:Any`, `Limit:Int`, `Immediate:Bool`, `Type:Int`, `Area:String`
  - Saídas: `EntityId:EntityId`, `Count:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityIterator.cpp:568`
- **`Iterator:GetEntitiesInBox`**  
  Start monta a lista e emite a primeira entidade; cada Next emite a seguinte (ou Immediate emite todas de uma vez), com Count e Done. Se nada for encontrado, só Done é acionado (sem EntityId nem Count). Atenção (pelo código): Immediate com Limit > 0 e mais de Limit+1 resultados entra em loop infinito e trava; e Limit permite uma entidade a mais nesse modo. Procura na caixa Min..Max e só acha entidades com física.
  - Entradas: `Start:Any`, `Next:Any`, `Limit:Int`, `Immediate:Bool`, `Type:Int`, `Min:Vec3`, `Max:Vec3`
  - Saídas: `EntityId:EntityId`, `Count:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityIterator.cpp:518`
- **`Iterator:GetEntitiesInBoxByClass`**  
  Start monta a lista e emite a primeira entidade; cada Next emite a seguinte (ou Immediate emite todas de uma vez), com Count e Done. Se nada for encontrado, só Done é acionado (sem EntityId nem Count). Atenção (pelo código): Immediate com Limit > 0 e mais de Limit+1 resultados entra em loop infinito e trava; e Limit permite uma entidade a mais nesse modo. Procura num cubo de meio-lado Size entidades com física cuja classe apareça como trecho do texto ClassName (nome vazio não acha nada; 'AnimDoor' também aceita a classe 'Door').
  - Entradas: `Start:Any`, `Next:Any`, `Limit:Int`, `Immediate:Bool`, `ClassName:String`, `Center:Vec3`, `Size:Float`
  - Saídas: `EntityId:EntityId`, `Count:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityIterator.cpp:342`
- **`Iterator:GetEntitiesInSphere`**  
  Start monta a lista e emite a primeira entidade; cada Next emite a seguinte (ou Immediate emite todas de uma vez), com Count e Done. Se nada for encontrado, só Done é acionado (sem EntityId nem Count). Atenção (pelo código): Immediate com Limit > 0 e mais de Limit+1 resultados entra em loop infinito e trava; e Limit permite uma entidade a mais nesse modo. Apesar do nome, procura num cubo de meio-lado Range em volta de Pos, só entidades com física.
  - Entradas: `Start:Any`, `Next:Any`, `Limit:Int`, `Immediate:Bool`, `Type:Int`, `Center:Vec3`, `Range:Float`
  - Saídas: `EntityId:EntityId`, `Count:Int`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityIterator.cpp:290`

## Logic

- **`Logic:All`**  
  Dispara quando todas as entradas CONECTADAS (até 6) já foram ativadas pelo menos uma vez, independentemente do valor. Dispara uma única vez até a porta Reset ser ativada; entrada só com valor digitado, sem ligação, não conta.
  - Entradas: `in1:Any`, `in2:Any`, `in3:Any`, `in4:Any`, `in5:Any`, `in6:Any`, `Reset:Any`
  - Saídas: `Out:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:402`
- **`Logic:AND`**  
  Avalia A e B quando uma entrada é ativada e emite Out (true/false) mais o pulso True ou False. Com Always desligado só emite quando o resultado muda; não emite na inicialização. Resultado é A E B.
  - Entradas: `A:Bool`, `B:Bool`, `Always:Bool`
  - Saídas: `out:Bool`, `true:Bool`, `false:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:95`
- **`Logic:Any`**  
  Repassa para a saída o valor de qualquer uma das 10 entradas assim que ela é ativada. Se várias chegam juntas, a saída é acionada para cada uma e fica o valor da última.
  - Entradas: `in1:Any`, `in2:Any`, `in3:Any`, `in4:Any`, `in5:Any`, `in6:Any`, `in7:Any`, `in8:Any`, `in9:Any`, `in10:Any`
  - Saídas: `out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:230`
- **`Logic:Blocker`**  
  Deixa o valor de In passar quando Block é false. Só reage quando In é ativada (mudar Block não reenvia nada), mas na inicialização do grafo com Block=false o valor de In já é emitido.
  - Entradas: `Block:Bool`, `In:Any`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:283`
- **`Logic:Condition`**  
  Quando In é ativada, repassa o valor pela saída OnTrue ou OnFalse conforme a condição guardada. A condição é definida por Condition (valor) ou pelos pulsos SetTrue/SetFalse, e mudar só a condição não emite nada.
  - Entradas: `Condition:Bool`, `In:Any`, `CondFalse:Any`, `CondTrue:Any`
  - Saídas: `OnFalse:Any`, `OnTrue:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowConditionNode.cpp:6`
- **`Logic:ConditionInverse`**  
  Tem duas entradas de dados (True e False) e uma saída: deixa passar apenas a que corresponde à condição guardada, no momento em que ela é ativada. Trocar a condição sozinha não reenvia o valor.
  - Entradas: `Condition:Bool`, `CondFalse:Any`, `CondTrue:Any`, `True:Any`, `False:Any`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowConditionNode.cpp:93`
- **`Logic:CountBlocker`**  
  Repassa In até atingir Limit passagens e depois bloqueia; Reset zera a contagem (processado depois de In no mesmo instante). Com Limit 0 nada passa.
  - Entradas: `In:Any`, `Reset:Any`, `Limit:Int`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:591`
- **`Logic:DeMultiplexer`**  
  Envia o valor de entrada para a saída indicada por Index (0 a 7, com volta). Mode: sempre, só quando a entrada é ativada, ou só quando Index é ativado; as outras saídas não são zeradas, e nos dois últimos modos emite já na inicialização.
  - Entradas: `Index:Int`, `Mode:Int`, `Input:Any`
  - Saídas: `Port0:Any`, `Port1:Any`, `Port2:Any`, `Port3:Any`, `Port4:Any`, `Port5:Any`, `Port6:Any`, `Port7:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/MultiplexerNode.cpp:83`
- **`Logic:Gate`**  
  Porteira com estado: repassa In enquanto aberta; Open abre, Close fecha e Closed define o estado por valor (também o estado inicial). O estado vai no save.
  - Entradas: `In:Any`, `Closed:Bool`, `Open:Any`, `Close:Any`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:328`
- **`Logic:Indexer`**  
  Emite o número (1 a 8) da entrada que acabou de ser ativada; se várias chegam juntas, vence a de maior número. Emite 0 na inicialização.
  - Entradas: `Port1:Any`, `Port2:Any`, `Port3:Any`, `Port4:Any`, `Port5:Any`, `Port6:Any`, `Port7:Any`, `Port8:Any`
  - Saídas: `out:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/IndexerNode.cpp:8`
- **`Logic:Multiplexer`**  
  Escolhe uma das 8 entradas pelo Index (usa só os 3 bits baixos, então 8 volta a 0) e repassa o valor. Mode: sempre, só quando a entrada escolhida é ativada, ou só quando Index é ativado; no modo 'sempre' não emite na inicialização, nos outros dois emite.
  - Entradas: `Index:Int`, `Mode:Int`, `Port0:Any`, `Port1:Any`, `Port2:Any`, `Port3:Any`, `Port4:Any`, `Port5:Any`, `Port6:Any`, `Port7:Any`
  - Saídas: `out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/MultiplexerNode.cpp:8`
- **`Logic:NoSerializeOnce`**  
  Igual ao Once, mas o estado não é salvo no save e só é zerado na inicialização quando rodando no editor (ou pela porta Reset), então continua 'já disparado' ao carregar um save no jogo.
  - Entradas: `Input1:Any`, `Reset:Any`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:669`
- **`Logic:NOT`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o inverso do booleano de entrada, mesmo que o valor não tenha mudado.
  - Entradas: `in:Bool`
  - Saídas: `out:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:140`
- **`Logic:Once`**  
  Repassa só o primeiro sinal recebido nas 6 entradas e bloqueia os demais até Reset ou reinicialização do grafo. Se várias entradas chegarem no mesmo instante, todas passam; o estado vai no save.
  - Entradas: `Input1:Any`, `Input2:Any`, `Input3:Any`, `Input4:Any`, `Input5:Any`, `Input6:Any`, `Reset:Any`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:516`
- **`Logic:OnChange`**  
  Guarda o último booleano (começa em false) e só emite quando a entrada muda em relação a ele; se já começa true, emite na inicialização. O valor guardado não é salvo no save nem zerado ao reinicializar o grafo.
  - Entradas: `in:Bool`
  - Saídas: `out:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:182`
- **`Logic:OR`**  
  Avalia A e B quando uma entrada é ativada e emite Out (true/false) mais o pulso True ou False. Com Always desligado só emite quando o resultado muda; não emite na inicialização. Resultado é A OU B.
  - Entradas: `A:Bool`, `B:Bool`, `Always:Bool`
  - Saídas: `out:Bool`, `true:Bool`, `false:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:110`
- **`Logic:RandomSelect`**  
  Ao ativar In, sorteia entre Min e Max quantas saídas disparar e escolhe essa quantidade entre as saídas conectadas, sem repetir na mesma rodada. Também dispara na inicialização do grafo.
  - Entradas: `In:Any`, `outMin:Int`, `outMax:Int`
  - Saídas: `Out1:Any`, `Out2:Any`, `Out3:Any`, `Out4:Any`, `Out5:Any`, `Out6:Any`, `Out7:Any`, `Out8:Any`, `Out9:Any`, `Out10:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:744`
- **`Logic:RandomTrigger`**  
  A cada In dispara uma saída conectada aleatória sem repetir até todas saírem; então aciona Done e recomeça o ciclo. Reset recomeça o ciclo antes.
  - Entradas: `In:Any`, `Reset:Any`
  - Saídas: `Out1:Any`, `Out2:Any`, `Out3:Any`, `Out4:Any`, `Out5:Any`, `Out6:Any`, `Out7:Any`, `Out8:Any`, `Out9:Any`, `Out10:Any`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:839`
- **`Logic:Sequentializer`**  
  A cada In envia o valor para a próxima saída conectada, em rodízio (ou ao contrário com Reverse). Open/Close/Closed bloqueiam a passagem e Reset volta ao começo.
  - Entradas: `In:Any`, `Closed:Bool`, `Open:Any`, `Close:Any`, `Reset:Any`, `Reverse:Bool`
  - Saídas: `Out1:Any`, `Out2:Any`, `Out3:Any`, `Out4:Any`, `Out5:Any`, `Out6:Any`, `Out7:Any`, `Out8:Any`, `Out9:Any`, `Out10:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:1025`
- **`Logic:XOR`**  
  Avalia A e B quando uma entrada é ativada e emite Out (true/false) mais o pulso True ou False. Com Always desligado só emite quando o resultado muda; não emite na inicialização. Resultado é verdadeiro só quando A e B são diferentes.
  - Entradas: `A:Bool`, `B:Bool`, `Always:Bool`
  - Saídas: `out:Bool`, `true:Bool`, `false:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowLogicNodes.cpp:125`

## Material

- **`Material:EntityMaterialChange`**  
  Set aplica o material escolhido à entidade alvo (slot -1 = entidade inteira), Reset volta ao original e Get devolve em Value o nome do material atual. Serialize salva a troca no savegame; no editor o original é restaurado na inicialização do grafo.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Get:Any`, `slot:Int`, `mat_Material:String`, `Reset:Any`, `Serialize:Bool`
  - Saídas: `Value:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMaterialNodes.cpp:988`
- **`Material:EntityMaterialParams`**  
  Lê ou grava parâmetros float e de cor do material de um slot da entidade alvo; na primeira escrita clona o material, para não afetar outros objetos. Grava ao ativar os valores e lê com Get.
  - Entradas: `entityId:EntityId`, `Get:Any`, `Slot:Int`, `SubMtlId:Int`, `ParamFloat:String`, `ValueFloat:Float`, `ParamColor:String`, `color_ValueColor:Vec3`
  - Saídas: `ValueFloat:Float`, `ValueColor:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMaterialNodes.cpp:990`
- **`Material:MaterialClone`**  
  Clone cria e aplica uma cópia própria do material no slot da entidade alvo e dispara Cloned; Reset remove o material do slot e dispara Reset. Na inicialização do grafo o material do slot também é removido.
  - Entradas: `entityId:EntityId`, `Clone:Any`, `Reset:Any`, `Slot:Int`
  - Saídas: `Cloned:Void`, `Reset:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMaterialNodes.cpp:991`
- **`Material:MaterialParams`** *(avançado)*  
  Lê (Get) ou grava (ativando ValueFloat ou color_ValueColor) parâmetros do material nomeado e sub-material, que precisa já estar carregado. Altera o material compartilhado, afetando tudo que o usa, e não restaura o valor original.
  - Entradas: `Get:Any`, `mat_Material:String`, `SubMtlId:Int`, `ParamFloat:String`, `ValueFloat:Float`, `ParamColor:String`, `color_ValueColor:Vec3`, `Serialize:Bool`
  - Saídas: `ValueFloat:Float`, `ValueColor:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMaterialNodes.cpp:989`
- **`Material:SetObjectMaterial`**  
  Activate troca o material dos render nodes do tipo ObjectType (brush, vegetação, decal etc.) que estiverem em Position, sem precisar de entidade. Um novo disparo ou a reinicialização do grafo restaura os anteriores; sem saídas.
  - Entradas: `mat_Material:String`, `ObjectType:Int`, `Position:Vec3`, `Activate:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEngineNodes.cpp:769`

## MaterialFX

- **`MaterialFX:FlashGotoAndPlayOnObject`**  
  Trigger manda a animação Flash do objeto indicado em ObjectPath, na entidade alvo, saltar e tocar em FrameName ou FrameNumber. Done dispara sempre, mesmo que nada tenha sido encontrado.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `ObjectPath:String`, `FrameName:String`, `FrameNumber:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryAction/MaterialEffects/MaterialHUDFXNodes.cpp:535`
- **`MaterialFX:FlashHandleFSCommand`**  
  Enable registra o nó como receptor dos fscommand do Flash da entidade alvo e emite OnEvent, CommandName e CommandParam; DisableHandlingOnEvent (padrão ligado) para de escutar após o primeiro. Só há um receptor por player Flash.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `DisableHandlingOnEvent:Bool`
  - Saídas: `OnEvent:Void`, `CommandName:Void`, `CommandParam:Void`
  - Fonte: `Code/CryEngine/CryAction/MaterialEffects/MaterialHUDFXNodes.cpp:536`
- **`MaterialFX:FlashInvokeOnObject`**  
  Trigger chama a função ActionScript Function, com um inteiro e um float, na textura Flash do primeiro material renderizável (inclusive sub-materiais) da entidade alvo. Sem saídas.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Function:String`, `Integer:Int`, `Float:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/MaterialEffects/MaterialHUDFXNodes.cpp:534`
- **`MaterialFX:HUDEndFX`**  
  Trigger avisa o sistema de Material Effects que o efeito terminou, desativando o grafo. Sem esse disparo o mesmo efeito não pode reiniciar.
  - Entradas: `Trigger:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/MaterialEffects/MaterialHUDFXNodes.cpp:533`
- **`MaterialFX:HUDStartFX`**  
  Ponto de entrada de um efeito de Material FX: quando o sistema de Material Effects inicia o grafo, dispara Started e entrega Distance, Param1, Param2, Intensity e BlendOutTime. Só funciona em grafos de Libs/MaterialEffects, que precisam ter também HUDEndFX.
  - Entradas: `Start:Any`
  - Saídas: `Started:Void`, `Distance:Float`, `Param1:Float`, `Param2:Float`, `Intensity:Float`, `BlendOutTime:Float`
  - Fonte: `Code/CryEngine/CryAction/MaterialEffects/MaterialHUDFXNodes.cpp:532`

## Math

- **`Math:Abs`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o valor absoluto.
  - Entradas: `A:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:947`
- **`Math:Add`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A + B.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:200`
- **`Math:AnglesToDir`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, converte ângulos em graus no vetor de direção 'para frente' (eixo Y). A saída de roll sai em radianos, apesar de a entrada ser em graus.
  - Entradas: `angles:Vec3`
  - Saídas: `dir:Vec3`, `roll:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2002`
- **`Math:ArcCosinus`**  
  Calcula arco-cosseno em graus só quando a entrada é ativada. Armadilha no código: a entrada é multiplicada por pi/180 antes do cálculo, então o resultado sai errado para uso normal; prefira Math:CosinusInverse.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2557`
- **`Math:ArcSinus`**  
  Calcula arco-seno em graus só quando a entrada é ativada. Armadilha no código: a entrada é multiplicada por pi/180 antes do cálculo, então o resultado sai errado para uso normal; prefira Math:SinusInverse.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2498`
- **`Math:ArcTangens`**  
  Calcula arco-tangente em graus só quando a entrada é ativada. Armadilha no código: a entrada é multiplicada por pi/180 antes do cálculo, então o resultado sai errado para uso normal; prefira Math:TangentInverse.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2616`
- **`Math:Auto3DNoise`** *(avançado)*  
  Como o AutoNoise1D, mas gera um Vec3 com semente, frequência e amplitude separadas por eixo; só roda sozinho enquanto Active for true.
  - Entradas: `active:Bool`, `seed:Vec3`, `time:Float`, `frequency:Vec3`, `amplitude:Vec3`, `outputInterval:Float`, `resetInternalTimeOnDeactivate:Bool`
  - Saídas: `value:Vec3`, `currentTime:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAutoNoiseNodes.cpp:161`
- **`Math:AutoNoise1D`** *(avançado)*  
  Enquanto Active estiver true, avança um tempo interno e emite ruído a cada frame ou a cada OutputInterval segundos, junto com o tempo atual. Desativado, pode zerar o tempo, e ativar Time emite a amostra daquele instante.
  - Entradas: `active:Bool`, `seed:Int`, `time:Float`, `frequency:Float`, `amplitude:Float`, `outputInterval:Float`, `resetInternalTimeOnDeactivate:Bool`
  - Saídas: `value:Float`, `currentTime:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowAutoNoiseNodes.cpp:9`
- **`Math:BooleanFrom`**  
  Converte um booleano em pulso: a cada ativação aciona a saída correspondente a true ou a false.
  - Entradas: `Value:Bool`
  - Saídas: `False:Void`, `True:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1882`
- **`Math:BooleanTo`**  
  Converte pulsos em booleano: uma porta emite true e a outra false; se as duas chegam juntas vence a de true.
  - Entradas: `true:Any`, `false:Any`
  - Saídas: `out:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1841`
- **`Math:Calculate`**  
  Faz soma, subtração, multiplicação ou divisão (escolhida por Operation) somente quando a porta de disparo é ativada. Divisão por zero dá 0; mudar A ou B sozinho não recalcula.
  - Entradas: `DoCalc:Any`, `Op:Int`, `A:Float`, `B:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:25`
- **`Math:Ceil`**  
  Arredonda para cima só quando a entrada é ativada (não na inicialização); a saída é float.
  - Entradas: `A:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2674`
- **`Math:Clamp`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, limita o valor ao intervalo Min..Max.
  - Entradas: `in:Float`, `min:Float`, `max:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1628`
- **`Math:Cosinus`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o cosseno do ângulo dado em GRAUS.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2209`
- **`Math:CosinusInverse`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, limita a entrada a -1..1 e emite o arco-cosseno em graus.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2328`
- **`Math:Counter`**  
  Soma 1 a cada ativação de in, zera com reset e volta a 0 ao atingir max (max 0 = sem limite). Só emite quando o número muda (e 0 na inicialização); o valor vai no save.
  - Entradas: `in:Any`, `reset:Any`, `max:Int`
  - Saídas: `count:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1371`
- **`Math:DirToAngles`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, converte um vetor de direção (mais um roll em graus) em ângulos em graus.
  - Entradas: `dir:Vec3`, `roll:Float`
  - Saídas: `angles:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2044`
- **`Math:Div`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A / B; divisão por zero devolve 0, sem erro.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:986`
- **`Math:Equal`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, compara A e B (tolerância 0,00001) e emite o booleano mais o pulso True ou False.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Bool`, `true:Void`, `false:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1143`
- **`Math:EqualCheck`**  
  Mesma comparação do Equal, mas só quando a porta Check é ativada.
  - Entradas: `A:Float`, `B:Float`, `Check:Any`
  - Saídas: `out:Bool`, `true:Void`, `false:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1195`
- **`Math:Floor`**  
  Arredonda para baixo só quando a entrada é ativada (não na inicialização); a saída é float.
  - Entradas: `A:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2731`
- **`Math:Geometry:SwitchCoordinateSpace`**  
  Converte posição e orientação para o espaço do pivô (GetIntoSpace) ou de volta para o mundo (GetOutOfSpace); se as duas chegam juntas vale GetIntoSpace. Não move entidades.
  - Entradas: `GetIntoPivotSpace:Any`, `GetOutOfPivotSpace:Any`, `Position:Vec3`, `Orientation:Vec3`, `PivotPosition:Vec3`, `PivotOrientation:Vec3`
  - Saídas: `Done:Void`, `Position:Vec3`, `Orientation:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowGeometryNodes.cpp:106`
- **`Math:Geometry:TransformInSpace`**  
  Ao ativar Calculate, aplica uma translação/rotação local, em torno de um pivô com posição e orientação próprias, a uma posição e orientação (graus) e emite o resultado e Done. Só faz a conta; não move nenhuma entidade.
  - Entradas: `Calc:Any`, `Position:Vec3`, `Orientation:Vec3`, `PivotPosition:Vec3`, `PivotOrientation:Vec3`, `Translation:Vec3`, `Rotation:Vec3`
  - Saídas: `Done:Void`, `Position:Vec3`, `Orientation:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowGeometryNodes.cpp:10`
- **`Math:InRange`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, testa se o valor está entre Min e Max (limites incluídos) e emite o booleano mais True ou False.
  - Entradas: `In:Float`, `Min:Float`, `Max:Float`
  - Saídas: `out:Bool`, `true:Void`, `false:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1077`
- **`Math:Less`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, testa A < B e emite o booleano mais o pulso True ou False.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Bool`, `true:Void`, `false:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1258`
- **`Math:LessCheck`**  
  Testa A < B somente quando a porta Check é ativada, emitindo o booleano mais True ou False.
  - Entradas: `A:Float`, `B:Float`, `Check:Any`
  - Saídas: `out:Bool`, `true:Void`, `false:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1310`
- **`Math:Mod`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o resto de A / B em ponto flutuante (fmod, mantém o sinal de A); não trate B = 0.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2787`
- **`Math:Mul`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A x B.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:282`
- **`Math:Noise1D`** *(avançado)*  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, amostra ruído Perlin 1D em frequency*x e multiplica por amplitude. Não evolui sozinho com o tempo.
  - Entradas: `x:Float`, `frequency:Float`, `amplitude:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNoiseNodes.h:21`
- **`Math:Noise3D`** *(avançado)*  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, amostra ruído Perlin 3D no vetor vezes frequency e multiplica por amplitude. Não evolui sozinho com o tempo.
  - Entradas: `v:Vec3`, `frequency:Float`, `amplitude:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNoiseNodes.h:68`
- **`Math:PortCounter`** *(avançado)*  
  Conta quantas das 16 entradas já foram usadas e o total de ativações, e dispara uma vez ao atingir cada limite; Reset zera. Atenção (pelo código): na inicialização todas as portas vêm marcadas como ativas, então começa em 16/16 e pode disparar os limites logo no início.
  - Entradas: `reset:Any`, `portThreshold:Int`, `totalThreshold:Int`, `in01:Any`, `in02:Any`, `in03:Any`, `in04:Any`, `in05:Any`, `in06:Any`, `in07:Any`, `in08:Any`, `in09:Any`, `in10:Any`, `in11:Any`, `in12:Any`, `in13:Any`, `in14:Any`, `in15:Any`, `in16:Any`
  - Saídas: `portCount:Int`, `totalCount:Int`, `portTrigger:Bool`, `totalTrigger:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1437`
- **`Math:Power`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A elevado a B.
  - Entradas: `base:Float`, `power:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:867`
- **`Math:Random`**  
  Ao ativar generate (e na inicialização do grafo) sorteia um float entre min e max e emite também a versão arredondada.
  - Entradas: `generate:Any`, `min:Float`, `max:Float`
  - Saídas: `out:Float`, `outRounded:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1581`
- **`Math:Reciprocal`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite 1/A, ou 0 se A for praticamente zero.
  - Entradas: `A:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:828`
- **`Math:Remainder`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, converte A e B para inteiro e emite o resto da divisão; B = 0 devolve 0.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1029`
- **`Math:Round`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, arredonda o número para o inteiro mais próximo.
  - Entradas: `In:Float`
  - Saídas: `outRounded:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:109`
- **`Math:SetColor`**  
  Emite a cor (Vec3) quando a porta set é ativada, inclusive na inicialização do grafo.
  - Entradas: `Set:Any`, `color_In:Vec3`
  - Saídas: `Out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1757`
- **`Math:SetInteger`**  
  Ao ativar a porta set, emite o inteiro da outra entrada; alterar só o valor não emite.
  - Entradas: `set:Any`, `in:Int`
  - Saídas: `out:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2127`
- **`Math:SetNumber`**  
  Ao ativar a porta set, emite o número da outra entrada; alterar só o número não emite.
  - Entradas: `set:Any`, `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2086`
- **`Math:SinCos`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite seno e cosseno do valor em RADIANOS (diferente dos nós Sinus/Cosinus, que usam graus).
  - Entradas: `in:Float`
  - Saídas: `sin:Float`, `cos:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1962`
- **`Math:Sinus`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o seno do ângulo dado em GRAUS.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2169`
- **`Math:SinusInverse`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, limita a entrada a -1..1 e emite o arco-seno em graus.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2288`
- **`Math:Sqrt`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite a raiz quadrada; número negativo gera valor inválido (NaN).
  - Entradas: `A:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:908`
- **`Math:Sub`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A - B.
  - Entradas: `A:Float`, `B:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:241`
- **`Math:Tangent`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite a tangente do ângulo dado em GRAUS.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2248`
- **`Math:TangentInverse`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o arco-tangente em graus.
  - Entradas: `in:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2367`
- **`Math:UpDownCounter`** *(avançado)*  
  Contador com Inc e Dec entre LowLimit e HighLimit, travando no limite ou dando a volta se Wrap for true. Ativar Preset define o valor (e a inicialização usa Preset e os limites); nesse mesmo instante Inc/Dec são ignorados.
  - Entradas: `Preset:Int`, `HighLimit:Int`, `LowLimit:Int`, `Dec:Bool`, `Inc:Bool`, `Wrap:Bool`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2407`
- **`Math:Wrap`**  
  Ao ativar Set, dá a volta no valor para que fique dentro de Min..Max (como um ângulo que passa de 360). Se Min > Max apenas registra aviso; Min = Max produz valor inválido.
  - Entradas: `Set:Any`, `Min:Float`, `Max:Float`, `Value:Float`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:2828`

## Minimap

- **`Minimap:EntityPos`** *(avançado)*  
  Igual ao de jogador, mas para a entidade alvo: Enable registra (pode registrar várias pelo mesmo nó), Disable remove, Get reenvia os valores atuais e cada movimento envia posição normalizada e rotação.
  - Entradas: `entityId:EntityId`, `Get:Any`, `Enable:Any`, `Disable:Any`
  - Saídas: `OnPosChange:Void`, `PosX:Float`, `PosY:Float`, `Rotation:Int`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowMinimapNodes.cpp:318`
- **`Minimap:MapInfo`** *(avançado)*  
  No Get, devolve nome, largura e altura do minimapa do nível, ou dispara InvalidMiniMap se o nível não tiver minimapa.
  - Entradas: `Get:Any`
  - Saídas: `OnGet:Void`, `MapFile:String`, `Width:Int`, `Height:Int`, `InvalidMiniMap:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowMinimapNodes.cpp:316`
- **`Minimap:PlayerPos`** *(avançado)*  
  Depois de Enable, a cada movimento do jogador local envia posição normalizada (0 a 1) no minimapa e rotação; Get reenvia os valores atuais.
  - Entradas: `Get:Any`, `Enable:Any`, `Disable:Any`
  - Saídas: `OnPosChange:Void`, `PosX:Float`, `PosY:Float`, `Rotation:Int`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowMinimapNodes.cpp:317`

## Mission

- **`Mission:GameToken`**  
  Fica ouvindo um GameToken e, a cada mudança, emite o valor e o resultado da comparação (igual/diferente); "FireOnStart" dispara também no início do jogo e "FireOnlyOnResultChange" limita as saídas de comparação a quando o resultado muda. A entrada do token precisa apontar para um token existente.
  - Entradas: `gametoken_Token:String`, `compare_Value:String`, `FireOnStart:Bool`, `FireOnlyOnResultChange:Bool`
  - Saídas: `Out:Any`, `Equal True:Any`, `Equal False:Any`, `Equals:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1246`
- **`Mission:GameTokenCheck`**  
  Ao ativar "Trigger", compara o GameToken com "CheckValue" (strings sem diferenciar maiúsculas) e emite o valor, "Result" e o pulso "True" ou "False". "CheckValue" vazio em token que não é string resulta em falso.
  - Entradas: `Trigger:Any`, `gametoken_Token:String`, `CheckValue:String`
  - Saídas: `OutValue:Any`, `Result:Bool`, `True:Void`, `False:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1244`
- **`Mission:GameTokenCheckMulti`**  
  Ao ativar "Trigger", compara o GameToken com até 8 valores e dispara "One_True" se algum for igual ou "All_False" se nenhum for.
  - Entradas: `Trigger:Any`, `gametoken_Token:String`, `Value1:String`, `Value2:String`, `Value3:String`, `Value4:String`, `Value5:String`, `Value6:String`, `Value7:String`, `Value8:String`
  - Saídas: `OutValue:Any`, `One_True:Void`, `All_False:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1245`
- **`Mission:GameTokenGet`**  
  Ao ativar "Trigger", lê o GameToken e emite o valor atual. Só lê sob demanda, não acompanha mudanças; se o token não existir, apenas avisa no log.
  - Entradas: `Trigger:Any`, `gametoken_Token:String`
  - Saídas: `OutValue:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1243`
- **`Mission:GameTokenModify`**  
  Ao ativar "Trigger", aplica set, soma, subtração, multiplicação ou divisão ao GameToken e emite o novo valor. "Type" precisa bater com o tipo do token (o padrão é string); operações sem sentido para o tipo (ex.: somar bool, multiplicar Vec3) não fazem nada e divisão por zero é ignorada.
  - Entradas: `Trigger:Any`, `gametoken_Token:String`, `Op:Int`, `Type:Int`, `Value:String`
  - Saídas: `OutValue:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1241`
- **`Mission:GameTokenSet`**  
  Ao ativar "Trigger", grava "Value" (convertido para o tipo do token) no GameToken e emite o valor resultante. O token precisa existir; se não existir só gera aviso no log.
  - Entradas: `Trigger:Any`, `gametoken_Token:String`, `Value:String`
  - Saídas: `OutValue:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1242`
- **`Mission:GameTokensLevelToLevelRestore`** *(avançado)*  
  Ao ativar "Trigger", restaura os valores guardados antes pelo nó Store; use no início da fase seguinte. Não tem saídas.
  - Entradas: `Trigger:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1248`
- **`Mission:GameTokensLevelToLevelStore`** *(avançado)*  
  Ao ativar "Trigger", guarda os valores de até 10 GameTokens para levá-los à próxima fase. Ative só com pelo menos um nome preenchido (o código não trata lista vazia).
  - Entradas: `Trigger:Any`, `gametoken_Token1:String`, `gametoken_Token2:String`, `gametoken_Token3:String`, `gametoken_Token4:String`, `gametoken_Token5:String`, `gametoken_Token6:String`, `gametoken_Token7:String`, `gametoken_Token8:String`, `gametoken_Token9:String`, `gametoken_Token10:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/GameTokenNode.cpp:1247`
- **`Mission:LoadNextLevel`**  
  Ao ativar "Trigger", agenda o fim da fase e o carregamento de "NextLevel". É ignorado durante time demo e não tem saídas.
  - Entradas: `Trigger:Any`, `NextLevel:String`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMissionNodes.cpp:42`

## Module

- **`Module:Call_TOD_street_light`**  
  Cria ou atualiza uma instância do módulo TOD_street_light ao ativar Call, repassando as entradas, e Cancel a encerra; dispara OnCalled com o id, depois Done ou Canceled. O módulo controla um poste: um timer de 5 s lê a hora e liga as duas luzes fora do intervalo 7–18 h (após atraso aleatório de 1–3 s), e a explosão do objeto quebrável as desliga de vez.
  - Entradas: `entityId:EntityId`, `Call:Any`, `Cancel:Any`, `GlobalController:Bool`, `InstanceID:Int`, `ContinuousInput:Bool`, `ContinuousOutput:Bool`, `Shadow:EntityId`, `Glow:EntityId`, `Breakable_Object:EntityId`
  - Saídas: `OnCalled:Int`, `Done:Any`, `Canceled:Any`
  - Fonte: Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:314 (graph: E:/archived-gamesdk-sample-57/gamesdk/libs/FlowgraphModules/TOD_street_light.xml)
- **`Module:Call_vr_setup`**  
  Cria ou atualiza uma instância do módulo vr_setup ao ativar Call, repassando as entradas, e Cancel a encerra; dispara OnCalled com o id, depois Done ou Canceled. O módulo prepara o jogo para VR quando r_StereoMode é 1 (CVars de câmera e movimento, remove armas, oculta o corpo, zoom para recentralizar o HMD).
  - Entradas: `entityId:EntityId`, `Call:Any`, `Cancel:Any`, `GlobalController:Bool`, `InstanceID:Int`, `ContinuousInput:Bool`, `ContinuousOutput:Bool`
  - Saídas: `OnCalled:Int`, `Done:Any`, `Canceled:Any`
  - Fonte: Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:314 (graph: E:/archived-gamesdk-sample-57/gamesdk/libs/FlowgraphModules/vr_setup.xml)
- **`Module:End_TOD_street_light`** *(oculto no menu)*  
  Ativar Success ou Cancel dentro do módulo TOD_street_light encerra a instância e avisa o nó Call; só a primeira ativação conta. No XML atual do módulo nada está ligado a ele, então a instância não termina sozinha.
  - Entradas: `Success:Any`, `Cancel:Any`
  - Saídas: nenhuma
  - Fonte: Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:176 (graph: E:/archived-gamesdk-sample-57/gamesdk/libs/FlowgraphModules/TOD_street_light.xml)
- **`Module:End_vr_setup`** *(oculto no menu)*  
  Ativar Success ou Cancel dentro do módulo vr_setup encerra a instância e avisa o nó Call; só a primeira ativação conta. No XML atual do módulo nada está ligado a ele, então a instância não termina sozinha.
  - Entradas: `Success:Any`, `Cancel:Any`
  - Saídas: nenhuma
  - Fonte: Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:176 (graph: E:/archived-gamesdk-sample-57/gamesdk/libs/FlowgraphModules/vr_setup.xml)
- **`Module:Start_TOD_street_light`** *(oculto no menu)*  
  Ponto de entrada dentro do módulo TOD_street_light: dispara Start quando a instância é criada, Update em chamadas seguintes e Cancel ao ser cancelada, entregando o id da entidade. Saídas extras: entidades Shadow, Glow e Breakable_Object. Só existe dentro do graph do módulo.
  - Entradas: nenhuma
  - Saídas: `EntityID:EntityId`, `Start:Any`, `Update:Any`, `Cancel:Any`, `Shadow:EntityId`, `Glow:EntityId`, `Breakable_Object:EntityId`
  - Fonte: Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:30 (graph: E:/archived-gamesdk-sample-57/gamesdk/libs/FlowgraphModules/TOD_street_light.xml)
- **`Module:Start_vr_setup`** *(oculto no menu)*  
  Ponto de entrada dentro do módulo vr_setup: dispara Start quando a instância é criada, Update em chamadas seguintes e Cancel ao ser cancelada, entregando o id da entidade. Só existe dentro do graph do módulo.
  - Entradas: nenhuma
  - Saídas: `EntityID:EntityId`, `Start:Any`, `Update:Any`, `Cancel:Any`
  - Fonte: Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:30 (graph: E:/archived-gamesdk-sample-57/gamesdk/libs/FlowgraphModules/vr_setup.xml)
- **`Module:Utils:InstanceCountListener`**  
  Envia o número de instâncias em execução do módulo sempre que uma é criada ou destruída, e ao ativar a porta do nome (-1 se o módulo não existe).
  - Entradas: `ModuleName:String`
  - Saídas: `Count:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:809`
- **`Module:Utils:UserIDToModuleID`**  
  Mantém um mapa de (módulo, id do usuário) para id de instância: Set grava e Get devolve a instância, ou o valor inválido se não houver. O mapa é apagado no initialize de qualquer nó deste tipo e não é salvo.
  - Entradas: `Get:Any`, `Set:Any`, `UserID:Int`, `ModuleName:String`, `InstanceID:Int`
  - Saídas: `ModuleId:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Modules/FlowModuleNodes.cpp:808`

## Movement

- **`Movement:MoveEntityTo`**  
  Start move a entidade alvo até Destination (mundo, pai ou local) por velocidade ou duração, com suavização inicial e final; Stop interrompe e DynamicUpdate permite mudar o destino durante o trajeto. Emite Current, Start, Stop, Finish (só ao chegar) e DoneTrigger (chegada ou parada); com física não estática e sem pai move por velocidade.
  - Entradas: `entityId:EntityId`, `Destination:Vec3`, `DynamicUpdate:Bool`, `ValueType:Int`, `Speed:Float`, `EaseDistance:Float`, `EaseOutDistance:Float`, `CoordSys:Int`, `Start:Any`, `Stop:Any`
  - Saídas: `Current:Vec3`, `Start:Void`, `Stop:Void`, `Finish:Void`, `DoneTrigger:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/OwnerLinearInterpolatorNode.cpp:497`
- **`Movement:RotateEntity`**  
  Gira continuamente a entidade alvo com Speed em graus por segundo por eixo, no referencial mundo ou local, e emite a rotação atual. Já começa a girar na inicialização do grafo, a menos que Paused esteja ligado.
  - Entradas: `entityId:EntityId`, `Speed:Vec3`, `Paused:Bool`, `Ref:Int`
  - Saídas: `Current:Vec3`, `CurrentRad:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/OwnerAngularRotationNode.cpp:162`
- **`Movement:RotateEntityToEx`**  
  Start gira a entidade alvo suavemente até Destination (graus) em um tempo ou a uma velocidade; Stop interrompe e DynamicUpdate aceita novo destino no meio. Emite a rotação atual, Start, Finish (só ao chegar) e Done (chegada ou parada).
  - Entradas: `entityId:EntityId`, `Destination:Vec3`, `DynamicUpdate:Bool`, `ValueType:Int`, `Value:Float`, `CoordSys:Int`, `Start:Any`, `Stop:Any`
  - Saídas: `Current:Vec3`, `CurrentRad:Vec3`, `Start:Void`, `Stop:Void`, `Finish:Void`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/OwnerAngularInterpolatorNode.cpp:380`

## Multiplayer

- **`Multiplayer:AttachToPath`**  
  "Attach" prende a entidade alvo a um caminho ("PathId") com velocidade e loop; emite "Started" e, sem loop, "Finished"; mudar "Speed" atualiza a velocidade. Só funciona em multiplayer. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Attach:Any`, `StartAtInitialNode:Bool`, `Loop:Bool`, `PathId:EntityId`, `Speed:Float`
  - Saídas: `Started:Void`, `Finished:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2402`
- **`Multiplayer:CheckCVar`** *(avançado)*  
  Ao ativar "Get", lê a CVar pelo nome e emite o valor nas saídas compatíveis com o tipo (inteiro/float preenchem bool, int e float; string só a de texto). CVar inexistente só gera log. Funciona também fora do multiplayer. Requer o GameSDK.
  - Entradas: `Get:Void`, `CVar:String`
  - Saídas: `BoolValue:Bool`, `IntValue:Int`, `FloatValue:Float`, `StringValue:String`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2407`
- **`Multiplayer:EnvironmentalWeaponListener`**  
  Escuta a arma ambiental alvo e dispara ao começar a arrancá-la, quando ela se solta e ao terminar. A entidade alvo precisa ter a extensão EnvironmentalWeapon. Requer o GameSDK.
  - Entradas: `entityId:EntityId`
  - Saídas: `OnRipStart:Void`, `OnRipDetach:Void`, `OnRipEnd:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2403`
- **`Multiplayer:GameOption`**  
  Define ("Set") ou lê ("Get") uma opção do modo de jogo na playlist. Fora do multiplayer não altera nem lê nada, mas "Done" dispara assim mesmo. Requer o GameSDK.
  - Entradas: `Set:Any`, `Get:Any`, `Option:String`, `Value:String`
  - Saídas: `Done:Void`, `Value:String`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2408`
- **`Multiplayer:GameState`**  
  Sem entradas: dispara quando começam pré-partida, partida e pós-partida, e no início (qualquer, primeira, última) e fim de rodada. Requer o GameSDK.
  - Entradas: nenhuma
  - Saídas: `OnPrematchStateStart:Void`, `OnInGameStateStart:Void`, `OnPostGameStateStart:Void`, `OnAnyNewRoundStart:Void`, `OnFirstRoundStart:Void`, `OnFinalRoundStart:Void`, `OnRoundEnd:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2406`
- **`Multiplayer:GameType`**  
  Ao ativar "GetGameType", emite o nome das GameRules atuais e pulsa a saída do modo de jogo correspondente. Não dispara sozinho no carregamento, apesar do que a ajuda das portas diz. Requer o GameSDK.
  - Entradas: `GetGameType:Any`
  - Saídas: `GameRulesName:String`, `SinglePlayer:Void`, `AllOrNothing:Void`, `Assault:Void`, `BombTheBase:Void`, `CaptureTheFlag:Void`, `Countdown:Void`, `CrashSite:Void`, `Extraction:Void`, `InstantAction:Void`, `TeamInstantAction:Void`, `PowerStruggle:Void`, `Gladiator:Void`, `DeathMatch:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2399`
- **`Multiplayer:GetClientTeamId`**  
  Ao ativar "Request", pulsa "Team0", "Team1" ou "Team2" conforme o time do jogador local. Requer o GameSDK.
  - Entradas: `Request:Any`
  - Saídas: `Team0:Void`, `Team1:Void`, `Team2:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2404`
- **`Multiplayer:HighlightEntity`**  
  Recebe "Highlight"/"Unhighlight" para a entidade alvo, mas no código atual só guarda o estado e registra ouvintes: não há nenhum destaque visual. Sem saídas. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Highlight:Any`, `Unhighlight:Any`, `Shoot:Bool`, `RequiresNanosuit:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2405`
- **`Multiplayer:IsMultiplayer`**  
  Ao ativar "Get", pulsa "True" se o jogo está em multiplayer, senão "False". Requer o GameSDK.
  - Entradas: `Get:Any`
  - Saídas: `True:Void`, `False:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2396`
- **`Multiplayer:IsServer`**  
  Ao ativar "IsServerCheck", pulsa "True" se esta máquina é o servidor (em singleplayer também é), senão "False". Requer o GameSDK.
  - Entradas: `IsServerCheck:Any`
  - Saídas: `True:Void`, `False:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2400`
- **`Multiplayer:MP`**  
  Acompanha a partida de multiplayer: avisa quando o jogador local sai do modo espectador ("EnteredGame") e o resultado vitória/derrota/empate. No código atual o aviso de "EndGameNear" por tempo ("GameEndTime") nunca dispara, porque a marca que o libera nunca é desligada; ele ainda pode sair (e depois "EndGameInvalid") quando as GameRules marcam uma entidade de objetivo. Requer o GameSDK.
  - Entradas: `GameEndTime:Float`
  - Saídas: `EnteredGame:Void`, `EndGameNear:Void`, `EndGameInvalid:Void`, `GameWon:Void`, `GameLost:Void`, `GameTied:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2398`
- **`Multiplayer:MsgListener`**  
  Com "Enable" ligado, dispara "Received" e "Value" quando chega uma mensagem cuja chave é igual a "Message".
  - Entradas: `Enable:Bool`, `Message:String`
  - Saídas: `Received:Void`, `Value:String`
  - Fonte: `Code/CryEngine/CryAction/Network/FlowNetMsgNodes.cpp:199`
- **`Multiplayer:MsgSender`**  
  Ao ativar "Send", envia pela rede uma mensagem (chave "Message" + "Value"); "Target" 0 é o destino padrão (cliente para servidor e vice-versa) e 1 é todos, incluindo o próprio. Sai "Done" ou "Error".
  - Entradas: `Message:String`, `Value:String`, `Target:Int`, `Send:Any`
  - Saídas: `Done:Void`, `Error:Void`
  - Fonte: `Code/CryEngine/CryAction/Network/FlowNetMsgNodes.cpp:198`
- **`Multiplayer:RequestPlaySequence`**  
  "Request" pede ao servidor que toque a sequência TrackView e "Listen" só acompanha; emite "Requested", "Started" e "Finished". Só funciona em multiplayer ou no editor. Requer o GameSDK.
  - Entradas: `Request:Any`, `Listen:Any`, `seq_Sequence_File:String`
  - Saídas: `Requested:Void`, `Started:Void`, `Finished:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/MPNodes.cpp:2401`

## Particle

- **`Particle:AttributeGet`**  
  Ao ativar, lê o atributo indicado na porta Attribute do emissor de partículas do slot 0 da entidade alvo e envia o valor. Sem emissor nada sai; atributo inexistente gera aviso no log e ativa Error.
  - Entradas: `entityId:EntityId`, `Get:Void`, `Attribute:String`
  - Saídas: `Value:Any`, `Error:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowParticle.cpp:204`
- **`Particle:AttributeSet`**  
  Ao ativar Set (ou quando Value chega), grava o valor no atributo indicado na porta Attribute do emissor do slot 0 da entidade alvo, convertendo para o tipo do atributo. Sem emissor nada acontece; atributo inexistente gera aviso no log e ativa Error.
  - Entradas: `entityId:EntityId`, `Set:Void`, `Attribute:String`, `Value:String`
  - Saídas: `Error:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowParticle.cpp:205`

## Physics

- **`Physics:ActionImpulse`**  
  activate aplica um impulso linear e/ou angular na entidade alvo, em coordenadas de mundo (padrão), pai ou locais, num ponto e parte opcionais (partIndex começa em 1). Normalmente é aplicado ao pai mais alto da hierarquia; exige física e não tem saídas.
  - Entradas: `entityId:EntityId`, `activate:Any`, `impulse:Vec3`, `angImpulse:Vec3`, `Point:Vec3`, `partIndex:Int`, `CoordSys:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1857`
- **`Physics:Awake`**  
  Ativar Awake com verdadeiro acorda a física da entidade alvo e com falso a coloca para dormir. Sem saídas.
  - Entradas: `entityId:EntityId`, `Awake:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1868`
- **`Physics:CameraProxy`** *(avançado)*  
  Create gera uma entidade auxiliar com esfera física articulada na pose da câmera, presa à EntityHost, e devolve seu id; reativar EntityHost realinha com a câmera. Se o host não tiver física, devolve o próprio host.
  - Entradas: `Create:Void`, `EntityHost:EntityId`
  - Saídas: `EntityCamera:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1865`
- **`Physics:CollisionListener`**  
  AddListener registra a entidade recebida como observada e, a cada colisão, emite as entidades, partes, ponto, normal, materiais de superfície e impulso, limitado por CollisionsPerFrame. Remove com RemoveListener ou RemoveAll; só um nó por entidade recebe.
  - Entradas: `AddListener:EntityId`, `CollisionsPerFrame:Int`, `IgnoreSameNode:Bool`, `OnlySameNode:Bool`, `RemoveListener:EntityId`, `RemoveAll:Void`
  - Saídas: `IdA:EntityId`, `PartIdA:Int`, `IdB:EntityId`, `PartIdB:Int`, `Point:Vec3`, `Normal:Vec3`, `SurfacetypeA:String`, `SurfacetypeB:String`, `HitImpulse:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1866`
- **`Physics:Constraint`** *(avançado)*  
  Create cria uma restrição física entre EntityA (precisa de física) e EntityB, ou o mundo, no ponto Point, com tipo, limites e força máxima; Break a remove. Devolve o Id e dispara Broken quando ela quebra por força, é rompida ou deixa de existir.
  - Entradas: `Create:Void`, `Break:Void`, `Id:Int`, `EntityA:EntityId`, `PartIdA:Int`, `EntityB:EntityId`, `PartIdB:Int`, `Type:Int`, `Point:Vec3`, `PointB:Vec3`, `LocalFrames:Bool`, `IgnoreCollisions:Bool`, `Breakable:Bool`, `ForceAwake:Bool`, `MoveEnforcement:Bool`, `MaxForce:Float`, `MaxTorque:Float`, `MaxForceRelative:Bool`, `TwistAxis:Vec3`, `MinTwist:Float`, `MaxTwist:Float`, `MaxBend:Float`, `Area:EntityId`
  - Saídas: `Id:Int`, `Broken:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1864`
- **`Physics:Dynamics`**  
  Enquanto active (padrão), emite a cada frame velocidade, aceleração, velocidade e aceleração angulares e massa da entidade alvo; Get faz uma única leitura. A entidade precisa estar fisicalizada.
  - Entradas: `entityId:EntityId`, `active:Bool`, `Get:Any`
  - Saídas: `v:Vec3`, `a:Vec3`, `w:Vec3`, `wa:Vec3`, `m:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1856`
- **`Physics:GetPhysId`**  
  Converte um EntityId no id da entidade física correspondente.
  - Entradas: `EntityId:EntityId`
  - Saídas: `PhysId:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1867`
- **`Physics:GetSkeleton`**  
  Get cria uma única vez uma entidade temporária SkeletonTmp que compartilha a física do personagem alvo e devolve seu id em SkeletonEntId.
  - Entradas: `entityId:EntityId`, `Get:Any`, `EntitySlot:Int`, `PhysIndex:Int`
  - Saídas: `SkeletonEntId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1870`
- **`Physics:ObjTypeSelection`**  
  Converte a escolha de tipo de objeto em um inteiro de flags ent_* da física, para alimentar os nós de RayCast. Emite na inicialização e quando a escolha muda.
  - Entradas: `ObjType:Int`
  - Saídas: `ObjType:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1859`
- **`Physics:Params:ArticulatedBody`**  
  Define parâmetros de corpo articulado (ragdoll): modo deitado, gravidade, amortecimento, sono, colisões e tipo de simulação. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `LyingModeNcolls:Float`, `LyingGravity:Vec3`, `LyingGravityz:Float`, `LyingGravityy:Float`, `LyingGravityx:Float`, `LyingDamping:Float`, `LyingSleepSpeed:Float`, `Grounded:Bool`, `CheckCollisions:Float`, `SimType:Int`, `LyingSimType:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:AutoDetachment`**  
  Define os limites Threshold e DetachDistance para o desprendimento automático de partes. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Threshold:Float`, `DetachDistance:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Buoyancy`**  
  Define o meio fluido visto pela entidade: densidade, amortecimento, resistência, limiar de sono e plano da água (normal e origem). Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `WaterDensity:Float`, `WaterDamping:Float`, `WaterResistance:Float`, `WaterSleepSpeed:Float`, `WaterNormal:Vec3`, `WaterOrigin:Vec3`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Cloth`**  
  Define parâmetros de tecido ou corpo mole: espessura, dureza, amortecimento, resistência do ar, vento, iterações e pressão. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Thickness:Float`, `MaxSafeStep:Float`, `Hardness:Float`, `DampingRatio:Float`, `AirResistance:Float`, `Wind:Vec3`, `WindVariance:Float`, `MaxIters:Float`, `Accuracy:Float`, `Friction:Float`, `ImpulseScale:Float`, `ExplosionScale:Float`, `CollisionImpulseScale:Float`, `MaxCollisionImpulse:Float`, `CollisionMask:Int`, `MassDecay:Float`, `StiffnessNorm:Float`, `StiffnessTang:Float`, `Pressure:Float`, `PressureSpeed:Float`, `DensityInside:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:CollisionClass`**  
  Adiciona ou, nas opções UNSET, remove bits de classe de colisão e de classes ignoradas da entidade. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `CollisionClass:Int`, `CollisionClassIgnore:Int`, `CollisionClassUNSET:Int`, `CollisionClassIgnoreUNSET:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Constraint`**  
  Cria, atualiza ou remove (Action) uma restrição física da entidade alvo com outra ou com o mundo, com pivô, eixos, limites em graus e forças máximas (negativas = inquebrável). Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `PhysEntityId:Int`, `Id:Int`, `EntityPartId1:Int`, `EntityPartId2:Int`, `Pivot:Vec3`, `Pivot0:Vec3`, `Frame0:Vec3`, `Frame1:Vec3`, `Local:Float`, `IgnoreBuddy:Float`, `Xmin:Float`, `Xmax:Float`, `Yzmin:Float`, `Yzmax:Float`, `Damping:Float`, `SensorSize:Float`, `HardnessLin:Float`, `HardnessAng:Float`, `MaxPullForce:Float`, `MaxBendTorque:Float`, `Line:Float`, `Plane:Float`, `NoRotation:Float`, `Full:Float`, `Action:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:ConstraintRemove`**  
  Remove da entidade alvo a restrição física com o Id informado. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Id:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Flags`**  
  Altera as flags físicas: com FlagsMask limpa os bits da máscara e soma Flags; sem máscara sobrescreve as flags. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `FlagsMask:Int`, `Flags:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:GroundPlane`**  
  Define um plano de chão de índice PlaneIndex com origem e normal. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `PlaneIndex:Int`, `Origin:Vec3`, `Normal:Vec3`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:PartFlags`**  
  Altera flags e flags de colisão da parte Partid, ou de todas as partes se Partid não for enviado. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `FlagsMask:Int`, `Flags:Int`, `FlagsColliderMask:Int`, `FlagsCollider:Int`, `MatBreakable:Float`, `Partid:Int`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Particle`**  
  Define parâmetros de partícula física (massa, direção, velocidade, flags etc.); a direção precisa ser vetor unitário, senão é ignorada, e ConstantOrientation substitui as flags. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Flags:Int`, `Mass:Float`, `Size:Float`, `Heading:Vec3`, `InitialVelocity:Float`, `kAirResistance:Float`, `kWaterResistance:Float`, `AccThrust:Float`, `AccLift:Float`, `MinBounceVel:Float`, `SurfaceIdx:Int`, `Pierceability:Float`, `Normal:Vec3`, `W:Vec3`, `Gravity:Vec3`, `WaterGravity:Vec3`, `ColliderToIgnore:Int`, `ConstantOrientation:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:PlayerDimensions`**  
  Define as dimensões da cápsula de entidade viva (altura do pivô e dos olhos, raio e altura do cilindro, posição). Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `PivotHeight:Float`, `EyeHeight:Float`, `CylR:Float`, `CylHeight:Float`, `CylPos:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:PlayerDynamics`**  
  Define a dinâmica de entidade viva (inércia, controle no ar, nado, massa, velocidade máxima no chão etc.); a porta Gravity parece não ter efeito (inferido do código, que lê um float onde a porta é um vetor). Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `kInertia:Float`, `kAirControl:Float`, `Gravity:Vec3`, `Swimming:Bool`, `Mass:Float`, `SurfaceIdx:Int`, `Active:Bool`, `MaxVelGround:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Rope`**  
  Define parâmetros de corda: comprimento, massa, atrito, segmentos, pontas presas a entidades ou ao mundo, vento, rigidez, força máxima (negativa = inquebrável) e corte em BreakPoint. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Length:Float`, `Mass:Float`, `CollDist:Float`, `SurfaceIdx:Int`, `Friction:Float`, `FrictionPull:Float`, `WindVariance:Float`, `AirResistance:Float`, `SensorSize:Float`, `MaxForce:Float`, `NumSegs:Int`, `NumSubvtx:Int`, `PoseStiffness:Float`, `PoseDamping:Float`, `PoseType:Int`, `UnprojLimit:Float`, `Stiffness:Float`, `Hardness:Float`, `Wind:Vec3`, `EntityPhysId2:Int`, `EntityName2:String`, `EntityPartId2:Int`, `End2:Vec3`, `EntityPhysId1:Int`, `EntityName1:String`, `EntityPartId1:Int`, `End1:Vec3`, `Timeout:Float`, `CheckCollisions:Float`, `CheckCollisions:Bool`, `CheckTerrainCollisions:Bool`, `CheckAttachmentCollisions:Bool`, `Shootable:Float`, `Shootable:Bool`, `Disabled:Bool`, `BreakPoint:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Simulation`**  
  Define parâmetros de simulação (passo máximo, limiar de sono, gravidade, amortecimento, massa, densidade, colisões registradas); cada Set sem FixedDamping ou UseSimpleSolver desliga essas flags. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `MaxTimeStep:Float`, `SleepSpeed:Float`, `Gravity:Vec3`, `Gravityz:Float`, `Gravityy:Float`, `Gravityx:Float`, `FreefallGravity:Vec3`, `FreefallGravityz:Float`, `FreefallGravityy:Float`, `FreefallGravityx:Float`, `Damping:Float`, `FreefallDamping:Float`, `Mass:Float`, `Density:Float`, `MinEnergy:Float`, `MaxLoggedCollisions:Float`, `FixedDamping:Bool`, `UseSimpleSolver:Bool`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Vehicle`**  
  Define parâmetros de veículo (motor, câmbio, freios etc.); a porta Gears é um float, mas o código espera uma tabela, então não tem efeito. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `AxleFriction:Float`, `EnginePower:Float`, `MaxSteer:Float`, `EngineMaxrpm:Float`, `EngineMaxRPM:Float`, `IntergrationType:Int`, `MaxTimeStepVehicle:Float`, `SleepSpeedVehicle:Float`, `DampingVehicle:Float`, `MaxBrakingFriction:Float`, `EngineMinRPM:Float`, `EngineIdleRPM:Int`, `EngineShiftupRPM:Float`, `EngineShiftdownRPM:Float`, `Stabilizer:Float`, `ClutchSpeed:Float`, `Gears:Float`, `BrakeTorque:Float`, `DynFrictionRatio:Float`, `GearDirSwitchRPM:Float`, `SlipThreshold:Float`, `EngineStartRPM:Float`, `MinGear:Float`, `MaxGear:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Velocity`**  
  Define diretamente a velocidade linear V e angular W da entidade. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `V:Vec3`, `W:Vec3`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:Params:Wheel`**  
  Define parâmetros de uma roda de veículo pelo índice: tração, curso da suspensão, atrito mínimo e máximo, superfície e freio. Requer alvo fisicalizado; Set aplica e Done dispara mesmo se nada for aplicado; só são enviadas portas já ativadas ou com valor diferente de zero.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Wheel:Float`, `Driving:Bool`, `SuspLen:Float`, `MinFriction:Float`, `MaxFriction:Float`, `SurfaceIdx:Int`, `CanBrake:Float`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1711`
- **`Physics:PartIdConversion`**  
  Converte o id de parte física no nome da junta do esqueleto (slot 0) da entidade alvo; GetJointId apenas devolve o próprio PartId. Dispara Failed se não houver junta.
  - Entradas: `entityId:EntityId`, `GetJointId:Any`, `GetJointName:Any`, `PartId:Int`
  - Saídas: `Failed:Void`, `JointID:Int`, `JointName:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1858`
- **`Physics:PhysicsEnable`** *(avançado)*  
  Enable/Disable liga ou desliga a física da entidade alvo; AI_Enable/AI_Disable enviam o evento correspondente à IA. Sem saídas.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `AI_Enable:Any`, `AI_Disable:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1862`
- **`Physics:PhysicsSleepQuery`**  
  Consulta a cada frame se a física da entidade alvo dorme, mas só emite sleeping e o pulso sleep ou awake quando o valor da entrada condition muda. Sozinho não detecta a transição dormir/acordar; reset redefine o estado.
  - Entradas: `entityId:EntityId`, `condition:Bool`, `reset:Bool`
  - Saídas: `sleeping:Bool`, `sleep:Void`, `awake:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1863`
- **`Physics:PressureWave`**  
  Trigger cria na posição da entidade alvo uma onda que avança com Speed durante Duration e dá um impulso único a cada corpo físico móvel alcançado até RangeMax, emitindo Time; Stop interrompe. Fica desativado em multiplayer.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Normal:Vec3`, `Speed:Float`, `Force:Float`, `Amplitude:Float`, `Decay:Float`, `RangeMin:Float`, `RangeMax:Float`, `Duration:Float`, `Stop:Any`
  - Saídas: `Time:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/PressureWaveNode.cpp:253`
- **`Physics:RayCast`**  
  go lança um raio a partir da entidade alvo (mais o deslocamento position) na direção dada, relativa à entidade se transformDir, ignorando a própria física. Emite nohit, ou hit com distância, ponto, normal, superfície e entidade; a entrada IgnoredEntity não é usada pelo código.
  - Entradas: `entityId:EntityId`, `go:Void`, `direction:Vec3`, `maxLength:Float`, `position:Vec3`, `transformDir:Bool`, `ObjTypes:Int`, `IgnoredEntity:EntityId`
  - Saídas: `nohit:Void`, `hit:Void`, `direction:Vec3`, `distance:Float`, `hitpoint:Vec3`, `normal:Vec3`, `surfacetype:Int`, `partid:Int`, `entity:EntityId`, `entityPhysId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1860`
- **`Physics:RayCastCamera`**  
  go lança um raio a partir da câmera de visão, na direção dela, ignorando o jogador local e IgnoredEntity. Emite as mesmas saídas de acerto ou erro do RayCast.
  - Entradas: `go:Void`, `offset:Vec3`, `maxLength:Float`, `ObjTypes:Int`, `IgnoredEntity:EntityId`
  - Saídas: `nohit:Void`, `hit:Void`, `direction:Vec3`, `distance:Float`, `hitpoint:Vec3`, `normal:Vec3`, `surfacetype:Int`, `partid:Int`, `entity:EntityId`, `entityPhysId:EntityId`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1861`
- **`Physics:SetParams`**  
  Set aplica à entidade alvo um tipo de parâmetros físicos com até 10 pares nome/valor (mesmos nomes usados em Lua), via componente de script. Result indica que terminou, não que os nomes eram válidos.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Type:Int`, `Name0:String`, `Value0:Any`, `Name1:String`, `Value1:Any`, `Name2:String`, `Value2:Any`, `Name3:String`, `Value3:Any`, `Name4:String`, `Value4:Any`, `Name5:String`, `Value5:Any`, `Name6:String`, `Value6:Any`, `Name7:String`, `Value7:Any`, `Name8:String`, `Value8:Any`, `Name9:String`, `Value9:Any`
  - Saídas: `Result:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPhysicsNodes.cpp:1869`

## PlayerProfile

- **`PlayerProfile:OnlineAttributes`**  
  Load carrega ou Save grava os atributos online do perfil atual e dispara Done logo após pedir a operação, sem confirmar sucesso. Sem perfil nada acontece.
  - Entradas: `Load:Any`, `Save:Any`
  - Saídas: `Done:Any`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowOnlineStatsNodes.cpp:177`
- **`PlayerProfile:ProfileAttribute`**  
  Get lê e Set grava um atributo do perfil do jogador atual pelo nome; Error sai se a operação falhar, e Set bem-sucedido não tem saída. Get sem perfil atual ainda emite Val, vazio. A cópia compilada é a do CryAction.
  - Entradas: `Name:String`, `Get:Any`, `Set:Any`
  - Saídas: `Val:Any`, `Error:Void`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowOnlineStatsNodes.cpp:176`

## Prefab

- **`Prefab:EventSource`**  
  Colocado dentro de um prefab, escuta o evento customizado do id configurado e dispara EventFired com o dado recebido; ativar FireEvent dispara o mesmo evento para as instâncias. O id é lido no initialize e sem id válido nada acontece.
  - Entradas: `PrefabName:String`, `InstanceName:String`, `EventName:String`, `EventType:Int`, `FireEvent:Any`, `EventId:Int`, `EventIndex:Int`
  - Saídas: `EventFired:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPrefabNodes.cpp:264`
- **`Prefab:Instance`** *(oculto no menu)*  
  Representa uma instância de prefab: ativar uma entrada de evento dispara o evento customizado correspondente para dentro do prefab, e eventos vindos dele saem nas saídas, até 12. Os ids são preenchidos pelo editor de prefabs e lidos no initialize.
  - Entradas: `PrefabName:String`, `InstanceName:String`, `Event1:Any`, `Event1Id:Int`, `Event1Name:String`, `Event2:Any`, `Event2Id:Int`, `Event2Name:String`, `Event3:Any`, `Event3Id:Int`, `Event3Name:String`, `Event4:Any`, `Event4Id:Int`, `Event4Name:String`, `Event5:Any`, `Event5Id:Int`, `Event5Name:String`, `Event6:Any`, `Event6Id:Int`, `Event6Name:String`, `Event7:Any`, `Event7Id:Int`, `Event7Name:String`, `Event8:Any`, `Event8Id:Int`, `Event8Name:String`, `Event9:Any`, `Event9Id:Int`, `Event9Name:String`, `Event10:Any`, `Event10Id:Int`, `Event10Name:String`, `Event11:Any`, `Event11Id:Int`, `Event11Name:String`, `Event12:Any`, `Event12Id:Int`, `Event12Name:String`
  - Saídas: `Event1:Any`, `Event2:Any`, `Event3:Any`, `Event4:Any`, `Event5:Any`, `Event6:Any`, `Event7:Any`, `Event8:Any`, `Event9:Any`, `Event10:Any`, `Event11:Any`, `Event12:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowPrefabNodes.cpp:265`

## Stereo

- **`Stereo:ReadStereoParameters`** *(avançado)*  
  Entre Read e Stop, lê todo frame as CVars de estéreo 3D (distância dos olhos, da tela, do HUD e flip) e as envia nas saídas.
  - Entradas: `Read:Any`, `Stop:Any`
  - Saídas: `EyeDistance:Float`, `ScreenDistance:Float`, `HUDDistance:Float`, `Flipped:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeStereoparameters.cpp:232`
- **`Stereo:StereoParameters`** *(avançado)*  
  No Start, interpola as CVars de estéreo (olhos, tela, HUD) dos valores atuais até os das portas durante Duration segundos, enviando os valores por frame e Done no fim. A saída TimeLeft na verdade informa o tempo decorrido.
  - Entradas: `EyeDistance:Float`, `ScreenDistance:Float`, `HUDDistance:Float`, `Duration:Float`, `Start:Any`
  - Saídas: `CurrentEyeDistance:Float`, `CurrentScreenDistance:Float`, `CurrentHUDDistance:Float`, `TimeLeft:Float`, `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowNodeStereoparameters.cpp:233`

## String

- **`String:Compare`**  
  Ao ativar o disparo, compara duas strings (com opção de ignorar maiúsculas), emite o resultado numérico (<0, 0, >0) e o pulso de diferente ou igual.
  - Entradas: `Compare:Any`, `A:String`, `B:String`, `IgnoreCase:Bool`
  - Saídas: `Result:Int`, `False:Void`, `True:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStringNodes.cpp:23`
- **`String:Concat`**  
  Junta str1 + str2 quando a porta de disparo é ativada (também na inicialização do grafo).
  - Entradas: `Set:Any`, `String1:String`, `String2:String`
  - Saídas: `Out:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStringNodes.cpp:115`
- **`String:SetString`**  
  Emite o texto quando a porta set é ativada, inclusive na inicialização do grafo; mudar só o texto não emite.
  - Entradas: `Set:Any`, `In:String`
  - Saídas: `Out:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStringNodes.cpp:73`
- **`String:WildcardExtract`**  
  Ao ativar Extract, testa o texto contra um padrão com curingas, emite Succeeded ou Failed e devolve os trechos capturados. Suporta no máximo 2 curingas nas saídas (gera aviso se houver mais).
  - Entradas: `Extract:Any`, `Pattern:String`, `Text:String`, `IgnoreCase:Bool`
  - Saídas: `Succeeded:Void`, `Failed:Void`, `WildCard01:String`, `WildCard02:String`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowStringNodes.cpp:160`

## System

- **`System:Container:Create`**  
  No Create, cria um container global com o id dado e dispara Id e Success, ou Error se falhar (por exemplo id já em uso).
  - Entradas: `Id:Int`, `Create:Any`
  - Saídas: `Error:Int`, `Success:Any`, `Id:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowContainerNode.cpp:359`
- **`System:Container:Edit`**  
  Adiciona, adiciona sem repetir, remove, limpa, conta ou apaga o container do id; dispara Success (em GetCount, Success carrega a quantidade) ou Error se o container não existe.
  - Entradas: `Id:Int`, `Add:Any`, `AddUnique:Any`, `Remove:Any`, `Clear:Any`, `GetCount:Any`, `Delete:Any`
  - Saídas: `Error:Int`, `Success:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowContainerNode.cpp:360`
- **`System:Container:Iterate`**  
  No Start, percorre o container enviando um item por frame na saída e dispara Done ao terminar; Error se o container não existir.
  - Entradas: `Id:Int`, `Start:Any`
  - Saídas: `Error:Int`, `Done:Void`, `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowContainerNode.cpp:361`

## Time

- **`Time:Delay`**  
  Segura o valor e o repassa depois de Delay segundos; vários pulsos ficam enfileirados, a não ser com resetOnInput, que descarta os anteriores. Várias ativações no mesmo frame viram uma só (vale a última).
  - Entradas: `in:Any`, `delay:Float`, `resetOnInput:Bool`
  - Saídas: `out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDelayNode.h:8`
- **`Time:FrameDelay`**  
  Repassa o valor no frame seguinte. Guarda um só valor: nova ativação antes da emissão substitui a anterior.
  - Entradas: `in:Any`
  - Saídas: `out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDelayNode.cpp:272`
- **`Time:MeasureTime`**  
  Start marca o instante e Stop emite os segundos decorridos. Stop sem Start anterior devolve o tempo desde zero do timer, não 0.
  - Entradas: `Start:Any`, `Stop:Any`
  - Saídas: `Started:Void`, `Stopped:Void`, `Elapsed:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:609`
- **`Time:RandomDelay`**  
  Como o Delay, com tempo sorteado entre MinDelay e MaxDelay a cada entrada; não tem reset, então pulsos acumulam e podem sair fora de ordem.
  - Entradas: `In:Any`, `MinDelay:Float`, `MaxDelay:Float`
  - Saídas: `Out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowDelayNode.cpp:223`
- **`Time:RealTime`**  
  Emite a data e hora locais do computador, cada campo só quando muda; a porta de atualização forçada reenvia todos.
  - Entradas: `force_update:Any`
  - Saídas: `year:Int`, `month:Int`, `day:Int`, `hours:Int`, `minutes:Int`, `seconds:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:179`
- **`Time:ServerTime`**  
  A cada frame emite o tempo do servidor menos BaseTime, em segundos e milissegundos; com Period maior que 0 o valor reinicia a cada período e um pulso avisa a virada. Depende do framework do jogo.
  - Entradas: `basetime:Float`, `period:Float`
  - Saídas: `secs:Int`, `msecs:Int`, `period:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:692`
- **`Time:Time`**  
  Enquanto não estiver pausado, a cada frame emite o tempo do timer em segundos e um pulso tick. Começa sozinho na inicialização.
  - Entradas: `paused:Bool`
  - Saídas: `seconds:Float`, `tick:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:13`
- **`Time:TimedCounter`**  
  Start zera e inicia uma contagem que avança a cada Period até Limit, emitindo Count; ao chegar para e dispara Finished (com o valor de Start). Stop interrompe e Continue retoma; não começa sozinho.
  - Entradas: `start:Any`, `stop:Any`, `continue:Any`, `period:Float`, `limit:Int`
  - Saídas: `finished:Any`, `count:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:402`
- **`Time:TimeOfDay`**  
  Sob demanda, define ou lê a hora do dia (porta Set/Get) e define ou lê a velocidade de animação do time of day; não emite nada sozinho.
  - Entradas: `Time:Float`, `Set:Any`, `ForceUpdate:Bool`, `Get:Any`, `Speed:Float`, `SetSpeed:Any`, `GetSpeed:Any`
  - Saídas: `CurTime:Float`, `CurSpeed:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:517`
- **`Time:TimeOfDayLoadDefinitionFile`**  
  Ao ativar Load, carrega um XML de time of day relativo à pasta do nível atual e aplica imediatamente, emitindo Success ou Fail. Substitui as configurações de time of day em memória.
  - Entradas: `Load:Any`, `FileName:String`
  - Saídas: `Success:Void`, `Fail:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:83`
- **`Time:TimeOfDayTransitionTrigger`**  
  Ao ativar Start, interpola em Duration segundos a hora do dia e a posição do sol até os valores pedidos (-1 = não mexer) e dispara Done; Pause alterna a pausa. Só um nó desse tipo fica ativo: iniciar outro cancela o anterior, sem Done.
  - Entradas: `Time:Float`, `Duration:Float`, `SunLatitude:Float`, `SunLongitude:Float`, `SunPositionUpdateInterval:Float`, `ForceUpdateInterval:Float`, `Start:Any`, `Pause:Any`
  - Saídas: `Done:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEnvironmentNodes.cpp:175`
- **`Time:TimeOfDayTrigger`**  
  Com Enabled true, registra um alarme e dispara (com a hora atual) toda vez que a hora do dia do nível passa por Time, inclusive virando a meia-noite. Só funciona se o time of day estiver avançando ou for alterado.
  - Entradas: `Active:Bool`, `Time:Float`
  - Saídas: `Trigger:Float`
  - Fonte: `Code/CryEngine/CryAction/TimeOfDayScheduler.cpp:124`
- **`Time:Timer`**  
  A cada Period segundos emite um contador que vai de Min a Max e volta a Min. Começa sozinho, a menos que Paused esteja ligado.
  - Entradas: `period:Float`, `min:Int`, `max:Int`, `paused:Bool`
  - Saídas: `out:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowTimeNode.cpp:292`

## TrackEvent

- **`TrackEvent`** *(oculto no menu)*  
  Fica ligado a uma sequência do Track View (por SequenceId e, se não achar, pelo nome) e, quando um track event dispara, ativa a saída de mesmo nome com o parâmetro do evento em texto. O listener só é registrado fora do editor no initialize (ou ao carregar save), então no modo de jogo do editor não dispara. Nó oculto, com saídas geradas a partir dos eventos da sequência.
  - Entradas: `seq_Sequence:String`, `seqid_SequenceId:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/FlowSystem.cpp:246`

## Turret

- **`Turret:ForceTarget`**  
  Start faz a torreta da entidade alvo considerar TargetEntity como alvo visível, permitindo ou não atirar; Stop remove e libera o tiro. Precisa que a entidade alvo seja uma torreta.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `AllowFire:Bool`, `TargetEntity:EntityId`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Turret/Turret/FlowNodesTurret.cpp:92`

## Vec3

- **`Vec3:AddVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A + B.
  - Entradas: `A:Vec3`, `B:Vec3`
  - Saídas: `out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:419`
- **`Vec3:Calculate`**  
  Somente ao ativar o disparo, faz soma, subtração, multiplicação por componente, produto vetorial ou escalar conforme Operation. No modo escalar a saída é um float.
  - Entradas: `DoCalc:Any`, `Op:Int`, `A:Vec3`, `B:Vec3`
  - Saídas: `out:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:324`
- **`Vec3:ClampVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, limita cada componente entre o Min e o Max correspondentes.
  - Entradas: `in:Vec3`, `min:Vec3`, `max:Vec3`
  - Saídas: `out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1672`
- **`Vec3:CrossVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o produto vetorial A x B.
  - Entradas: `A:Vec3`, `B:Vec3`
  - Saídas: `out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:540`
- **`Vec3:DotVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o produto escalar (float) de A e B.
  - Entradas: `A:Vec3`, `B:Vec3`
  - Saídas: `out:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:581`
- **`Vec3:EqualVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, compara dois vetores com a tolerância padrão do engine (não é igualdade exata) e emite true/false.
  - Entradas: `A:Vec3`, `B:Vec3`
  - Saídas: `out:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:785`
- **`Vec3:FromVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, separa o Vec3 em X, Y e Z.
  - Entradas: `vec3:Vec3`
  - Saídas: `x:Float`, `y:Float`, `z:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1921`
- **`Vec3:MagnitudeVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o comprimento do vetor.
  - Entradas: `vector:Vec3`
  - Saídas: `length:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:622`
- **`Vec3:MulVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, multiplica A e B componente a componente.
  - Entradas: `A:Vec3`, `B:Vec3`
  - Saídas: `out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:499`
- **`Vec3:NormalizeVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite o vetor com tamanho 1 e o comprimento original. Para vetor zero só o comprimento é emitido (a saída do vetor mantém o valor antigo).
  - Entradas: `vector:Vec3`
  - Saídas: `out:Vec3`, `lenght:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:742`
- **`Vec3:ReciprocalVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite 1/x, 1/y, 1/z, usando 0 para componentes praticamente nulos.
  - Entradas: `vector:Vec3`
  - Saídas: `length:Float`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:659`
- **`Vec3:ScaleVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, multiplica o vetor por um escalar.
  - Entradas: `vector:Vec3`, `scale:Float`
  - Saídas: `out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:700`
- **`Vec3:SetVec3`**  
  Ao ativar a porta set, emite o vetor da outra entrada; alterar só o vetor não emite.
  - Entradas: `Set:Any`, `In:Vec3`
  - Saídas: `Out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1716`
- **`Vec3:SubVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, emite A - B.
  - Entradas: `A:Vec3`, `B:Vec3`
  - Saídas: `out:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:459`
- **`Vec3:ToVec3`**  
  Sempre que uma entrada é ativada, e também na inicialização do grafo, monta um Vec3 a partir de X, Y e Z.
  - Entradas: `x:Float`, `y:Float`, `z:Float`
  - Saídas: `vec3:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowMathNodes.cpp:1799`

## Vehicle

- **`Vehicle:Attachment`**  
  "Attach"/"Detach" prendem ou soltam a entidade "AttachedId" numa parte do veículo alvo que seja do tipo EntityAttachment (nome em "Attachment"). Sem saídas; solta o que prendeu ao reiniciar o grafo.
  - Entradas: `entityId:EntityId`, `Attachment:String`, `AttachedId:EntityId`, `Attach:Any`, `Detach:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleAttachment.cpp:125`
- **`Vehicle:ChangeSeat`**  
  O alvo é o ator, não o veículo: move-o para o assento "SeatNumber" (nome do assento) do veículo "VehicleId", apenas se ele já estiver dentro, e informa sucesso.
  - Entradas: `entityId:EntityId`, `Sync:Any`, `VehicleId:EntityId`, `SeatNumber:String`
  - Saídas: `Success:Bool`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleSeat.cpp:322`
- **`Vehicle:ChangeView`**  
  Define a câmera de um assento a partir do texto "SeatView" (assento:visão com id, escolhido na lista do editor) e informa "Success".
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `SeatView:String`
  - Saídas: `Success:Bool`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleCamera.cpp:219`
- **`Vehicle:ChaseTarget`**  
  Faz o veículo com IA percorrer um caminho buscando linha de visão/tiro no alvo; não tem saída de sucesso e "fail" dispara quando outro nó cancela o caminho. No código atual, a velocidade em execução só é reaplicada quando "DistanceMax" é ativado, não quando "Speed" muda.
  - Entradas: `entityId:EntityId`, `sync:Any`, `cancel:Any`, `path_name:String`, `Speed:Float`, `DistanceMin:Float`, `DistanceMax:Float`, `Target:EntityId`, `Force:Int`
  - Saídas: `fail:EntityId`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleAI.cpp:1882`
- **`Vehicle:Damage`**  
  "HitTrigger" aplica dano ao veículo alvo, onde "HitValue" é uma fração do dano máximo do componente (ou do casco) e precisa ser maior que 0; também liga/desliga invulnerabilidade. As saídas "Damaged", "Hit" e "Destroyed" disparam com os eventos do veículo.
  - Entradas: `entityId:EntityId`, `HitTrigger:Any`, `HitValue:Float`, `HitPosition:Vec3`, `HitRadius:Float`, `Indestructible:Bool`, `HitType:String`, `HitComponent:String`
  - Saídas: `Damaged:Float`, `Destroyed:Bool`, `Hit:Float`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleDamage.cpp:234`
- **`Vehicle:DebugDraw`** *(depuração)*  
  Depois de "Trigger", escreve na tela a cada quadro informações de assentos, armas ou componentes do veículo alvo, conforme o texto escolhido em "Parts". Apenas para depuração. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Size:Float`, `vehicleParts_Parts:String`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/FlowVehicleNodes.cpp:732`
- **`Vehicle:Destroy`** *(avançado)*  
  Ao ativar "Destroy", destrói o veículo alvo se ainda não estiver destruído.
  - Entradas: `entityId:EntityId`, `Destroy:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleDamage.cpp:235`
- **`Vehicle:DriveForward`** *(avançado)*  
  "StartDriving" expulsa os passageiros, dá a direção ao jogador local sem colocá-lo no assento, tranca o assento do motorista e acelera por "Time" segundos, emitindo "Started", "TimeComplete" e "Collided". A entrada "Speed" é lida mas não usada (aceleração sempre total). Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `StartDriving:Any`, `Time:Float`, `Speed:Float`
  - Saídas: `Started:Void`, `TimeComplete:Void`, `Collided:Void`
  - Fonte: `Code/GameSDK/GameDll/FlowVehicleNodes.cpp:731`
- **`Vehicle:Enter`**  
  Faz o ator alvo (IA, ator sem IA ou jogador) entrar no assento do veículo "VehicleId"; "Fast" pula a animação e "Force" ignora o estado de alerta. Cuidado: "Success" dispara assim que o comando é dado, mesmo sem confirmar a entrada; "Fail" sai se o veículo não existe ou a tripulação é hostil.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Cancel:Any`, `VehicleId:EntityId`, `SeatNumber:String`, `Fast:Bool`, `Force:Int`
  - Saídas: `Done:EntityId`, `Success:EntityId`, `Fail:EntityId`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleAI.cpp:1878`
- **`Vehicle:EntityAttachment`**  
  Trabalha com a ação de anexo de entidade do veículo alvo: "DropAttachmentTrigger" solta a entidade presa; qualquer ativação emite o EntityId anexado. O veículo precisa ter essa ação definida. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `DropAttachmentTrigger:Any`
  - Saídas: `EntityId:Int`, `IsAttached:Bool`
  - Fonte: `Code/GameSDK/GameDll/FlowVehicleNodes.cpp:730`
- **`Vehicle:FollowPath`**  
  Manda o veículo alvo (com IA) seguir o caminho "path_name" com velocidade em m/s, voltas, reverso e início no ponto mais próximo; "succeed"/"fail" vêm do pipeline de IA. Se o alvo não for um veículo, só gera aviso.
  - Entradas: `entityId:EntityId`, `sink:Any`, `cancel:Any`, `PathFindToStart:Bool`, `Reverse:Bool`, `StartNearest:Bool`, `Loops:Int`, `path_name:String`, `Speed:Float`, `Force:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleAI.cpp:1880`
- **`Vehicle:GetSeatHelper`**  
  Ao ativar "Get", devolve posição e direção no mundo do ponto de entrada do assento indicado.
  - Entradas: `entityId:EntityId`, `Get:Any`, `SeatNumber:String`
  - Saídas: `pos:Vec3`, `dir:Vec3`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleSeat.cpp:324`
- **`Vehicle:Handbrake`**  
  "Activate"/"Deactivate" puxam ou soltam o freio de mão do veículo alvo, passando "ResetTimer" ao sistema de movimento. O veículo precisa ter sistema de movimento.
  - Entradas: `entityId:EntityId`, `Activate:Void`, `Deactivate:Void`, `ResetTimer:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleHandbrake.cpp:105`
- **`Vehicle:Helicopter:EnableCombatMode`**  
  "Enable"/"Disable" enviam sinal à IA do helicóptero para ligar o modo de combate, em que ele busca a melhor posição no caminho contra o alvo. Sem saídas.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowNodeAIHelicopter.cpp:684`
- **`Vehicle:Helicopter:EnableFiring`**  
  "Enable"/"Disable" enviam sinal à IA do helicóptero permitindo ou proibindo atirar. Sem saídas.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowNodeAIHelicopter.cpp:685`
- **`Vehicle:Helicopter:FollowPath`**  
  Manda o helicóptero com IA seguir o caminho (com loop e velocidade) por sinais tratados no script de IA; emite "ArrivedNearToEnd", "ArrivedAtEnd" e "Stopped" (por "Stop" ou por outro nó que assuma o caminho). Precisa de entidade alvo com IA e script.
  - Entradas: `entityId:EntityId`, `Start:Any`, `Stop:Any`, `PathName:String`, `LoopPath:Bool`, `Speed:Float`
  - Saídas: `ArrivedAtEnd:Void`, `ArrivedNearToEnd:Void`, `Stopped:Void`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowNodeAIHelicopter.cpp:683`
- **`Vehicle:Helicopter:ForceFire`**  
  "Enable" força a IA do helicóptero a tratar "Target" como alvo e "Disable" cancela; "Finished" dispara quando o script do helicóptero avisa que terminou.
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `Target:EntityId`
  - Saídas: `Finished:Void`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowNodeAIHelicopter.cpp:686`
- **`Vehicle:Honk`**  
  Ao ativar "Trigger", toca a buzina pelo assento do motorista por "Duration" segundos.
  - Entradas: `entityId:EntityId`, `Trigger:Void`, `Duration:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleHorn.cpp:160`
- **`Vehicle:Lights`**  
  Liga ("Activate") ou desliga ("Deactivate") as luzes do veículo alvo do tipo "LightType"; "All" afeta todas.
  - Entradas: `entityId:EntityId`, `LightType:String`, `Activate:Void`, `Deactivate:Void`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleLights.cpp:92`
- **`Vehicle:Lock`**  
  Tranca ou destranca todos os assentos do veículo alvo, conforme "LockType" (todos, só jogadores ou só IA). Sem saídas.
  - Entradas: `entityId:EntityId`, `Lock:Any`, `Unlock:Any`, `LockType:Int`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleSeat.cpp:323`
- **`Vehicle:MoveActionMult`**  
  "EnableTrigger" passa a multiplicar aceleração, arfagem e guinada dos comandos do veículo (opcionalmente sem aceleração negativa); "DisableTrigger" remove o filtro. Sem saídas.
  - Entradas: `entityId:EntityId`, `EnableTrigger:Any`, `DisableTrigger:Any`, `PowerMult:Float`, `RotatePitch:Float`, `RotateYaw:Float`, `PowerMustBePositive:Bool`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleMoveActionMult.cpp:113`
- **`Vehicle:Movement`**  
  Aquece o motor do veículo alvo, zera a massa física das partes ("zeroMass") ou a restaura ("restoreMass"). Apesar do nome, não dirige o veículo.
  - Entradas: `entityId:EntityId`, `warmupEngineTrigger:Bool`, `zeroMass:Void`, `restoreMass:Void`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleMovement.cpp:236`
- **`Vehicle:MovementParams`**  
  Ao ativar "Trigger", altera os fatores de velocidade máxima e de aceleração do veículo alvo.
  - Entradas: `entityId:EntityId`, `Trigger:Void`, `MaxSpeedFactor:Float`, `AccelerationFactor:Float`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleMovement.cpp:237`
- **`Vehicle:Passenger`**  
  "ActorInTrigger" coloca o ator "ActorId" no assento "SeatId" (precisa ser maior que 0; tira de outro veículo ou troca de assento se necessário) e "ActorOutTrigger" o retira. "ActorIn"/"ActorOut" disparam quando qualquer passageiro entra ou sai.
  - Entradas: `entityId:EntityId`, `ActorInTrigger:Any`, `ActorOutTrigger:Any`, `ActorId:EntityId`, `SeatId:Int`
  - Saídas: `ActorIn:EntityId`, `ActorOut:EntityId`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehiclePassenger.cpp:135`
- **`Vehicle:Seat`**  
  Ao ativar "Trigger", tranca ou destranca o assento de nome "Seat" do veículo alvo; "LockType" 0 = todos, 1 = só jogadores, 2 = só IA.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `Seat:String`, `Lock:Bool`, `LockType:Int`
  - Saídas: `Success:Bool`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleSeat.cpp:321`
- **`Vehicle:StickPath`**  
  Faz o veículo com IA seguir um caminho mantendo a distância min/max de um "Target", uma vez ou continuamente; "close", "succeed", "fail" e "done" vêm de eventos do script do veículo. Mudar "Speed" durante a execução ajusta a velocidade; "cancel" só para de atualizar as saídas do nó.
  - Entradas: `entityId:EntityId`, `sync:Any`, `cancel:Any`, `path_name:String`, `Continuous:Bool`, `CanReverse:Bool`, `Speed:Float`, `DistanceMin:Float`, `DistanceMax:Float`, `Target:EntityId`, `Force:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`, `close:EntityId`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleAI.cpp:1881`
- **`Vehicle:Turret`**  
  Ao ativar "Trigger", manda a torreta do assento "seatId" mirar em "aimPos". "Success" indica que o assento tem torreta; "aimPos" zero não move nada, mesmo assim retorna sucesso.
  - Entradas: `entityId:EntityId`, `Trigger:Any`, `seatId:String`, `aimPos:Vec3`
  - Saídas: `Success:Bool`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleTurret.cpp:93`
- **`Vehicle:Unload`**  
  O alvo é o veículo: manda passageiros com IA saírem ("Seat": 0 todos, -1 menos motorista, -2 todos menos o assento 2, ou um número de assento) e dispara "done"/"succeed" quando todos saírem.
  - Entradas: `entityId:EntityId`, `sink:Any`, `Cancel:Any`, `Seat:Int`
  - Saídas: `done:EntityId`, `succeed:EntityId`, `fail:EntityId`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleAI.cpp:1879`
- **`Vehicle:View`**  
  Habilita ou desabilita uma visão específica de um assento ("SeatView") e dispara "Enabled" ou "Disabled".
  - Entradas: `entityId:EntityId`, `Enable:Any`, `Disable:Any`, `SeatView:String`
  - Saídas: `Enabled:Void`, `Disabled:Void`
  - Fonte: `Code/CryEngine/CryAction/VehicleSystem/FlowNodes/FlowVehicleCamera.cpp:220`

## Video

- **`Video:ClipCapture`**  
  No Capture, pede ao sistema operacional/plataforma para gravar um clipe com os segundos antes e depois e dispara BeganCapture ou Error. Se a plataforma não oferece captura (caso normal no PC), nenhuma saída dispara.
  - Entradas: `Capture:Any`, `DurationBefore:Float`, `DurationAftere:Float`, `ClipName:String`, `LocalizedClipName:String`, `Metadata:String`
  - Saídas: `BeganCapture:Void`, `Error:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowClipCaptureNodes.cpp:125`
- **`Video:VideoPlayback`** *(avançado)*  
  Play toca um vídeo USM pelo elemento de UI "USMPlayer", com loop, canais de áudio e legenda, transparência e opção de pular; Stop, Pause e Resume controlam. Saídas seguem os eventos do player (play, pausa, fim, loop, arquivo não encontrado).
  - Entradas: `Play:Any`, `Stop:Any`, `Pause:Any`, `Resume:Any`, `InstanceID:Int`, `VideoFile:String`, `Transparent:Bool`, `Loop:Bool`, `Skipable:Bool`, `AudioChannel:Int`, `SubtitleChannel:Int`
  - Saídas: `OnPlay:Void`, `OnStop:Bool`, `OnPause:Void`, `OnResume:Void`, `OnLooped:Void`, `OnVideoNotFound:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowVideoPlayerNodes.cpp:318`

## VR

- **`VR:ControllerTracking`**  
  Enquanto "Enabled", converte posição e rotação dos controles VR para o espaço do mundo usando a entidade alvo (ou o jogador local se não houver alvo), aplicando deslocamento e escala. Precisa de headset utilizável.
  - Entradas: `entityId:EntityId`, `Enabled:Bool`, `OffseLS:Vec3`, `Scale:Float`
  - Saídas: `Left Pos:Vec3`, `Left Rot (PRY):Vec3`, `Left data ok:Bool`, `Right Pos:Vec3`, `Right Rot (PRY):Vec3`, `Right data ok:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:951`
- **`VR:OculusController`**  
  Enquanto "Enabled", publica a cada quadro conexão, botões, gatilhos e analógicos dos controles Oculus Touch. No código atual, botões, gatilhos e os dois analógicos são lidos todos do controle esquerdo.
  - Entradas: `Enabled:Bool`
  - Saídas: `Connected_L:Bool`, `Connected_R:Bool`, `Button_A:Bool`, `Button_B:Bool`, `Button_X:Bool`, `Button_Y:Bool`, `Button_LThumb:Bool`, `Button_RThumb:Bool`, `Trigger_L:Float`, `Trigger_R:Float`, `Trigger_L2:Float`, `Trigger_R2:Float`, `ThumbStick_L:Vec3`, `ThumbStick_R:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:950`
- **`VR:OpenVRController`**  
  Enquanto "Enabled", publica a cada quadro conexão, botões, gatilho e touchpad do controle OpenVR escolhido por "Index". Precisa de dispositivo VR.
  - Entradas: `Enabled:Bool`, `Index:Int`
  - Saídas: `Connected:Bool`, `Button_System:Bool`, `Button_AppMenu:Bool`, `Button_Grip:Bool`, `Button_Trigger:Bool`, `Button_TouchPad:Bool`, `Trigger:Float`, `TouchPad:Vec3`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:954`
- **`VR:QuadRenderLayer`**  
  Altera uma camada quad do compositor VR: "Enable" liga/desliga e "ApplyType" troca o tipo (cada um encerra o processamento ali), e "ApplyPos", "ApplyOrientation" e "ApplyScale" aplicam a pose. Sai "Done" ou "Error" (camada inválida ou sem renderizador VR).
  - Entradas: `Layer:Int`, `Enable:Bool`, `Type:Int`, `ApplyType:Any`, `Position:Vec3`, `ApplyPos:Any`, `Orientation:Vec3`, `ApplyOrientation:Any`, `Scale:Float`, `ApplyScale:Any`
  - Saídas: `Done:Any`, `Error:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:952`
- **`VR:RenderLayerTexture`**  
  Força uma textura numa camada de renderização VR: a entrada de aplicar (mostrada como "ApplyScale") carrega e define a textura e dispara "Done"; "Disable" remove a textura sem disparar saída. "Error" quando a camada é inválida ou não há renderizador VR.
  - Entradas: `LayerType:Int`, `QuadLayerId:Int`, `tex_TextureName:String`, `ApplyScale:Any`, `Disable:Any`
  - Saídas: `Done:Any`, `Error:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:953`
- **`VR:Tools`**  
  Ao ativar "RecentrePose", recentraliza o headset; dispara "Triggered" se conseguiu ou "Failed" se não há HMD utilizável, e depois "Done". Sem headset sempre falha.
  - Entradas: `RecentrePose:Any`
  - Saídas: `Done:Any`, `Triggered:Any`, `Failed:Any`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:948`
- **`VR:TransformInfo`**  
  Enquanto "Enabled" estiver ligado, atualiza a cada quadro a posição e rotação da câmera, do headset, dos controles e do jogador. Os dados da câmera funcionam sem headset; os de controle são lidos pelos índices dos controles Oculus.
  - Entradas: `Enabled:Bool`
  - Saídas: `Camera pos:Vec3`, `Camera rot (PRY):Vec3`, `Camera valid:Bool`, `HMD pos:Vec3`, `HMD rot (PRY):Vec3`, `HMD valid:Bool`, `HMD left controller pos:Vec3`, `HMD left controller rot (PRY):Vec3`, `HMD left controller ok:Bool`, `HMD right controller pos:Vec3`, `HMD right controller rot (PRY):Vec3`, `HMD right controller ok:Bool`, `Player pos:Vec3`, `Player view rot (PRY):Vec3`, `Player valid:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowVRNodes.cpp:949`

## Weapon

- **`Weapon:Accessory`**  
  "Attach"/"Detach" colocam ou tiram o acessório da arma do ator alvo (a atual, ou a de classe "Weapon"). A saída só dispara se algo realmente mudou. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Attach:Any`, `Detach:Any`, `Weapon:String`, `Accessory:String`
  - Saídas: `Attached:Void`, `Detached:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/WeaponNodes.cpp:486`
- **`Weapon:AccessoryCheck`**  
  Ao ativar "Check", pulsa "True"/"False" conforme a arma atual do ator alvo tenha o acessório. Sem arma na mão, nada dispara. Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Check:Any`, `Accessory:String`
  - Saídas: `False:Void`, `True:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/WeaponNodes.cpp:484`
- **`Weapon:Ammo`**  
  "Set" define ou soma ("Add") a munição do tipo "AmmoType" no inventário e "Get" só lê; emite munição no pente da arma atual, no inventário e total. Usa o ator alvo ou, em singleplayer, o jogador.
  - Entradas: `entityId:EntityId`, `Set:Any`, `Get:Any`, `AmmoType:String`, `AmountCount:Int`, `Add:Bool`
  - Saídas: `MagazineAmmo:Int`, `InventoryAmmo:Int`, `TotalAmmo:Int`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowWeaponNodes.cpp:872`
- **`Weapon:AutoSightWeapon`**  
  Desde o início, a cada quadro gira a entidade alvo para apontar seu eixo frontal (Y) para a posição "enemy". Não tem disparo nem saídas; só orienta.
  - Entradas: `entityId:EntityId`, `enemy:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowWeaponNodes.cpp:869`
- **`Weapon:ChangeFireMode`**  
  Ao ativar "Switch", troca o modo de disparo da arma que é a entidade alvo (o alvo é a arma, não o personagem).
  - Entradas: `entityId:EntityId`, `Switch:Any`
  - Saídas: nenhuma
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowWeaponNodes.cpp:873`
- **`Weapon:Explosion`**  
  Ao ativar "Trigger", cria uma explosão pelas GameRules em "Position" com os raios, dano, pressão, efeito e orientação informados. Causa dano e física reais; não precisa de entidade. Requer o GameSDK.
  - Entradas: `Trigger:Any`, `Effect:String`, `EffectScale:Float`, `MinRadius:Float`, `Radius:Float`, `MinPhysRadius:Float`, `PhysRadius:Float`, `Pressure:Float`, `Damage:Float`, `Decal:String`, `HoleSize:Float`, `Position:Vec3`, `Orientation:Vec3`
  - Saídas: nenhuma
  - Fonte: `Code/GameSDK/GameDll/Nodes/WeaponNodes.cpp:487`
- **`Weapon:ExplosionInfo`** *(avançado)*  
  Com "Enable" ativado, emite dados de cada explosão (posição, raio, dano, pressão, munição, impacto) que passar nos filtros. As saídas de impacto só saem quando a explosão veio de um impacto. Requer o GameSDK.
  - Entradas: `Enable:Bool`, `ShooterId:EntityId`, `Weapon:String`, `Ammo:String`, `ImpactTargetId:EntityId`
  - Saídas: `ShooterId:EntityId`, `Ammo:String`, `Pos:Vec3`, `Dir:Vec3`, `Radius:Float`, `Damage:Float`, `Pressure:Float`, `HoleSize:Float`, `Type:String`, `ImpactTargetId:EntityId`, `ImpactNormal:Vec3`, `ImpactVelocity:Float`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHitInfoNode.cpp:456`
- **`Weapon:FireWeapon`**  
  A entidade alvo precisa ser a própria arma: "StartFire" recarrega o pente e atira no "TargetId"/"TargetPos" com a precisão dada até "NumberOfShots" (0 = até "StopFire"), com munição reposta sozinha. Cuidado: se "NumberOfShots" for alterado por conexão em tempo de jogo, o código lê como booleano (vira 1 ou 0).
  - Entradas: `entityId:EntityId`, `TargetId:EntityId`, `TargetPos:Vec3`, `AlignToTarget:Bool`, `StartFire:Any`, `StopFire:Any`, `NumberOfShots:Int`, `Accuracy:Float`
  - Saídas: `FireStarted:Bool`, `FireStopped:Bool`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowWeaponNodes.cpp:870`
- **`Weapon:HitInfo`** *(avançado)*  
  Com "Enable" verdadeiro, emite os dados de cada acerto ou explosão (atirador, alvo, arma, projétil, posição, dano, material, parte atingida) que passar nos filtros preenchidos. Precisa de GameRules ativas. Requer o GameSDK.
  - Entradas: `Enable:Bool`, `ShooterId:EntityId`, `TargetId:EntityId`, `Weapon:String`, `Ammo:String`
  - Saídas: `ShooterId:EntityId`, `TargetId:EntityId`, `WeaponId:EntityId`, `ProjectileId:EntityId`, `HitPos:Vec3`, `HitDir:Vec3`, `HitNormal:Vec3`, `HitType:String`, `Damage:Float`, `Material:String`, `Attachment:String`
  - Fonte: `Code/GameSDK/GameDll/Nodes/FlowHitInfoNode.cpp:455`
- **`Weapon:ItemAction`**  
  Toca a ação/animação "Action" no item "ItemId", podendo marcá-lo como ocupado ou repetir em loop. "Done" sai após a duração da animação quando "Busy" está ligado ou "Loop" desligado. Requer o GameSDK.
  - Entradas: `Activate:Any`, `ItemId:EntityId`, `Action:String`, `Busy:Bool`, `Loop:Bool`
  - Saídas: `Done:Void`
  - Fonte: `Code/GameSDK/GameDll/FlowItemAnimation.cpp:145`
- **`Weapon:Listener`**  
  Após "Enable", observa a arma "WeaponId" (ou a arma de classe "WeaponClass" do jogador, ou a atual) e dispara em tiro, golpe corpo a corpo e quando é largada. "Ammo" limita quantos tiros são contados (0 = sem limite) e "AmmoLeft" informa o restante dessa contagem, não a munição real.
  - Entradas: `Enable:Any`, `Disable:Any`, `WeaponId:EntityId`, `WeaponClass:String`, `Ammo:Int`
  - Saídas: `OnShoot:Void`, `AmmoLeft:Int`, `OnMelee:Void`, `OnDropped:String`
  - Fonte: `Code/CryEngine/CryAction/FlowSystem/Nodes/FlowWeaponNodes.cpp:871`
- **`Weapon:ZoomCheck`**  
  Ao ativar "Check", pulsa "True" se a arma atual do ator alvo está com zoom (e é da classe "Weapon", se preenchida), senão "False". Requer o GameSDK.
  - Entradas: `entityId:EntityId`, `Check:Any`, `Weapon:String`
  - Saídas: `False:Void`, `True:Void`
  - Fonte: `Code/GameSDK/GameDll/Nodes/WeaponNodes.cpp:485`

## Xml

- **`Xml:ClearValue`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Apaga o texto do nó ativo.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:272`
- **`Xml:DeleteAllAttributes`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Remove todos os atributos do nó ativo.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:870`
- **`Xml:DeleteAllChildren`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Sem nome, apaga todos os filhos. Com nome, o laço apaga enquanto percorre e pode deixar filhos consecutivos de mesmo nome; sempre reporta Success.
  - Entradas: `Execute:Any`, `Name:String`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:567`
- **`Xml:DeleteAttribute`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Remove o atributo; dá Success mesmo que ele não exista.
  - Entradas: `Execute:Any`, `Name:String`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:785`
- **`Xml:DeleteChild`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Apaga o primeiro filho com o nome dado; falha se não houver.
  - Entradas: `Execute:Any`, `Name:String`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:379`
- **`Xml:DeleteChildAt`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Apaga o N-ésimo filho com o nome dado (contagem começa em 1).
  - Entradas: `Execute:Any`, `Name:String`, `Index:Int`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:470`
- **`Xml:GetAttribute`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Emite o valor do atributo; atributo ausente ou vazio dá Fail.
  - Entradas: `Execute:Any`, `Name:String`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`, `Value:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:522`
- **`Xml:GetAttributeCount`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Emite quantos atributos o nó ativo tem.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`, `Count:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:612`
- **`Xml:GetChild`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Move o nó ativo para o primeiro filho com o nome dado; com Create, cria se não existir.
  - Entradas: `Execute:Any`, `Name:String`, `Create:Bool`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:105`
- **`Xml:GetChildAt`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Move o nó ativo para o N-ésimo filho com o nome dado (contagem começa em 1).
  - Entradas: `Execute:Any`, `Name:String`, `Index:Int`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:201`
- **`Xml:GetChildCount`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Emite o total de filhos diretos do nó ativo, de qualquer nome.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`, `Count:Int`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:298`
- **`Xml:GetParent`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Move o nó ativo para o pai; falha se já estiver na raiz.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:664`
- **`Xml:GetRoot`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Volta o nó ativo para a raiz do documento.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:742`
- **`Xml:GetValue`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Emite o texto do nó ativo.
  - Entradas: `Execute:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`, `Value:Void`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:191`
- **`Xml:HasAttribute`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Informa pelas saídas Yes/No/Result se o atributo existe.
  - Entradas: `Execute:Any`, `Name:String`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`, `Yes:Void`, `No:Void`, `Result:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:692`
- **`Xml:IncAttribute`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Soma Amount ao atributo numérico; se não existir, parte de 0.
  - Entradas: `Execute:Any`, `Name:String`, `Amount:Float`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:433`
- **`Xml:IncValue`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Soma Amount ao número guardado no texto do nó ativo; texto não numérico falha.
  - Entradas: `Execute:Any`, `Amount:Float`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:101`
- **`Xml:NewChild`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Cria um filho no nó ativo e, se Active estiver ligado, passa a apontar para ele.
  - Entradas: `Execute:Any`, `Name:String`, `Active:Bool`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlNavNodes.cpp:16`
- **`Xml:NewDocument`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Cria um documento novo na memória com a tag raiz informada e a torna o nó ativo.
  - Entradas: `Execute:Any`, `Root:String`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlFileNodes.cpp:25`
- **`Xml:OpenDocument`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Carrega <File>.xml da pasta do mapa, do jogo, raiz ou usuário e torna a raiz o nó ativo.
  - Entradas: `Execute:Any`, `File:String`, `Location:Int`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlFileNodes.cpp:235`
- **`Xml:SaveDocument`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Grava o documento inteiro em <File>.xml no local escolhido; se o arquivo existe e Overwrite está desligado, falha.
  - Entradas: `Execute:Any`, `File:String`, `Location:Int`, `Overwrite:Bool`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlFileNodes.cpp:106`
- **`Xml:SetAttribute`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Cria ou altera um atributo do nó ativo.
  - Entradas: `Execute:Any`, `Name:String`, `Value:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:346`
- **`Xml:SetValue`**  
  Só age ao ativar Execute; emite Success ou Fail e depois Done com true/false. O documento XML e o 'nó ativo' são compartilhados por todo o flowgraph. Precisa de um documento criado ou aberto antes. Define o texto do nó ativo.
  - Entradas: `Execute:Any`, `Value:Any`
  - Saídas: `Success:Bool`, `Fail:Bool`, `Done:Bool`
  - Fonte: `Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowXmlDataNodes.cpp:16`

## entity:* (nós de classes de entidade)

Há um nó `entity:<Classe>` para cada classe de entidade registrada; a engine o monta sozinha (`Code/CryEngine/CryFlowGraph/FlowSystem/FlowSystem.cpp:760`, e `Code/CryEngine/CryFlowGraph/FlowSystem/FlowSystem.cpp:872` quando uma classe muda).

Como o nó funciona (vale para todos desta seção):

- **Não aparece no menu de nós.** Ele é marcado como oculto e ligado a uma entidade (`Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:157`); no editor é criado a partir de uma entidade selecionada ou da entidade dona do grafo (`Code/Sandbox/EditorQt/HyperGraph/FlowGraphManager.cpp:966`).
- **A entrada** `entityId:EntityId` existe em todos e troca a entidade alvo em tempo de execução. Para não repetir, essa entrada foi omitida da lista abaixo.
- **Entradas** são os eventos de entrada da classe: ativar a porta chama a função correspondente no script da entidade, passando o valor recebido (`Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:213`). Em classes que pedem isso, o mesmo comando também é enviado como evento de entidade.
- **Saídas** são os eventos de saída da classe: disparam quando a entidade anuncia o evento (`Code/CryEngine/CryEntitySystem/ScriptBind_Entity.cpp:8265`, `Code/CryEngine/CryEntitySystem/ScriptBind_Entity.cpp:8284`). Eventos recebidos com o grafo desativado, suspenso ou inativo são ignorados (`Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:359`).
- **De onde vêm os eventos:** da tabela `FlowEvents` do script Lua da classe. Sem essa tabela, cada função `Event_X` vira uma entrada `X` e uma saída `X` do tipo Bool (`Code/CryEngine/CryEntitySystem/EntityScript.cpp:563`); nesse formato antigo, enviar `false` na entrada não faz nada (`Code/CryEngine/CryEntitySystem/EntityScript.cpp:664`). Classes com tratador próprio em código fornecem a lista por ele.
- **Na inicialização do grafo** o código ativa cada saída uma vez com valor vazio (`Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:261`). Isso foi lido no código, não testado em execução.
- Se a entidade alvo do nó for destruída, o nó fica sem entidade (`Code/CryEngine/CryFlowGraph/FlowSystem/Nodes/FlowEntityNode.cpp:366`).

O catálogo quase não traz texto para estas classes: a utilidade de cada uma se lê pelo nome da classe e pelas portas. E = entradas (comandos), S = saídas (avisos).

- **`entity:Abrams`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:AdvancedDoor`**: sem descrição | E: `Close:Bool`, `Destroyed:Bool`, `Lock:Bool`, `Open:Bool`, `Unlock:Bool` | S: `Breached:Bool`, `Close:Bool`, `Destroyed:Bool`, `Lock:Bool`, `Open:Bool`, `Unlock:Bool`
- **`entity:AIAlertness`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Green:Bool`, `Orange:Bool`, `Red:Bool` | S: `Disable:Bool`, `Enable:Bool`, `Green:Bool`, `Orange:Bool`, `Red:Bool`
- **`entity:AIAnchor`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Use:Bool` | S: `Disable:Bool`, `Enable:Bool`, `Use:Bool`
- **`entity:AICorpse`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AIReinforcementSpot`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Called:Bool`, `GroupID:Int`
- **`entity:AISpawner`**: sem descrição | E: `AutoDisableOff:Bool`, `AutoDisableOn:Bool`, `Disable:Bool`, `Enable:Bool` | S: `Limit:Bool`
- **`entity:AITerritory`**: sem descrição | E: `Disable:Bool`, `DisableAndClear:Bool`, `Enable:Bool`, `Kill:Bool`, `Spawn:Bool` | S: `ActiveCount:Int`, `BodyCount:Int`, `Dead:Bool`, `Disabled:Bool`, `Enabled:Bool`, `Spawned:Bool`
- **`entity:AIWave`**: sem descrição | E: `Disable:Bool`, `DisableAndClear:Bool`, `Enable:Bool`, `Kill:Bool`, `SetFactionOfAllAIs:String`, `Spawn:Bool` | S: `ActiveCount:Int`, `BodyCount:Int`, `Dead:Bool`, `Disabled:Bool`, `Enabled:Bool`, `Spawned:Bool`
- **`entity:AmmoCrate`**: sem descrição | E: `DisableUsable:Bool`, `EnableUsable:Bool`, `Hide:Bool`, `UnHide:Bool`, `Used:Bool` | S: `DisableUsable:Bool`, `EnableUsable:Bool`, `Hide:Bool`, `UnHide:Bool`, `Used:Bool`
- **`entity:AmmoCrateMP`**: sem descrição | E: nenhuma | S: `Disabled:Bool`, `Enabled:Bool`, `NoUsesRemaining:Bool`
- **`entity:Animals.Birds.bats_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.bats_20m_cluster`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.bats_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.crow_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.crow_12m_takeoff`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.crow_30m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.eagle_30m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.Particle_distant_flock`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.Particle_distant_flock_alt`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.Particle_distant_flock_dark`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.pigeon_12m_takeoff`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.pigeons_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Birds.pigeons_30m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Deer_AI.DeerAntler`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Fishes.trouts_10m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Fishes.trouts_20m_school`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Frog.frogs_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Frog.frogs_3m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Frog.frogs_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.butterfly_blue`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.butterfly_brown`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.butterfly_green`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.butterfly_land_multi`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.butterfly_land_multi_v2`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.butterfly_yellow`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.Particle_butterfly`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.Particle_Cockroaches`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.Particle_Cockroaches_terrain`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.Particle_flies`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Insects.Particle_moths_light`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Lizards.salamander_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Rats.rats_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Rats.rats_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Snakes.Snake_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Snakes.Snakes_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Spiders.Spiders_10m_nest`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Spiders.Spiders_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Spiders.Spiders_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Squirrels.squirrels_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Squirrels.squirrels_3m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Squirrels.squirrels_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Turtles.Turtles_12m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Turtles.Turtles_3m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Animals.Turtles.Turtles_6m_area`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AnimDoor`**: sem descrição | E: `Close:Bool`, `Hide:Bool`, `Lock:Bool`, `Open:Bool`, `UnHide:Bool`, `Unlock:Bool` | S: `Close:Bool`, `Hide:Bool`, `Lock:Bool`, `Open:Bool`, `UnHide:Bool`, `Unlock:Bool`
- **`entity:AnimObject`**: sem descrição | E: `Hide:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `ModelLoad:Bool`, `ModelUnload:Bool`, `Ragdollize:Bool`, `Remove:Bool`, `ResetAnimation:Bool`, `ResetHealth:Bool`, `StartAnimation:Bool`, `StopAnimation:Bool`, `UnHide:Bool` | S: `Activate:Bool`, `Break:Int`, `Dead:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `Ragdollized:Bool`, `Remove:Bool`, `UnHide:Bool`, `Used:Bool`
- **`entity:AreaBezierVolume`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:AreaBox`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AreaRiver`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AreaRoad`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AreaShape`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AreaSolid`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AreaSphere`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AreaTrigger`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Enter:Bool`, `Leave:Bool` | S: `Disable:Bool`, `Enable:Bool`, `Enter:EntityId`, `Faction:String`, `Leave:EntityId`, `NrOfEntitiesInside:Int`, `Sender:EntityId`
- **`entity:Assault`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AssaultIntel`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:AssaultScope`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:AudioAreaAmbience`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Done:Bool`
- **`entity:AudioAreaEntity`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `FadeValue:Float`, `OnFarToNear:Bool`, `OnInsideToNear:Bool`, `OnNearToFar:Bool`, `OnNearToInside:Bool`
- **`entity:AudioAreaRandom`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: nenhuma
- **`entity:AudioTriggerSpot`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Done:Bool`
- **`entity:BaldEagle`**: sem descrição | E: `Activate:Bool`, `AttractTo:Vec3`, `Deactivate:Bool` | S: `Activate:Bool`, `AttractEnd:Bool`, `Deactivate:Bool`
- **`entity:BasicEntity`**: sem descrição | E: `Hide:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `Ragdollize:Bool`, `Remove:Bool`, `ResetHealth:Bool`, `UnHide:Bool` | S: `Activate:Bool`, `Break:Int`, `Dead:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `Ragdollized:Bool`, `Remove:Bool`, `UnHide:Bool`, `Used:Bool`
- **`entity:Birds`**: sem descrição | E: `Activate:Bool`, `AttractTo:Vec3`, `Deactivate:Bool` | S: `Activate:Bool`, `AttractEnd:Bool`, `Deactivate:Bool`
- **`entity:Boid`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:BreakableObject`**: sem descrição | E: `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `OnBreak:Bool`, `OnFirstBreak:Bool`, `ResetHealth:Bool` | S: `Dead:Bool`, `Health:Float`, `Hit:Bool`, `OnBreak:Bool`, `OnFirstBreak:Bool`
- **`entity:Breakage`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:BreakRepGameObject`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:BTBBombBase`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:BTBBombSite`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Bugs`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:CameraPoint`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:CameraShake`**: sem descrição | E: `Shake:Bool` | S: nenhuma
- **`entity:CameraSource`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:CameraTarget`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:CaptureTheFlag`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:CharacterAttachHelper`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Easy_Pistol`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Easy_Rifle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Easy_RPG`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Easy_Shotgun`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Hard_Pistol`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Hard_Rifle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Hard_RPG`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Hard_Shotgun`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Norm_Pistol`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Norm_Rifle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Norm_RPG`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.Norm_Shotgun`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Enemy.TopDownShooter`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Easy_Pistol`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Easy_Rifle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Easy_RPG`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Easy_Shotgun`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Hard_Pistol`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Hard_Rifle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Hard_RPG`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Hard_Shotgun`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Norm_Pistol`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Norm_Rifle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Norm_RPG`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Friendly.Norm_Shotgun`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Turret.Enemy_Normal`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Characters.Turret.Friendly_Normal`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Chickens`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:CinematicTrigger`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Invisible:Bool`, `Trigger:Bool`, `Visible:Bool` | S: `Disable:Bool`, `Enable:Bool`, `Invisible:Bool`, `Trigger:Bool`, `Visible:Bool`
- **`entity:ClipVolume`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:CloneFactory`**: sem descrição | E: `Clone:Bool`, `CloneDied:Bool` | S: nenhuma
- **`entity:Cloth`**: sem descrição | E: `WindOff:Bool`, `WindOn:Bool` | S: `WindOff:Bool`, `WindOn:Bool`
- **`entity:CloudBlocker`**: sem descrição | E: `EV_DecayEnd:Float`, `EV_DecayInfluence:Float`, `EV_DecayStart:Float`, `EV_Enabled:Bool` | S: `Enabled:Bool`
- **`entity:CoaxialGun`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Comment`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool` | S: `Hide:Bool`, `UnHide:Bool`
- **`entity:Constraint`**: sem descrição | E: `ConstraintBroken:Bool` | S: `ConstraintBroken:Bool`
- **`entity:Corpse`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Crabs`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:CrashSite`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:CTFBase`**: sem descrição | E: nenhuma | S: `Scored:Bool`, `Taken:Bool`
- **`entity:CTFFlag`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:DamageTestEnt`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:DangerousRigidBody`**: sem descrição | E: `Activate:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Hide:Bool`, `MakeDangerous:EntityId`, `MakeInvulnerable:Bool`, `MakeNotDangerous:Bool`, `MakeVulnerable:Bool`, `Ragdollize:Bool`, `Remove:Bool`, `ResetHealth:Bool`, `SwitchToMaterial1:Bool`, `SwitchToMaterial2:Bool`, `SwitchToMaterialOriginal:Bool`, `UnHide:Bool`, `Used:Bool` | S: `Activate:Bool`, `Break:Int`, `Dead:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `IsDangerous:Bool`, `Ragdollized:Bool`, `Remove:Bool`, `UnHide:Bool`, `Used:Bool`
- **`entity:DeadBody`**: sem descrição | E: `Awake:Bool`, `Hide:Bool`, `UnHide:Bool` | S: `Awake:Bool`, `Hit:Bool`, `Scanned:Bool`
- **`entity:DecalPlacer`**: sem descrição | E: `FileName:String`, `SpawnDecal:Bool` | S: `FileName:String`, `SpawnDecal:Bool`
- **`entity:DefaultVehicle`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:DeflectorShield`**: sem descrição | E: `Hide:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `ResetHealth:Bool`, `UnHide:Bool` | S: `Dead:Bool`, `Health:Float`, `Hit:Bool`
- **`entity:DeployableBarrier`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Disabled:Bool`, `Enabled:Bool`, `Finished:Bool`, `Hide:Bool`, `Started:Bool`, `UnHide:Bool`
- **`entity:DestroyableLight`**: sem descrição | E: `Explode:Bool`, `Hide:Bool`, `Hit:Bool`, `LightOff:Bool`, `LightOn:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `Reset:Bool`, `ResetHealth:Bool`, `UnHide:Bool` | S: `Break:Int`, `Dead:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Explode:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `LightOff:Bool`, `LightOn:Bool`, `Reset:Bool`, `UnHide:Bool`, `Used:Bool`
- **`entity:DestroyableObject`**: sem descrição | E: `Explode:Bool`, `Hide:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `Reset:Bool`, `ResetHealth:Bool`, `UnHide:Bool` | S: `Break:Int`, `Dead:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Explode:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `HitBy:EntityId`, `Reset:Bool`, `Scanned:Bool`, `UnHide:Bool`, `Used:Bool`, `UsedBy:EntityId`
- **`entity:DestroyedVehicle`**: sem descrição | E: `Activate:Bool`, `AddImpulse:Bool`, `Hide:Bool`, `OnTouch:Bool`, `Show:Bool` | S: `Activate:Bool`, `AddImpulse:Bool`, `Hide:Bool`, `OnTouch:Bool`, `Show:Bool`
- **`entity:Door`**: sem descrição | E: `Close:Bool`, `Lock:Bool`, `Open:Bool`, `UnLock:Bool` | S: `Close:Bool`, `Lock:Bool`, `Open:Bool`, `UnLock:Bool`
- **`entity:DoorPanel`**: sem descrição | E: `Destroyed:Bool`, `Hide:Bool`, `Idle:Bool`, `ScanComplete:Bool`, `ScanFailure:Bool`, `ScanSuccess:Bool`, `Scanning:Bool`, `Unhide:Bool` | S: `Destroyed:Bool`, `Idle:Bool`, `ScanComplete:Bool`, `ScanFailure:Bool`, `ScanSuccess:Bool`, `Scanning:Bool`
- **`entity:DummyPlayer`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Elevator`**: sem descrição | E: `Down:Bool`, `Up:Bool` | S: `CurrentFloor:Int`, `StartedSlidingDown:Bool`, `StartedSlidingUp:Bool`, `StoppedSlidingDown:Bool`, `StoppedSlidingUp:Bool`
- **`entity:ElevatorSwitch`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Use:Bool` | S: `Disabled:Bool`, `Enabled:Bool`, `Used:Bool`
- **`entity:Entity`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:EntityContainerObject`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:EntityFlashTag`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:EnvironmentalWeapon`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:EnvironmentLight`**: sem descrição | E: `Active:Bool`, `Disable:Bool`, `Enable:Bool` | S: `Active:Bool`
- **`entity:Explosion`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool`, `Explode:Bool` | S: `Activate:Bool`, `Deactivate:Bool`, `Explode:Bool`
- **`entity:explosivegrenade`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ExtendedClip`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Extraction`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ExtractionPoint`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ExtractionWeaponSpawn`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Fan`**: sem descrição | E: `Destroyed:Bool`, `Switch:Bool`, `TurnOff:Bool`, `TurnOn:Bool` | S: `Destroyed:Bool`, `Hit:Bool`, `TurnOff:Bool`, `TurnOn:Bool`
- **`entity:Fish`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:Flash`**: sem descrição | E: `Stop:Bool`, `Strike:Bool` | S: `Stop:Bool`, `Strike:Bool`
- **`entity:Flashlight`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:FlowgraphEntity`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Fog`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:FogVolume`**: sem descrição | E: `AO_Enabled:Bool`, `EV_Density:Float`, `EV_DensityNoiseOffset:Float`, `EV_DensityNoiseScale:Float`, `EV_DensityNoiseTimeFrequency:Float`, `EV_WindInfluence:Float` | S: `Enabled:Bool`
- **`entity:ForbiddenArea`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `SetOwner:EntityId` | S: `Disabled:Bool`, `Enabled:Bool`
- **`entity:FragGrenades`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Frogs`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:GeomCache`**: sem descrição | E: `Hide:Bool`, `PrecacheTime:Float`, `SetTime:Float`, `Start:Bool`, `StartDrawing:Bool`, `StartStreaming:Bool`, `Stop:Bool`, `StopDrawing:Bool`, `StopStreaming:Bool`, `Unhide:Bool` | S: `Precached:Bool`
- **`entity:GeomEntity`**: sem descrição | E: `Hide:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `Remove:Bool`, `ResetHealth:Bool`, `UnHide:Bool` | S: `Break:Int`, `Dead:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `Remove:Bool`, `UnHide:Bool`
- **`entity:Gladiator`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:GravityBox`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:GravitySphere`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:GravityStream`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:GravityStreamCap`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:GravityValve`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:Hazard`**: sem descrição | E: `Activated:Bool`, `Deactivated:Bool` | S: `Activated:Bool`, `Deactivated:Bool`, `Enter:Bool`, `Leave:Bool`
- **`entity:HealthPack`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:HMG`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:HMMWV`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:HUD_MessagePlane`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disabled:Bool`, `Enabled:Bool`
- **`entity:HUD_Object`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Human`**: sem descrição | E: `ClearForcedLookDir:Bool`, `ClearForcedLookObjectId:Bool`, `Disable:Bool`, `DisableUsable:Bool`, `Enable:Bool`, `EnableUsable:Bool`, `Kill:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `ResetHealth:Bool`, `SetForcedLookDir:Vec3`, `SetForcedLookObjectId:EntityId`, `Sleep:Bool`, `Spawn:Bool`, `Used:Bool`, `WakeUp:Bool` | S: `Dead:Bool`, `Disabled:Bool`, `Enabled:Bool`, `OnAlert:Bool`, `Sleep:Bool`, `Spawned:EntityId`, `Used:Bool`
- **`entity:InstantAction`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:InteractiveEntity`**: sem descrição | E: `Destroyed:Bool`, `DisableScannable:Bool`, `DisableUsable:Bool`, `EnableScannable:Bool`, `EnableUsable:Bool`, `Hide:Bool`, `Hit:Bool`, `ResetProgress:Bool`, `SetProgress:Bool`, `TurnedOff:Bool`, `TurnedOn:Bool`, `UnHide:Bool`, `Use:Bool` | S: `Destroyed:Bool`, `Hit:Bool`, `Progress:Float`, `Scanned:Bool`, `TurnedOff:Bool`, `TurnedOn:Bool`, `Used:Bool`
- **`entity:InteractiveObjectEx`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Hide:Bool`, `Reset:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Aborted:Bool`, `Disabled:Bool`, `Enabled:Bool`, `Finished:Bool`, `Hide:Bool`, `Reset:Bool`, `Started:Bool`, `UnHide:Bool`, `UsedBy:EntityId`
- **`entity:Ironsight`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:IronsightRifle`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:JointGen`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Ladder`**: sem descrição | E: `DisableUsable:Bool`, `EnableUsable:Bool`, `TopBlocked:Bool`, `TopUnblocked:Bool` | S: `PlayerOff:EntityId`, `PlayerOn:EntityId`
- **`entity:LedgeObject`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`, `StartUse:EntityId`
- **`entity:LedgeObjectStatic`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Light`**: sem descrição | E: `Active:Bool`, `Disable:Bool`, `Enable:Bool` | S: `Active:Bool`
- **`entity:Lightning`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Strike:Bool` | S: `Strike:Bool`
- **`entity:LightningArc`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Strike:Bool` | S: `EntityId:EntityId`, `StrikeTime:Float`
- **`entity:Lights.Standard.AreaLight`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.AreaLight_Flare`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Ambient_Black`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Ambient_Red`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Flare`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Projector`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_ShadowHQ`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_ShadowLQ`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Style_Blinking`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Style_Colors`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Style_Fire`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Style_Moving`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Style_Strobe`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Lights.Standard.Light_Sun_Flare`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:LocalGrid`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:MannequinEntity`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:MapIconEntity`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: nenhuma
- **`entity:MGbullet`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:MH60_Blackhawk`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:Mine`**: sem descrição | E: `Activated:Bool`, `Deactivated:Bool`, `Detonated:Bool`, `Disarmed:Bool` | S: `Activated:Bool`, `Deactivated:Bool`, `Detonated:Bool`, `Disarmed:Bool`
- **`entity:MineField`**: sem descrição | E: `SetDestroyed:Bool`, `SetScanned:Bool` | S: `Destroyed:Bool`, `Scanned:Bool`
- **`entity:MissionObjective`**: sem descrição | E: `Activate:Bool`, `Completed:Bool`, `Deactivate:Bool`, `Failed:Bool`, `SilentActivate:Bool`, `SilentDeactivate:Bool` | S: `Activated:Bool`, `Completed:Bool`, `Deactivated:Bool`, `Failed:Bool`
- **`entity:MPPath`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:NavigationSeedPoint`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:NoAttachmentBarrel`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:NoAttachmentBottom`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:NoWeapon`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:NullAI`**: sem descrição | E: `ClearForcedLookDir:Bool`, `ClearForcedLookObjectId:Bool`, `Disable:Bool`, `DisableUsable:Bool`, `Enable:Bool`, `EnableUsable:Bool`, `Kill:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `ResetHealth:Bool`, `SetForcedLookDir:Vec3`, `SetForcedLookObjectId:EntityId`, `Sleep:Bool`, `Spawn:Bool`, `Used:Bool`, `WakeUp:Bool` | S: `Dead:Bool`, `Disabled:Bool`, `Enabled:Bool`, `OnAlert:Bool`, `Sleep:Bool`, `Spawned:EntityId`, `Used:Bool`
- **`entity:ParticleEffect`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Kill:Bool`, `Restart:Bool`, `Spawn:Bool` | S: `Disable:Bool`, `Enable:Bool`, `Restart:Bool`, `Spawn:Bool`
- **`entity:ParticlePhysics`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PickableAmmo`**: sem descrição | E: `DisableUsable:Bool`, `EnableUsable:Bool`, `Used:Bool` | S: `DisableUsable:Bool`, `EnableUsable:Bool`, `Used:Bool`
- **`entity:PickAndThrowWeapon`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Pistol`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:PistolBullet`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PistolBulletAmmo`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:PistolBulletIncendiary`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PistolIncendiaryAmmo`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Player`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PlayerHeavy`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PlayerModelChanger`**: sem descrição | E: `ChangePlayerModel:Bool`, `Reset:Bool` | S: `ChangePlayerModel:Bool`, `Reset:Bool`
- **`entity:PlayerProximityTrigger`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PowerStruggle`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PrecacheCamera`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:PressurizedObject`**: sem descrição | E: `Hide:Bool`, `Hit:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `ResetHealth:Bool`, `UnHide:Bool` | S: `Dead:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `Scanned:Bool`, `UnHide:Bool`
- **`entity:PrismObject`**: sem descrição | E: `Hide:Bool`, `Show:Bool` | S: `Hide:Bool`, `Show:Bool`
- **`entity:ProceduralObject`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Domestic/Furniture.Shelf_Wood_Big`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Domestic/Furniture.Shelf_Wood_Sml`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Lights.Mine_Lamp`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Marine.LobsterCage`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost01a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost01b`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost01c`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost02a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost02b`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost03a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.LampPost04a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Mine.PowerPole01a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Storage.Civil_Crate_Closed`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Storage.Wooden_Barrel_Large`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Destroyable.Storage.Wooden_Barrel_Small`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Interactive.Switches.light_switch`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Interactive.Switches.small_switch`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Furniture.Bench`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Furniture.Chair`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Furniture.Shelf_short`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Furniture.Shelf_tall`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Furniture.Table`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.can_a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.can_b`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box100`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box30`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box60_a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box60_b`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box60_c`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box80_a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box80_b`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.cardboard_box80_c`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.garbage_bag_a`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.garbage_bag_b`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.garbage_bag_c`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.garbage_bag_d`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.garbage_bag_e`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Junk.tire`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Marine.Lifebelt`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Marine.Lobster_Cage`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Props_Physics.Marine.Pallet`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ProximityTrigger`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Enter:Bool`, `Leave:Bool` | S: `Disable:Bool`, `Enable:Bool`, `Enter:EntityId`, `Faction:String`, `Leave:EntityId`, `NrOfEntitiesInside:Int`, `Sender:EntityId`
- **`entity:Rain`**: sem descrição | E: `Amount:Float`, `Disable:Bool`, `Enable:Bool`, `MistAmount:Float`, `PuddlesAmount:Float`, `Radius:Float`, `RainDropsAmount:Float`, `RainDropsSpeed:Float` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:RaisingWater`**: sem descrição | E: `RaiseWater:Bool`, `StopWater:Bool` | S: `RaiseWater:Bool`, `StopWater:Bool`, `WaterEnded:Bool`
- **`entity:ReplayActor`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ReplayObject`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Rifle`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:RifleBullet`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:RigidBody`**: sem descrição | E: `Activate:Bool`, `AddImpulse:Bool`, `Hide:Bool`, `OnTouch:Bool`, `Show:Bool` | S: `Activate:Bool`, `AddImpulse:Bool`, `Hide:Bool`, `OnTouch:Bool`, `Show:Bool`
- **`entity:RigidBodyEx`**: sem descrição | E: `Activate:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Hide:Bool`, `MakeInvulnerable:Bool`, `MakeVulnerable:Bool`, `Ragdollize:Bool`, `Remove:Bool`, `ResetHealth:Bool`, `SwitchToMaterial1:Bool`, `SwitchToMaterial2:Bool`, `SwitchToMaterialOriginal:Bool`, `UnHide:Bool`, `Used:Bool` | S: `Activate:Bool`, `Break:Int`, `Dead:Bool`, `DisableUsable:Bool`, `EnableUsable:Bool`, `Health:Float`, `Hide:Bool`, `Hit:Bool`, `Ragdollized:Bool`, `Remove:Bool`, `UnHide:Bool`, `Used:Bool`
- **`entity:RigidBodyLight`**: sem descrição | E: `Disable:Bool`, `DisableUsable:Bool`, `Enable:Bool`, `EnableUsable:Bool`, `Hide:Bool`, `UnHide:Bool` | S: `Break:Bool`, `DisableUsable:Bool`, `Disabled:Bool`, `EnableUsable:Bool`, `Enabled:Bool`, `Health:Float`, `Hidden:Bool`, `UnHidden:Bool`, `Used:Bool`
- **`entity:Rocket`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:RocketLauncher`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Rope`**: sem descrição | E: `ChainBroken:Bool` | S: `ChainBroken:Bool`
- **`entity:RopeEntity`**: sem descrição | E: `BreakDist:Float`, `BreakEnd:Bool`, `BreakStart:Bool`, `Disable:Bool`, `Enable:Bool`, `GetLength:Bool`, `Hide:Bool`, `Length:Float`, `MaxForce:Float`, `PhysIdEnd:Int`, `PhysIdStart:Int`, `PtEnd:Vec3`, `PtStart:Vec3`, `Radius:Float`, `Remove:Bool`, `SegCount:Int`, `SleepSpeed:Float`, `UnHide:Bool` | S: `Break:Int`, `Hide:Bool`, `Length:Float`, `Remove:Bool`, `Strained:Bool`, `UnHide:Bool`
- **`entity:samplebike`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:ScanSpot`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Scanned:Bool`
- **`entity:Shake`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:ShootingTarget`**: sem descrição | E: `Activated:Bool`, `Deactivated:Bool` | S: `Activated:Bool`, `Deactivated:Bool`, `Hit:Int`, `PlayerOne:Int`, `PlayerTwo:Int`
- **`entity:Shotgun`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:ShotgunAmmo`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:ShotgunShell`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ShotgunShellSolid`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:ShotgunSolidAmmo`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Silencer`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:SinglePlayer`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:SmartMine`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Exploded:Bool`
- **`entity:SmartObject`**: sem descrição | E: `Used:Bool` | S: `NavigationStarted:EntityId`, `Used:Bool`
- **`entity:SmartObjectCondition`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:smokegrenade`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:SmokeGrenades`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Snake`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:SniperScope`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Snow`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `FrostAmount:Float`, `Radius:Float`, `SnowAmount:Float`, `SnowFallBrightness:Float`, `SnowFallGravityScale:Float`, `SnowFallTurbulence:Float`, `SnowFallTurbulenceFreq:Float`, `SnowFallWindScale:Float`, `SnowFlakeSize:Float`, `SurfaceFreezing:Float` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:SpawnGroup`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: nenhuma
- **`entity:SpawnPoint`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `Spawn:Bool` | S: `Disabled:Bool`, `Enabled:Bool`, `Spawn:EntityId`
- **`entity:SpectatorPoint`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:SpeedBoat`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:SpotterScannable`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `EMP:Bool`, `Enable:Bool`, `Entity:EntityId`, `ScanEnded:Bool`, `ScanStarted:Bool`, `Spotter:EntityId`, `SpotterInterested:Bool`
- **`entity:swat_van`**: sem descrição | E: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool` | S: `Destroy:Bool`, `Disable:Bool`, `DisableEngine:Bool`, `DisableMovement:Bool`, `Enable:Bool`, `EnableEngine:Bool`, `EnableMovement:Bool`, `OnPassengerEnter:EntityId`, `OnPassengerExit:EntityId`
- **`entity:Switch`**: sem descrição | E: `Destroyed:Bool`, `Disable:Bool`, `Enable:Bool`, `Hide:Bool`, `Hit:Bool`, `Switch:Bool`, `TurnedOff:Bool`, `TurnedOn:Bool`, `Unhide:Bool` | S: `Destroyed:Bool`, `Disable:Bool`, `Enable:Bool`, `Hide:Bool`, `Hit:Bool`, `TurnedOff:Bool`, `TurnedOn:Bool`, `Unhide:Bool`, `UsedBy:EntityId`
- **`entity:TacticalEntity`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Scanned:Bool`
- **`entity:TagNamePoint`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:TagPoint`**: Descrição do catálogo (em inglês): "Entity Position/Rotation/Scale" | E: `pos:Vec3`, `rotate:Vec3`, `scale:Vec3`, `CoordSys:Int` | S: `pos:Vec3`, `rotate:Vec3`, `scale:Vec3`, `fwdDir:Vec3`, `rightDir:Vec3`, `upDir:Vec3`
- **`entity:Tank125`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:TankCannon`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:TeamInstantAction`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:Tornado`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`, `TargetReached:Bool`
- **`entity:Turret`**: sem descrição | E: `Disable:Bool`, `Enable:Bool`, `SetDeployed:Bool`, `SetPartiallyDeployed:Bool`, `SetUndeployed:Bool` | S: `Destroyed:Bool`
- **`entity:TurretGun`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool`, `Use:Bool`, `UserId:EntityId` | S: `Hide:Bool`, `UnHide:Bool`, `Used:EntityId`
- **`entity:Turtles`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool` | S: `Activate:Bool`, `Deactivate:Bool`
- **`entity:UIEntity`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:VehiclePartDetached`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:VehicleSeatSerializer`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:VicinityDependentObjectMover`**: sem descrição | E: `DisableAreaTrigger:Bool`, `EnableAreaTrigger:Bool`, `ForceReverseMoveToStartPos:Bool`, `ForceToTargetPos:Bool`, `Hide:Bool`, `MoveBack:Bool`, `MoveTo:Bool`, `Reset:Bool`, `Unhide:Bool` | S: `MoveBackComplete:Bool`, `MoveBackStart:Bool`, `MoveToComplete:Bool`, `MoveToStart:Bool`, `OnForceToTargetPos:Bool`, `OnHide:Bool`, `OnReset:Bool`, `OnUnhide:Bool`
- **`entity:ViewDist`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:VTOLSpawnPoint`**: sem descrição | E: nenhuma | S: nenhuma
- **`entity:WaterPuddle`**: sem descrição | E: `Hide:Bool`, `UnHide:Bool` | S: `Hidden:Bool`, `UnHidden:Bool`
- **`entity:WaterRipplesGenerator`**: sem descrição | E: `AutoSpawn:Bool`, `Disable:Bool`, `Enable:Bool`, `Frequency:Float`, `RandomFreq:Float`, `RandomOffset:Vec3`, `RandomScale:Float`, `RandomStrength:Float`, `Scale:Float`, `SpawnOnMovement:Bool`, `Strength:Float` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:WaterVolume`**: sem descrição | E: `Hide:Bool`, `PhysicsDisable:Bool`, `PhysicsEnable:Bool`, `UnHide:Bool` | S: `Hidden:Bool`, `UnHidden:Bool`
- **`entity:Wind`**: sem descrição | E: `Disable:Bool`, `Enable:Bool` | S: `Disable:Bool`, `Enable:Bool`
- **`entity:WindArea`**: sem descrição | E: `Activate:Bool`, `Deactivate:Bool`, `Speed:Float` | S: `Activate:Bool`, `Deactivate:Bool`

## UI:* (nós de interface)

A maior parte dos nós `UI:` é montada pela engine a partir dos elementos de interface (XML em `Libs/UI/UIElements`) e dos sistemas de eventos de interface (`Code/CryEngine/CryAction/FlashUI/FlashUI.cpp:1034`). Outro projeto, com outros elementos, terá outra lista. E = entradas, S = saídas.

### Eventos de elementos de interface (29)

Um nó por evento declarado em um elemento de interface (`Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:783`). `onEvent` dispara quando o filme Flash levanta o evento; `instanceID` escolhe e informa a instância; `Port` escolhe um parâmetro (-1 dispara sempre) e `Idx` é o valor que ele precisa ter; as demais saídas entregam os parâmetros.

- **`UI:Events:HUD2D:OnChatMessageCancel`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:HUD2D:OnChatMessageSend`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Message:String`
- **`UI:Events:HUD3D:OnTransmissionDone`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:MainMenu:OnButton`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:String`
- **`UI:Events:MainMenu:OnConfirm`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `id:String`, `Accepted:Bool`
- **`UI:Events:MainMenu:OnControlChanged`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:String`, `Value:Any`
- **`UI:Events:MainMenu:OnPlayerMuteChanged`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:String`, `Index:String`, `Muted:Bool`
- **`UI:Events:MainMenu:OnSound`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:MainMenu:OnTextFieldChanged`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:String`, `Value:String`
- **`UI:Events:Menu_Dialogs:OnConfirm`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Int`, `Return:Int`, `Param:String`
- **`UI:Events:Menu_Dialogs:PlaySound`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:PerformanceDebug:OnUiReady`**: Descrição do catálogo (em inglês): "Raised once when the SWF has started" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Name:Any`
- **`UI:Events:PerformanceDebug:OnWidget`**: Descrição do catálogo (em inglês): "Raised by every interactive widget" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:USMPlayer:OnFileNotFound`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:USMPlayer:OnLooped`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:USMPlayer:OnPause`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:USMPlayer:OnPlay`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:USMPlayer:OnResume`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`
- **`UI:Events:USMPlayer:OnStop`**: sem descrição | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `VideoFinished:Bool`
- **`UI:Events:WidgetShowcase:OnCharged`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnMenuButton`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnOption`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnReloaded`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnResolution`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnScriptMessage`**: Descrição do catálogo (em inglês): "Raised by the HTML script (data-swf-events)" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Arg1:Any`, `Arg2:Any`, `Arg3:Any`
- **`UI:Events:WidgetShowcase:OnSlider`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnTab`**: Descrição do catálogo (em inglês): "data-event" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`
- **`UI:Events:WidgetShowcase:OnUiReady`**: Descrição do catálogo (em inglês): "Raised once when the SWF has started" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Name:Any`
- **`UI:Events:WidgetShowcase:OnWidget`**: Descrição do catálogo (em inglês): "Raised by every interactive widget" | E: `instanceID:Int`, `Port:Int`, `Idx:String` | S: `onEvent:Void`, `instanceID:Int`, `Id:Any`, `Value:Any`

### Funções de elementos de interface (123)

Um nó por função declarada em um elemento (ou em um movie clip dele) (`Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:941`). Ativar `Call` chama a função no Flash da instância `instanceID`; saem `ReturnVal` e `OnCall`.

- **`UI:Functions:Demo_Speedo:AllowFakeRevsAndGears`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `_allowFakeRevsAndGears:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:Demo_Speedo:SetFakeGearSpeeds`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:Demo_Speedo:SetSpeedUnits`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `_speedUnits:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:Demo_Speedo:UpdateSpeedometer`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `_speed:Float` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:DisplayChatMessage`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Player:String`, `Message:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:OnHideScoreboard`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:OnShoot`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:OnShowScoreboard`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:RemoveScoreBoardItem`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `PlayerID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:SetWeapon`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `WeaponName:String`, `Zoomed:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:SetZoomDistance`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `distance:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:SetZoomMode`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Step:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:StartChat`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD2D:UpdateOrAddScoreboardItem`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `PlayerID:Int`, `Name:String`, `Kills:Int`, `Deaths:Int`, `Team:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:AddMpMessage`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `MsgType:String`, `Str1:String`, `Str2:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:AddRadarItem`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `ID:Int`, `ItemType:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:DisplayMessage`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Message:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:HideMessage`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:HideMissionMessageDetail`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:HideMissionMessagePrimary`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:HideMissionMessageSecondary`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:PlayVideo`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Movie:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:QueueMissionMessageDetail`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Message:String`, `TypingSpeed:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:RemoveRadarItem`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `ID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:ScaleMap`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Factor:Float` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetAmmo`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Ammo:Int`, `LowAmmo:String`, `OutOfAmmo:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetHealth`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Health:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetPlayerPos`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `X:Float`, `Y:Float`, `Rot:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetStamina`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Stamina:Float` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetThreatLevel`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `threatLevel:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetupMap`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `MapFile:String`, `Width:Int`, `Height:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:SetWeapon`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `WeaponName:String`, `AmmoTypeName:String`, `IsMelee:Bool`, `PoolAmmo:Int`, `MaxAmmo:Int`, `LowAmmo:String`, `OutOfAmmo:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:ShowMissionMessagePrimary`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Message:String`, `TypingSpeed:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:ShowMissionMessageSecondary`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Message:String`, `TypingSpeed:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:ShowNextMissionMessageDetail`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:HUD3D:UpdateRadarItem`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `ID:Int`, `X:Float`, `Y:Float`, `Rot:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddActionButton`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddApplyButton`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddBackButton`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddButton`**: Descrição do catálogo (em inglês): "Adds a button to the menu" | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `consoleButtonCaption:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddButtonDisabled`**: Descrição do catálogo (em inglês): "Adds a disabled button to the menu" | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddDefaultsButton`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddImage`**: Descrição do catálogo (em inglês): "Adds an image to the scene" | E: `Call:Any`, `instanceID:Int`, `path:String`, `id:String`, `x:Int`, `y:Int`, `w:Int`, `h:Int`, `visible:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddLeaderboard`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `columnTitles:String`, `linebreakIndex:Int`, `scrollable:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddListbox`**: Descrição do catálogo (em inglês): "Adds a listbox to the menu" | E: `Call:Any`, `instanceID:Int`, `id:String`, `caption:String`, `Tooltip:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddListboxItem`**: Descrição do catálogo (em inglês): "Adds an item to a listbox" | E: `Call:Any`, `instanceID:Int`, `id:String`, `caption:String`, `value:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddListboxItems`**: Descrição do catálogo (em inglês): "Adds item to a listbox you have first set the arrays 'ListBoxCaptions' and 'ListBoxValues'" | E: `Call:Any`, `instanceID:Int`, `id:String`, `captions:String`, `values:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddPlayerListboxItem`**: Descrição do catálogo (em inglês): "Adds a player-item to a listbox. provides mute functionality for voicechat" | E: `Call:Any`, `instanceID:Int`, `id:String`, `caption:String`, `value:String`, `muted:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddQuitButton`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddScreenText`**: Descrição do catálogo (em inglês): "Add ScreenText" | E: `Call:Any`, `instanceID:Int`, `text:String`, `id:String`, `alignment:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddSeparator`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Caption:String`, `ID:String`, `Tooltip:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddSlider`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `min:Float`, `max:Float`, `step:Float`, `value:Float`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddSwitch`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `value:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddSwitchOption`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String`, `caption:String`, `value:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddSwitchOptionsFromString`**: Descrição do catálogo (em inglês): "Adds comma seperated string to switch as options" | E: `Call:Any`, `instanceID:Int`, `id:String`, `options:String`, `delimter:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddTextField`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String`, `tooltip:String`, `consoleButtonCaption:String`, `isSending:Bool`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AddUserStats`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `linebreakIndex:Int`, `scrollable:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AppendLeaderboardRow`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `data:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:AppendUserStatsCell`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `title:String`, `value:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ClearLeaderboard`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ClearListBox`**: Descrição do catálogo (em inglês): "Clears a listbox" | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ClearSwitchOptions`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ClearUserStats`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:DisplayLoadingDialog`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `caption:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:GetControlVal`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:GetListboxItemCaption`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:GetListboxItemValue`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:GetTextFieldText`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:HideBackGroundIMG`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:HideConfirmation`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:HideImage`**: Descrição do catálogo (em inglês): "Hides an added image" | E: `Call:Any`, `instanceID:Int`, `id:String`, `fadeTime:Float` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:hideLoader`**: Descrição do catálogo (em inglês): "Hide Loading Screen" | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:hideLogo`**: Descrição do catálogo (em inglês): "Hide the logo and show page name" | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:RemoveButton`**: Descrição do catálogo (em inglês): "Removes a button from the menu" | E: `Call:Any`, `instanceID:Int`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:RemoveListboxItem`**: Descrição do catálogo (em inglês): "Adds an item to a listbox" | E: `Call:Any`, `instanceID:Int`, `id:String`, `index:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:RemoveLoadingDialog`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SendChatMessage`**: Descrição do catálogo (em inglês): "Receive global chat" | E: `Call:Any`, `instanceID:Int`, `ID:String`, `Message:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetControlVal`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String`, `value:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetLeaderboardItemIcon`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `index:Int`, `iconKeyframe:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetLoadingImage`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `image:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetMenuVisible`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `visible:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetPlayerMuted`**: Descrição do catálogo (em inglês): "Adds an item to a listbox" | E: `Call:Any`, `instanceID:Int`, `id:String`, `index:String`, `muted:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetTextFieldText`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `id:String`, `value:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetupScreen`**: Descrição do catálogo (em inglês): "Setup a new screen" | E: `Call:Any`, `instanceID:Int`, `Caption:String`, `ShowLine:Bool`, `MaxButtons:Int`, `ButtonXPos:Int`, `ButtonYPos:Int`, `ButtonOffset:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetUserStatsItemColor`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `index:Int`, `color:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:SetVersion`**: Descrição do catálogo (em inglês): "Set Version" | E: `Call:Any`, `instanceID:Int`, `version:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ShowBackground`**: Descrição do catálogo (em inglês): "Show/Hide background" | E: `Call:Any`, `instanceID:Int`, `show:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ShowBackGroundIMG`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ShowConfirmation`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `message:String`, `btn1Caption:String`, `btn2Caption:String`, `id:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:ShowImage`**: Descrição do catálogo (em inglês): "Shows an added image" | E: `Call:Any`, `instanceID:Int`, `id:String`, `fadeTime:Float` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:showLoader`**: Descrição do catálogo (em inglês): "Show Loading Screen" | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:showLogo`**: Descrição do catálogo (em inglês): "Show the logo and hide page name" | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:MainMenu:StartCountDown`**: Descrição do catálogo (em inglês): "Set Version" | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:Menu_Dialogs:AddDialog`**: Descrição do catálogo (em inglês): "Adds a dialog to the screen" | E: `Call:Any`, `instanceID:Int`, `Id:Int`, `type:String`, `Title:String`, `Message:String`, `Param1:String`, `Param2:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:Menu_Dialogs:RemoveDialog`**: Descrição do catálogo (em inglês): "Removes a dialog from the screen" | E: `Call:Any`, `instanceID:Int`, `Id:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:Call`**: Descrição do catálogo (em inglês): "Calls a function defined in the HTML script" | E: `Call:Any`, `instanceID:Int`, `Name:Any`, `Arg1:Any`, `Arg2:Any`, `Arg3:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetEnabled`**: Descrição do catálogo (em inglês): "Enables or disables a widget (disabled widgets are dimmed)" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Enabled:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetOptions`**: Descrição do catálogo (em inglês): "Replaces the options of a cycler ("A|B|C")" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Options:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetPanel`**: Descrição do catálogo (em inglês): "Exported from the HTML script" | E: `Call:Any`, `instanceID:Int`, `data:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetPaused`**: Descrição do catálogo (em inglês): "Pauses or resumes a looping progress bar or ring" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Paused:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetText`**: Descrição do catálogo (em inglês): "Sets a data-bind text or the value text of a widget" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Text:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetValue`**: Descrição do catálogo (em inglês): "Sets a widget value (number, index, option value or tab id) without raising its event" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Value:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:PerformanceDebug:SetVisible`**: Descrição do catálogo (em inglês): "Shows or hides a widget or an element with an id" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Visible:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:MirrowVideo`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Mirrow:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:Pause`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:Play`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:Resume`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:SelectAudioChannel`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Channel:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:SelectSubtitleChannel`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Channel:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:SetBGAlpha`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Alpha:Float` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:SetInvisible`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:SetLoopMode`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Loop:Bool` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:SetMoviePath`**: sem descrição | E: `Call:Any`, `instanceID:Int`, `Movie:String` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:USMPlayer:Stop`**: sem descrição | E: `Call:Any`, `instanceID:Int` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:Call`**: Descrição do catálogo (em inglês): "Calls a function defined in the HTML script" | E: `Call:Any`, `instanceID:Int`, `Name:Any`, `Arg1:Any`, `Arg2:Any`, `Arg3:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetAmmo`**: Descrição do catálogo (em inglês): "Exported from the HTML script" | E: `Call:Any`, `instanceID:Int`, `count:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetEnabled`**: Descrição do catálogo (em inglês): "Enables or disables a widget (disabled widgets are dimmed)" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Enabled:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetHealth`**: Descrição do catálogo (em inglês): "Exported from the HTML script" | E: `Call:Any`, `instanceID:Int`, `value:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetOptions`**: Descrição do catálogo (em inglês): "Replaces the options of a cycler ("A|B|C")" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Options:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetPaused`**: Descrição do catálogo (em inglês): "Pauses or resumes a looping progress bar or ring" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Paused:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetText`**: Descrição do catálogo (em inglês): "Sets a data-bind text or the value text of a widget" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Text:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetValue`**: Descrição do catálogo (em inglês): "Sets a widget value (number, index, option value or tab id) without raising its event" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Value:Any` | S: `OnCall:Void`, `ReturnVal:Any`
- **`UI:Functions:WidgetShowcase:SetVisible`**: Descrição do catálogo (em inglês): "Shows or hides a widget or an element with an id" | E: `Call:Any`, `instanceID:Int`, `Id:Any`, `Visible:Any` | S: `OnCall:Void`, `ReturnVal:Any`

### Eventos enviados do jogo para a interface (57)

Um nó por evento que um sistema de eventos da engine ou do jogo envia à interface (`Code/CryEngine/CryAction/FlashUI/FlashUIEventNodes.cpp:102`). `onEvent` dispara quando ele chega, com os parâmetros nas demais saídas; `Port` e `Idx` filtram como nos eventos de elementos.

- **`UI:Events:Dialogs:DisplayAcceptDecline`**: Descrição do catálogo (em inglês): "Display accept/decline dialog" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`, `Button1:String`, `Button2:String`
- **`UI:Events:Dialogs:DisplayConfirm`**: Descrição do catálogo (em inglês): "Display confirm dialog" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`, `Button1:String`, `Button2:String`
- **`UI:Events:Dialogs:DisplayError`**: Descrição do catálogo (em inglês): "Display error dialog" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`, `Button1:String`, `Button2:String`
- **`UI:Events:Dialogs:DisplayInputDialog`**: Descrição do catálogo (em inglês): "Display input dialog" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`, `Default:String`
- **`UI:Events:Dialogs:DisplayOk`**: Descrição do catálogo (em inglês): "Display ok dialog" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`, `Button1:String`, `Button2:String`
- **`UI:Events:Dialogs:DisplayWaitDialog`**: Descrição do catálogo (em inglês): "Display wait dialog - this dialog should stay until it is removed via RemoveDialog event" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`
- **`UI:Events:Dialogs:DisplayWarning`**: Descrição do catálogo (em inglês): "Display error dialog" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`, `Title:String`, `Message:String`, `Button1:String`, `Button2:String`
- **`UI:Events:Dialogs:HideDialogAsset`**: Descrição do catálogo (em inglês): "Hides error dialog flash asset" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:Dialogs:RemoveDialog`**: Descrição do catálogo (em inglês): "Removes a dialog from screen" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `DialogId:Int`
- **`UI:Events:Dialogs:ShowDialogAsset`**: Descrição do catálogo (em inglês): "Displays error dialog flash asset" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:Input:OnExclusiveControllerDisconnected`**: Descrição do catálogo (em inglês): "triggered once the exclusive controller got disconnected" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:Input:OnKeyboardCancelled`**: Descrição do catálogo (em inglês): "triggered once keyboard is cancelled" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:Input:OnKeyboardDone`**: Descrição do catálogo (em inglês): "triggered once keyboard is done" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `String:String`
- **`UI:Events:LobbyMP:GetFriendsCompleted`**: Descrição do catálogo (em inglês): "Triggered when friends are found and stored in container" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:LobbyMP:HideLoadingDialog`**: Descrição do catálogo (em inglês): "Requests to hide a loading dialog - when something took longer then usual" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `LoadingDialog:String`
- **`UI:Events:LobbyMP:InviteAccepted`**: Descrição do catálogo (em inglês): "An invite to a game was accepted" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:LobbyMP:LeaderboardEntry`**: Descrição do catálogo (em inglês): "Triggered when ReadLeaderboard is fired" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Array:String`
- **`UI:Events:LobbyMP:NatTypeUpdated`**: Descrição do catálogo (em inglês): "Triggered when new NAT info is available (psn/xlive)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:LobbyMP:PlayerIDList`**: Descrição do catálogo (em inglês): "Triggered when GetPlayerList is fired" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Array:String`
- **`UI:Events:LobbyMP:PlayerList`**: Descrição do catálogo (em inglês): "Triggered when GetPlayerList is fired" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Array:String`
- **`UI:Events:LobbyMP:SearchCompleted`**: Descrição do catálogo (em inglês): "A lobby search query was completed" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:LobbyMP:SearchStarted`**: Descrição do catálogo (em inglês): "A lobby search query was started" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:LobbyMP:ServerFound`**: Descrição do catálogo (em inglês): "Triggered when server is found" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ServerId:Int`, `ServerName:String`
- **`UI:Events:LobbyMP:ShowLoadingDialog`**: Descrição do catálogo (em inglês): "Requests to show loading dialog - when something takes longer then usual" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `LoadingDialog:String`
- **`UI:Events:LobbyMP:UserStatRead`**: Descrição do catálogo (em inglês): "Triggered when a user stat is returned (from GetUserStats)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Name:String`, `Val:Any`
- **`UI:Events:MenuEvents:OnStartIngameMenu`**: Descrição do catálogo (em inglês): "Triggered if the IngameMenu should be displayed" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:MenuEvents:OnStopIngameMenu`**: Descrição do catálogo (em inglês): "Triggered if the IngameMenu should be hidden" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:MP:ChatMessageReceived`**: Descrição do catálogo (em inglês): "Triggered when chatmessages is received" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Player:String`, `Message:String`
- **`UI:Events:MP:EnteredGame`**: Descrição do catálogo (em inglês): "Triggered once the local player enters the game" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:MP:OnGetName`**: Descrição do catálogo (em inglês): "Triggers once the "GetPlayerName" node was called" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Name:String`
- **`UI:Events:MP:OnGetServerName`**: Descrição do catálogo (em inglês): "Triggers once the "GetLastServer" node was called" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Address:String`
- **`UI:Events:MP:PlayerJoined`**: Descrição do catálogo (em inglês): "Triggered if a player joins the game" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ID:Int`, `Name:String`
- **`UI:Events:MP:PlayerKilled`**: Descrição do catálogo (em inglês): "Triggered if a player gets killed" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ID:Int`, `Name:String`, `ShooterID:Int`, `ShooterName:String`
- **`UI:Events:MP:PlayerLeft`**: Descrição do catálogo (em inglês): "Triggered if a player left the game" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ID:Int`, `Name:String`
- **`UI:Events:MP:PlayerRenamed`**: Descrição do catálogo (em inglês): "Triggered if a player was renamed" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ID:Int`, `NewName:String`
- **`UI:Events:MP:ScoreBoardItemWasUpdated`**: Descrição do catálogo (em inglês): "Triggered to update an item on the scoreboard" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ID:Int`, `Name:String`, `Kills:Int`, `Deaths:Int`, `Team:String`
- **`UI:Events:Settings:OnGameSettingsChanged`**: Descrição do catálogo (em inglês): "Triggered if game settings changed" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `MouseSensitivity:Float`, `InvertMouse:Bool`, `InvertController:Bool`
- **`UI:Events:Settings:OnGraphicChanged`**: Descrição do catálogo (em inglês): "Triggered on graphic settings change" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Resolution:Int`, `ResX:Int`, `ResY:Int`, `FullScreen:Bool`
- **`UI:Events:Settings:OnLevelItem`**: Descrição do catálogo (em inglês): "Triggered once per level if levels were requested." | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `LevelLabel:String`, `LevelName:String`, `LevelPath:String`
- **`UI:Events:Settings:OnResolutionItem`**: Descrição do catálogo (em inglês): "Triggered once per each resolution if resolutions were requested." | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `ResString:String`, `ID:Int`
- **`UI:Events:Settings:OnResolutions`**: Descrição do catálogo (em inglês): "Triggered if resolutions were requested." | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Array:String`
- **`UI:Events:Settings:OnSoundChanged`**: Descrição do catálogo (em inglês): "Triggered if sound volume changed" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Music:Float`, `SFx:Float`, `Video:Float`
- **`UI:Events:System:OnConnect`**: Descrição do catálogo (em inglês): "Triggered if connect to a server (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Server:String`
- **`UI:Events:System:OnDisconnect`**: Descrição do catálogo (em inglês): "Triggered if connect to a server (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Error:String`
- **`UI:Events:System:OnGamePause`**: Descrição do catálogo (em inglês): "Triggered game is paused (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnGameplayEnded`**: Descrição do catálogo (em inglês): "Triggered if gameplay ends (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnGameplayStarted`**: Descrição do catálogo (em inglês): "Triggered if gameplay starts (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnGameResume`**: Descrição do catálogo (em inglês): "Triggered if game is resumed (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnLoadingComplete`**: Descrição do catálogo (em inglês): "Triggered if loading is complete (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Level:String`
- **`UI:Events:System:OnLoadingError`**: Descrição do catálogo (em inglês): "Triggered if an error occurred during loading (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnLoadingProgress`**: Descrição do catálogo (em inglês): "Triggered during loading progress (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Progress:Int`
- **`UI:Events:System:OnLoadingStart`**: Descrição do catálogo (em inglês): "Triggered if level is loading (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Level:String`, `Video:String`, `Image:String`, `Text:String`
- **`UI:Events:System:OnReload`**: Descrição do catálogo (em inglês): "Triggered if ui is reloaded (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnSystemShutdown`**: Descrição do catálogo (em inglês): "Triggered if system shuts down (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnSystemStarted`**: Descrição do catálogo (em inglês): "Triggered if system is started (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `AutoLevelLoad:Bool`, `Array:String`
- **`UI:Events:System:OnUnloadComplete`**: Descrição do catálogo (em inglês): "Triggered if level unload is completed (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`
- **`UI:Events:System:OnUnloadStart`**: Descrição do catálogo (em inglês): "Triggered if level unload starts (Not in Editor!)" | E: `Port:Int`, `Idx:String` | S: `onEvent:Void`, `Level:String`, `Image:String`

### Funções chamadas da interface para o jogo (52)

Um nó por função que um sistema de eventos oferece (`Code/CryEngine/CryAction/FlashUI/FlashUIEventNodes.cpp:17`). Ativar `send` executa a função com os parâmetros das entradas; `OnEvent` dispara depois do envio, com os valores de retorno nas demais saídas.

- **`UI:Functions:Dialogs:DialogResult`**: Descrição do catálogo (em inglês): "Call this to return a dialog result" | E: `send:Any`, `DialogId:Int`, `DialogResult:Int`, `Message:String` | S: `OnEvent:Void`
- **`UI:Functions:Game:ExitGame`**: Descrição do catálogo (em inglês): "Quit the game" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Game:LoadGame`**: Descrição do catálogo (em inglês): "Quickload current game" | E: `send:Any`, `Resume:Bool` | S: `OnEvent:Void`
- **`UI:Functions:Game:LoadLevel`**: Descrição do catálogo (em inglês): "Loads a level" | E: `send:Any`, `Level:String`, `Server:Bool`, `GameRules:String` | S: `OnEvent:Void`
- **`UI:Functions:Game:PauseGame`**: Descrição do catálogo (em inglês): "Pause the game (does not pause in mp)" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Game:ReloadLevel`**: Descrição do catálogo (em inglês): "Reload current level" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Game:ResumeGame`**: Descrição do catálogo (em inglês): "Resumes the game (does not pause in mp)" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Game:SaveGame`**: Descrição do catálogo (em inglês): "Quicksave current game" | E: `send:Any`, `Resume:Bool` | S: `OnEvent:Void`
- **`UI:Functions:Game:StartGame`**: Descrição do catálogo (em inglês): "Starts the current game (sends the GAMEPLAY START event)" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Input:ShowVirtualKeyboard`**: Descrição do catálogo (em inglês): "Displays the virtual keyboard" | E: `send:Any`, `Title:String`, `Value:String`, `MaxChars:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:AwardTrophy`**: Descrição do catálogo (em inglês): "Test award trophy" | E: `send:Any`, `TrophyNr:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:GetFriends`**: Descrição do catálogo (em inglês): "Get online friends" | E: `send:Any`, `Container:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:GetPlayerlist`**: Descrição do catálogo (em inglês): "Get list of all players in lobby" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:GetUserStats`**: Descrição do catálogo (em inglês): "Get online stats" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:HostGame`**: Descrição do catálogo (em inglês): "Host a game, providing a map-path" | E: `send:Any`, `LAN:Bool`, `MapPath:String`, `Gamerules:String` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:InviteFriend`**: Descrição do catálogo (em inglês): "Get online friends" | E: `send:Any`, `Container:Int`, `FriendIdx:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:JoinGame`**: Descrição do catálogo (em inglês): "Join a game" | E: `send:Any`, `serverID:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:LeaveGame`**: Descrição do catálogo (em inglês): "Leave game session" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:LockController`**: Descrição do catálogo (em inglês): "Locks or Unlocks the exclusive controller index" | E: `send:Any`, `LockController:Bool` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:MutePlayer`**: Descrição do catálogo (em inglês): "Mutes a Player" | E: `send:Any`, `PlayerID:Int`, `shouldMute:Bool` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:ReadLeaderboard`**: Descrição do catálogo (em inglês): "Read from leaderboard" | E: `send:Any`, `LeaderboardIdx:Int`, `Mode:Int`, `NrOfEntries:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:RegisterLeaderboard`**: Descrição do catálogo (em inglês): "Register a leaderboard" | E: `send:Any`, `Name:String`, `LeaderboardIdx:Int`, `NrOfColumns:Int` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:SearchGames`**: Descrição do catálogo (em inglês): "Start quick-game with default settings" | E: `send:Any`, `LAN:Bool` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:SetMultiplayer`**: Descrição do catálogo (em inglês): "Sets Multiplayer" | E: `send:Any`, `isMultiplayer:Bool` | S: `OnEvent:Void`
- **`UI:Functions:LobbyMP:WriteLeaderboard`**: Descrição do catálogo (em inglês): "Write current player's score to a leaderboard" | E: `send:Any`, `LeaderboardIdx:Int`, `Params:String` | S: `OnEvent:Void`
- **`UI:Functions:MenuEvents:DisplayIngameMenu`**: Descrição do catálogo (em inglês): "Call this to Display or Hide the IngameMenu" | E: `send:Any`, `Display:Bool` | S: `OnEvent:Void`
- **`UI:Functions:MP:ConnectToServer`**: Descrição do catálogo (em inglês): "Connect to a server" | E: `send:Any`, `Address:String` | S: `OnEvent:Void`
- **`UI:Functions:MP:GetLastServer`**: Descrição do catálogo (em inglês): "Get the server name that was last used" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:MP:GetPlayerName`**: Descrição do catálogo (em inglês): "Get the name of the local player in mp (will trigger the "OnGetName" node)" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:MP:GetPlayers`**: Descrição do catálogo (em inglês): "Request all players (will trigger the "PlayerJoined" node for each player)" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:MP:RequestUpdatedScores`**: Descrição do catálogo (em inglês): "Enables the scoreboard to be updated in MP" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:MP:SendChatMessage`**: sem descrição | E: `send:Any`, `Message:String` | S: `OnEvent:Void`
- **`UI:Functions:MP:SetPlayerName`**: Descrição do catálogo (em inglês): "Set the name of the local player in mp" | E: `send:Any`, `Name:String` | S: `OnEvent:Void`
- **`UI:Functions:Settings:GetCurrGameSettings`**: Descrição do catálogo (em inglês): "Execute this node will trigger the "Events:Settings:OnGameSettingsChanged" node." | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Settings:GetCurrGraphics`**: Descrição do catálogo (em inglês): "Execute this node will trigger the "Events:Settings:OnGraphicChanged" node." | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Settings:GetCurrSound`**: Descrição do catálogo (em inglês): "Execute this node will trigger the "Events:Settings:OnSoundChanged" node." | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Settings:GetLevels`**: Descrição do catálogo (em inglês): "Execute this node will trigger the "Events:Settings:OnLevelItem" node once per level." | E: `send:Any`, `LevelPath:String` | S: `OnEvent:Void`
- **`UI:Functions:Settings:GetResolutionList`**: Descrição do catálogo (em inglês): "Execute this node will trigger the "Events:Settings:OnResolutions" node." | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Settings:LogoutUser`**: Descrição do catálogo (em inglês): "Execute this node to save settings and logout user" | E: `send:Any` | S: `OnEvent:Void`
- **`UI:Functions:Settings:SetGameSettings`**: Descrição do catálogo (em inglês): "Call this to set game settings" | E: `send:Any`, `MouseSensitivity:Float`, `InvertMouse:Bool`, `InvertController:Bool` | S: `OnEvent:Void`
- **`UI:Functions:Settings:SetGraphics`**: Descrição do catálogo (em inglês): "Call this to set graphic modes" | E: `send:Any`, `Resolution:Int`, `Quality:Int`, `Fullscreen:Bool` | S: `OnEvent:Void`
- **`UI:Functions:Settings:SetResolution`**: Descrição do catálogo (em inglês): "Call this to set resolution" | E: `send:Any`, `ResX:Int`, `ResY:Int`, `Fullscreen:Bool` | S: `OnEvent:Void`
- **`UI:Functions:Settings:SetSound`**: Descrição do catálogo (em inglês): "Call this to set sound settings" | E: `send:Any`, `Music:Float`, `SFx:Float`, `Video:Float` | S: `OnEvent:Void`
- **`UI:Functions:System:UnloadAllElements`**: Descrição do catálogo (em inglês): "Unloads all UI Elements (Skip Elements that are defined in the Array input)" | E: `send:Any`, `Array:String` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTag:AddEntityTag`**: Descrição do catálogo (em inglês): "Adds a 3D entity Tag" | E: `send:Any`, `EntityID:Int`, `uiTemplates_Template:String`, `InstanceID:Int`, `Offset:Vec3`, `TagIDX:String`, `ScaleMC:Bool`, `AttachedToCam:Bool` | S: `OnEvent:Void`, `MCInstanceName:String`
- **`UI:Functions:UIEntityTag:RemoveAllEntityTag`**: Descrição do catálogo (em inglês): "Removes all 3D entity Tags for given entity" | E: `send:Any`, `EntityID:Int` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTag:RemoveEntityTag`**: Descrição do catálogo (em inglês): "Removes a 3D entity Tag" | E: `send:Any`, `EntityID:Int`, `TagIDX:String` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTag:UpdateEntityTag`**: Descrição do catálogo (em inglês): "Updates a 3D entity Tag" | E: `send:Any`, `EntityID:Int`, `TagIDX:String`, `Offset:Vec3`, `AttachedToCam:Bool`, `LerpSpeed:Float` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTagsDynTex:AddEntityTag`**: Descrição do catálogo (em inglês): "Adds a 3D entity Tag" | E: `send:Any`, `EntityID:Int`, `uiElements_UIElement:String`, `EntityClass:String`, `Material:String`, `Offset:Vec3`, `TagIDX:String` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTagsDynTex:RemoveAllEntityTag`**: Descrição do catálogo (em inglês): "Removes all 3D entity Tags for given entity" | E: `send:Any`, `EntityID:Int` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTagsDynTex:RemoveEntityTag`**: Descrição do catálogo (em inglês): "Removes a 3D entity Tag" | E: `send:Any`, `EntityID:Int`, `TagIDX:String` | S: `OnEvent:Void`
- **`UI:Functions:UIEntityTagsDynTex:UpdateEntityTag`**: Descrição do catálogo (em inglês): "Updates a 3D entity Tag" | E: `send:Any`, `EntityID:Int`, `TagIDX:String`, `Offset:Vec3`, `LerpSpeed:Float` | S: `OnEvent:Void`

### Nós UI fixos (escritos em C++) (37)

Estes não são gerados: existem em qualquer projeto que carregue o módulo correspondente.

- **`UI:Action:Control`**: Descrição do catálogo (em inglês): "Controls an UI Action" | E: `uiActions_UIAction:String`, `Strict:Bool`, `Start:Any`, `Args:String` | S: `OnStart:Void`, `OnEnd:Void`, `OnStartAll:Void`, `OnEndAll:Void`, `Args:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIActionNodes.cpp:282`
- **`UI:Action:End`**: Descrição do catálogo (em inglês): "End node for UI Action" | E: `EndAction:Any`, `UseAsState:Bool`, `Args:String` | S: nenhuma | `Code/CryEngine/CryAction/FlashUI/FlashUIActionNodes.cpp:281`
- **`UI:Action:Start`**: Descrição do catálogo (em inglês): "Start node for UI Action" | E: `UseAsState:Bool` | S: `StartAction:Void`, `Args:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIActionNodes.cpp:280`
- **`UI:Display:Advance`**: Descrição do catálogo (em inglês): "Node to advance a UIElement" | E: `uiElements_Element:String`, `instanceID:Int`, `Advance:Any`, `Delta:Float` | S: `onAdvance:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:908`
- **`UI:Display:Config`**: Descrição do catálogo (em inglês): "Node to setup flags for UIElements" | E: `uiElements_Element:String`, `instanceID:Int`, `get:Any`, `set:Any`, `cursor:Bool`, `mouseEvents:Bool`, `keyEvents:Bool`, `consoleMouse:Bool`, `consoleCursor:Bool`, `controllerInput:Bool`, `eventsExclusive:Bool`, `fixedProjDepth:Bool`, `forceNoUnload:Bool`, `alpha:Float`, `layer:Int` | S: `OnSet:Void`, `OnGet:Void`, `isVisible:Bool`, `hasCursor:Bool`, `hasMouseEvents:Bool`, `hasKeyEvents:Bool`, `isConsoleMouse:Bool`, `isConsoleCursor:Bool`, `isControllerInput:Bool`, `isEventsExclusive:Bool`, `isFixedProjDepth:Bool`, `isForceNoUnload:Bool`, `alpha:Float`, `layer:Int` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:911`
- **`UI:Display:Constraints`**: Descrição do catálogo (em inglês): "Node to setup constraints for UIElements" | E: `uiElements_Element:String`, `instanceID:Int`, `set:Any`, `get:Any`, `type:Int`, `left:Int`, `top:Int`, `width:Int`, `height:Int`, `scale:Bool`, `hAlign:Int`, `vAlign:Int`, `maximize:Bool` | S: `OnSet:Void`, `OnGet:Void`, `type:Int`, `left:Int`, `top:Int`, `width:Int`, `height:Int`, `scale:Bool`, `hAlign:Int`, `vAlign:Int`, `maximize:Bool` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:912`
- **`UI:Display:Display`**: Descrição do catálogo (em inglês): "Node to display/hide/reload UIElements" | E: `uiElements_Element:String`, `instanceID:Int`, `show:Any`, `hide:Any`, `unload:Any`, `requestHide:Any`, `init:Any`, `reload:Any`, `unloadBootstrapper:Any`, `reloadBootstrapper:Any` | S: `onShow:Void`, `onHide:Void`, `onUnload:Void`, `onRequestHide:Void`, `onInit:Void`, `onReload:Void`, `onUnloadBootstrapper:Void`, `onReloadBootstrapper:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:907`
- **`UI:Display:Layer`**: Descrição do catálogo (em inglês): "Node to setup layer of UIElements" | E: `uiElements_Element:String`, `instanceID:Int`, `get:Any`, `set:Any`, `layer:Int` | S: `OnSet:Void`, `OnGet:Void`, `layer:Int` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:913`
- **`UI:Display:RayToFlashSpace`** *(avançado)*: Descrição do catálogo (em inglês): "Casts a ray, finds the hitposition in flash space and calls a function" | E: `Cast:Any`, `Pos:Vec3`, `Dir:Vec3`, `FunctionName:String`, `SkipEntity:EntityId` | S: `Success:Void`, `Failed:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:914`
- **`UI:Display:ScreenPos`**: Descrição do catálogo (em inglês): "Node to convert a screen position (Value 0-1) to a actual X,Y position in the flash asset" | E: `uiElements_Element:String`, `instanceID:Int`, `Get:Any`, `PX:Float`, `PY:Float`, `StageScaleMode:Bool` | S: `onGet:Void`, `PX:Float`, `PY:Float` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:909`
- **`UI:Display:UIElementInstance`**: Descrição do catálogo (em inglês): "Node to delete instances of UIElements and receive notifications about new/destroyed instances of an UIElements" | E: `uiElements_Element:String`, `instanceID:Int`, `Destroy:Any` | S: `instanceID:Int`, `onNewInstance:Void`, `onInstanceDestroyed:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:1236`
- **`UI:Display:UIElementListener`**: Descrição do catálogo (em inglês): "Node receive notifications about display/hide/load/unload of an UIElements" | E: `uiElements_Element:String`, `instanceID:Int` | S: `instanceID:Int`, `onInit:Void`, `onUnload:Void`, `onShow:Void`, `onHide:Void`, `onNewInstance:Void`, `onInstanceDestroyed:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:1235`
- **`UI:Display:WorldScreenPos`**: Descrição do catálogo (em inglês): "Node to convert a world position to a actual X,Y,Z and Scale value in the flash asset" | E: `uiElements_Element:String`, `instanceID:Int`, `Get:Any`, `WorldPos:Vec3`, `Offset:Vec3`, `StageScaleMode:Bool` | S: `onGet:Void`, `ScreenPos:Vec3`, `Scale:Float`, `OnScreen:Bool`, `Border:Vec3` | `Code/CryEngine/CryAction/FlashUI/FlashUIDisplayNodes.cpp:910`
- **`UI:Functions:Dialogs:DisplayDialog`**: Descrição do catálogo (em inglês): "This node displays a dialog" | E: `DisplayDialog:Any`, `CancelDialog:Any`, `Type:Int`, `Title:String`, `Message:String`, `Param:String` | S: `OnShow:Any`, `OnResult:Int`, `Param:String` | `Code/GameSDK/GameDll/UI/UIDialogs.cpp:332`
- **`UI:Functions:UIEntityTag:GetEntityTag`**: Descrição do catálogo (em inglês): "This node will return the Movieclip instance name for this entity" | E: `entityId:EntityId`, `Get:Any`, `TagIdx:String` | S: `MCInstanceName:String` | `Code/GameSDK/GameDll/UI/UIEntityTag.cpp:370`
- **`UI:MovieClip:GotoAndPlay`**: Descrição do catálogo (em inglês): "Access to MovieClips" | E: `uiMovieclips_MovieClips:String`, `instanceID:Int`, `GotoAndPlay:Any`, `GotoAndStop:Any`, `FrameId:Int`, `FrameName:String` | S: `OnGotoAndPlay:Void`, `OnGotoAndStop:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:615`
- **`UI:MovieClip:PosRotScale`**: Descrição do catálogo (em inglês): "Pos/Rot/Scale access to MovieClips" | E: `uiMovieclips_MovieClips:String`, `instanceID:Int`, `Set:Any`, `Get:Any`, `Pos:Vec3`, `Rot:Vec3`, `Scale:Vec3` | S: `OnSet:Void`, `Pos:Vec3`, `Rot:Vec3`, `Scale:Vec3` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:617`
- **`UI:MovieClip:Visible`**: Descrição do catálogo (em inglês): "Visible/Alpha access to MovieClips" | E: `uiMovieclips_MovieClips:String`, `instanceID:Int`, `Set:Any`, `Get:Any`, `Visible:Bool`, `Alpha:Float` | S: `OnSet:Void`, `IsVisible:Bool`, `AlphaVal:Float` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:616`
- **`UI:Template:CreateMovieClip`**: Descrição do catálogo (em inglês): "Create a MovieClip and attaches it to the given Parent MovieClip" | E: `uiTemplates_Template:String`, `uiMovieclips_Parent:String`, `instanceID:Int`, `InstanceName:String`, `Create:Any` | S: `OnCreated:Void`, `InstanceName:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:777`
- **`UI:Template:MovieClip:GotoAndPlay`**: Descrição do catálogo (em inglês): "Access to MovieClips" | E: `uiMovieclipsTmpl_MovieClips:String`, `instanceID:Int`, `InstanceName:String`, `GotoAndPlay:Any`, `GotoAndStop:Any`, `FrameId:Int`, `FrameName:String` | S: `OnGotoAndPlay:Void`, `OnGotoAndStop:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:618`
- **`UI:Template:MovieClip:PosRotScale`**: Descrição do catálogo (em inglês): "Pos/Rot/Scale access to MovieClips" | E: `uiMovieclipsTmpl_MovieClips:String`, `instanceID:Int`, `InstanceName:String`, `Set:Any`, `Get:Any`, `Pos:Vec3`, `Rot:Vec3`, `Scale:Vec3` | S: `OnSet:Void`, `Pos:Vec3`, `Rot:Vec3`, `Scale:Vec3` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:620`
- **`UI:Template:MovieClip:Visible`**: Descrição do catálogo (em inglês): "Visible/Alpha access to MovieClips" | E: `uiMovieclipsTmpl_MovieClips:String`, `instanceID:Int`, `InstanceName:String`, `Set:Any`, `Get:Any`, `Visible:Bool`, `Alpha:Float` | S: `OnSet:Void`, `IsVisible:Bool`, `AlphaVal:Float` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:619`
- **`UI:Template:RemoveMovieClip`**: Descrição do catálogo (em inglês): "Removes a MovieClip" | E: `uiElements_Element:String`, `instanceID:Int`, `InstanceName:String`, `Remove:Any` | S: `OnRemove:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:778`
- **`UI:Template:Variable:Array`**: Descrição do catálogo (em inglês): "Access to Arrays" | E: `uiArraysTmpl_Array:String`, `instanceID:Int`, `InstanceName:String`, `Set:Any`, `Get:Any`, `Value:String` | S: `OnSet:Void`, `Value:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:243`
- **`UI:Template:Variable:Var`**: Descrição do catálogo (em inglês): "Access to Variables" | E: `uiVariablesTmpl_Variable:String`, `instanceID:Int`, `InstanceName:String`, `Set:Any`, `Get:Any`, `Value:Any` | S: `OnSet:Void`, `Value:Any` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:242`
- **`UI:Util:FromArray`**: Descrição do catálogo (em inglês): "Get Values from UI Array" | E: `Array:String` | S: `Count:Int`, `Val1:Any`, `Val2:Any`, `Val3:Any`, `Val4:Any`, `LeftOver:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIArrayNodes.cpp:192`
- **`UI:Util:FromArrayByIndex`**: Descrição do catálogo (em inglês): "Get specific Value from UI Array" | E: `Get:Any`, `Array:String`, `Index:Int` | S: `Value:Any` | `Code/CryEngine/CryAction/FlashUI/FlashUIArrayNodes.cpp:193`
- **`UI:Util:MergeArrays`**: Descrição do catálogo (em inglês): "Merge two Arrays" | E: `Merge:Any`, `Array1:String`, `Array2:String` | S: `OnMerge:Void`, `Array:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIArrayNodes.cpp:194`
- **`UI:Util:Platform`**: Descrição do catálogo (em inglês): "Node to get current platform, works also with selected platform of UIEmulator" | E: `get:Any` | S: `IsPc:Void`, `IsXBoxOne:Void`, `IsPS4:Void`, `IsAndroid:Void`, `IsConsole:Void` | `Code/CryEngine/CryAction/FlashUI/FlashUIUtilNodes.cpp:119`
- **`UI:Util:ToArray`**: Descrição do catálogo (em inglês): "Create an UI Array" | E: `Set:Any`, `Count:Int`, `Val1:Any`, `Val2:Any`, `Val3:Any`, `Val4:Any` | S: `OnSet:Void`, `Array:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIArrayNodes.cpp:191`
- **`UI:Util:UIDelay`**: Descrição do catálogo (em inglês): "This node will delay passing the signal from [In] to [Out] for the specified number of seconds in [Delay]" | E: `in:Any`, `delay:Float` | S: `out:Any` | `Code/CryEngine/CryAction/FlashUI/FlashUIUtilNodes.cpp:120`
- **`UI:Variable:Array`**: Descrição do catálogo (em inglês): "Access to Arrays" | E: `uiArrays_Array:String`, `instanceID:Int`, `Set:Any`, `Get:Any`, `Value:String` | S: `OnSet:Void`, `Value:String` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:241`
- **`UI:Variable:Var`**: Descrição do catálogo (em inglês): "Access to Variables" | E: `uiVariables_Variable:String`, `instanceID:Int`, `Set:Any`, `Get:Any`, `Value:Any` | S: `OnSet:Void`, `Value:Any` | `Code/CryEngine/CryAction/FlashUI/FlashUIElementNodes.cpp:240`
- **`UI:WeaponCustomization:CheckAccessoryState`**: Descrição do catálogo (em inglês): "Outputs the state of a certain accessory of a weapon" | E: `entityId:EntityId`, `Call:Any`, `Accessory:String`, `Weapon:String` | S: `Equipped:Bool`, `InInventory:Bool`, `DontHave:Bool` | `Code/GameSDK/GameDll/FlowWeaponCustomizationNodes.cpp:367`
- **`UI:WeaponCustomization:CompatibleAccessories`**: Descrição do catálogo (em inglês): "Outputs the all compatible accessories for a weapon in a pipe separated string" | E: `entityId:EntityId`, `Call:Any`, `Weapon:String` | S: `OnCall:Void`, `Args:String` | `Code/GameSDK/GameDll/FlowWeaponCustomizationNodes.cpp:368`
- **`UI:WeaponCustomization:GetEquippedAccessories`**: Descrição do catálogo (em inglês): "Outputs all equipped accessories in a pipe separated string" | E: `entityId:EntityId`, `Call:Any`, `Weapon:String` | S: `OnCall:Void`, `Args:String` | `Code/GameSDK/GameDll/FlowWeaponCustomizationNodes.cpp:369`
- **`UI:WeaponCustomization:GetInventoryForUI`**: Descrição do catálogo (em inglês): "Outputs the players inventory as a pipe separated string for UI processing" | E: `entityId:EntityId`, `Call:Any` | S: `OnCall:Void`, `Args:String` | `Code/GameSDK/GameDll/FlowWeaponCustomizationNodes.cpp:370`
